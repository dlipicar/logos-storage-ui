#include "storage_ui_engine.hpp"

#include <algorithm>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

namespace storage_ui_backend {

namespace {

template <class T>
concept HasFailureField = requires(T t) { t.failure; };

template <class Resp, class Fn>
Resp make_ok_resp(Fn&& fill) {
    Resp resp;
    using Var = decltype(resp.arm);
    using T0 = std::variant_alternative_t<0, Var>;
    if constexpr (!HasFailureField<T0>) {
        auto& ok = resp.arm.template emplace<0>();
        fill(ok);
    } else {
        auto& ok = resp.arm.template emplace<1>();
        fill(ok);
    }
    return resp;
}

template <class Resp>
Resp make_err_resp(::storage_ui::Failure f) {
    Resp resp;
    using Var = decltype(resp.arm);
    using T0 = std::variant_alternative_t<0, Var>;
    if constexpr (HasFailureField<T0>) {
        resp.arm.template emplace<0>().failure = std::move(f);
    } else {
        resp.arm.template emplace<1>().failure = std::move(f);
    }
    return resp;
}

std::string clamp_str(std::string s, std::size_t max_len) {
    if (s.size() > max_len) s.resize(max_len);
    return s;
}

std::string basename_from_path(const std::string& path) {
    const auto pos = path.find_last_of("/\\");
    std::string base = (pos == std::string::npos) ? path : path.substr(pos + 1);
    return clamp_str(std::move(base), 255u);
}

}  // namespace

StorageUiEngine::StorageUiEngine(std::shared_ptr<IStorageClient> client,
                                 EngineCallbacks callbacks,
                                 std::string ui_version)
    : client_(std::move(client)), callbacks_(std::move(callbacks)) {
    state_.node_status = ::storage_ui::Node_status::Stopped;
    state_.readiness = ::storage_ui::Readiness::Offline;
    state_.peers = 0u;
    state_.ui_version = clamp_str(std::move(ui_version), 64u);
    state_.total_blocks = 0u;
    state_.quota_max_bytes = 0u;
    state_.quota_used_bytes = 0u;
    state_.quota_reserved_bytes = 0u;
    state_.advertise = false;
    state_.log_level = ::storage_ui::Log_level::Info;

    if (callbacks_.on_manifests_delta) {
        manifests_.bind_raw_publisher(callbacks_.on_manifests_delta, "storage_ui.manifests_delta_event");
    }
    if (callbacks_.on_transfers_delta) {
        transfers_.bind_raw_publisher(callbacks_.on_transfers_delta, "storage_ui.transfers_delta_event");
    }
}

::storage_ui::Node_status StorageUiEngine::parse_node_status(const std::string& s) noexcept {
    if (s == "running") return ::storage_ui::Node_status::Running;
    if (s == "starting") return ::storage_ui::Node_status::Starting;
    if (s == "stopping") return ::storage_ui::Node_status::Stopping;
    if (s == "error") return ::storage_ui::Node_status::Error;
    return ::storage_ui::Node_status::Stopped;
}

::storage_ui::Readiness StorageUiEngine::parse_readiness(const std::string& s) noexcept {
    if (s == "ready") return ::storage_ui::Readiness::Ready;
    if (s == "starting") return ::storage_ui::Readiness::Starting;
    return ::storage_ui::Readiness::Offline;
}

std::string StorageUiEngine::log_level_to_string(::storage_ui::Log_level lvl) {
    switch (lvl) {
        case ::storage_ui::Log_level::Trace:
            return "trace";
        case ::storage_ui::Log_level::Debug:
            return "debug";
        case ::storage_ui::Log_level::Info:
            return "info";
        case ::storage_ui::Log_level::Notice:
            return "notice";
        case ::storage_ui::Log_level::Warn:
            return "warn";
        case ::storage_ui::Log_level::Error:
            return "error";
        case ::storage_ui::Log_level::Fatal:
            return "fatal";
    }
    return "info";
}

::storage_ui::Failure StorageUiEngine::make_failure(const ClientError& err) {
    ::storage_ui::Failure f;
    f.code = err.code.empty() ? "failed" : clamp_str(err.code, 64u);
    if (!err.detail.empty()) {
        f.detail = clamp_str(err.detail, 512u);
    }
    return f;
}

void StorageUiEngine::record_error(const std::string& code, const std::string& detail) {
    const std::string msg = detail.empty() ? code : (code + ": " + detail);
    ::storage_ui::View_state_changed_event ev;
    {
        std::lock_guard<std::mutex> lock(mu_);
        state_.last_error = clamp_str(msg, 512u);
        ev.last_error = state_.last_error;
    }
    emit_state_change(ev);
    if (callbacks_.on_error) {
        ::storage_ui::Error_event err_ev;
        err_ev.code = code.empty() ? "failed" : clamp_str(code, 64u);
        err_ev.message = clamp_str(msg, 512u);
        callbacks_.on_error(err_ev);
    }
}

void StorageUiEngine::emit_state_change(const ::storage_ui::View_state_changed_event& ev) const {
    if (callbacks_.on_view_state_changed) {
        callbacks_.on_view_state_changed(ev);
    }
}

std::string StorageUiEngine::next_transfer_id(const char* prefix) {
    std::lock_guard<std::mutex> lock(mu_);
    return std::string(prefix) + "-" + std::to_string(++transfer_seq_);
}

void StorageUiEngine::upsert_transfer(const ::storage_ui::Transfer_row& row) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto& rows = transfers_.rows();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].transfer_id == row.transfer_id) {
            transfers_.update(i, row, {"status", "cid", "filename", "bytes_done", "bytes_total", "detail"});
            return;
        }
    }
    transfers_.push_front(row);
    constexpr std::size_t kMaxTransfers = 128u;
    if (transfers_.size() > kMaxTransfers) {
        transfers_.remove(kMaxTransfers, transfers_.size() - kMaxTransfers);
    }
}

::storage_ui::Get_view_state_response StorageUiEngine::get_view_state() const {
    std::lock_guard<std::mutex> lock(mu_);
    return state_;
}

::storage_ui::Manifests_snapshot_response StorageUiEngine::manifests_snapshot(
    const ::storage_ui::Manifests_snapshot_request& req) const {
    std::lock_guard<std::mutex> lock(mu_);
    const auto snap = manifests_.snapshot(req.offset.value_or(0u), req.limit.value_or(0u));
    ::storage_ui::Manifests_snapshot_response resp;
    resp.revision = snap.revision;
    resp.total = snap.total_count;
    resp.rows = snap.rows;
    return resp;
}

::storage_ui::Transfers_snapshot_response StorageUiEngine::transfers_snapshot(
    const ::storage_ui::Transfers_snapshot_request& req) const {
    std::lock_guard<std::mutex> lock(mu_);
    const auto snap = transfers_.snapshot(req.offset.value_or(0u), req.limit.value_or(0u));
    ::storage_ui::Transfers_snapshot_response resp;
    resp.revision = snap.revision;
    resp.total = snap.total_count;
    resp.rows = snap.rows;
    return resp;
}

void StorageUiEngine::refresh_manifests_and_space_best_effort() {
    if (!client_) return;

    ::storage_ui::View_state_changed_event ev;
    bool state_changed = false;

    if (auto sp = client_->space(); sp.ok) {
        std::lock_guard<std::mutex> lock(mu_);
        state_.total_blocks = sp.value.total_blocks;
        state_.quota_max_bytes = sp.value.quota_max_bytes;
        state_.quota_used_bytes = sp.value.quota_used_bytes;
        state_.quota_reserved_bytes = sp.value.quota_reserved_bytes;
        ev.total_blocks = state_.total_blocks;
        ev.quota_max_bytes = state_.quota_max_bytes;
        ev.quota_used_bytes = state_.quota_used_bytes;
        ev.quota_reserved_bytes = state_.quota_reserved_bytes;
        state_changed = true;
    }

    std::vector<::storage_ui::Manifest_row> all_rows;
    std::optional<std::string> cursor;
    bool manifests_ok = false;
    for (int page = 0; page < 16; ++page) {
        auto mp = client_->manifests(cursor, static_cast<std::uint16_t>(256u));
        if (!mp.ok) break;
        manifests_ok = true;
        for (const auto& m : mp.value.manifests) {
            ::storage_ui::Manifest_row row;
            row.cid = clamp_str(m.cid, 128u);
            row.tree_cid = clamp_str(m.tree_cid, 128u);
            row.dataset_size = m.dataset_size;
            row.filename = clamp_str(m.filename.value_or(""), 255u);
            row.mimetype = clamp_str(m.mimetype.value_or(""), 255u);
            row.advertised = false;
            if (auto adv = client_->get_advertise(m.cid); adv.ok) {
                row.advertised = adv.value;
            }
            all_rows.push_back(std::move(row));
        }
        if (!mp.value.next.has_value() || mp.value.next->empty()) break;
        cursor = mp.value.next;
    }
    if (manifests_ok) {
        std::lock_guard<std::mutex> lock(mu_);
        manifests_.reset(std::move(all_rows));
    }

    if (state_changed) {
        emit_state_change(ev);
    }
}

::storage_ui::Start_node_response StorageUiEngine::start_node() {
    if (!client_) {
        return make_err_resp<::storage_ui::Start_node_response>({"unavailable", "storage client not configured"});
    }
    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.node_status = ::storage_ui::Node_status::Starting;
            ev.node_status = state_.node_status;
        }
        emit_state_change(ev);
    }

    auto res = client_->start();
    if (!res.ok) {
        {
            ::storage_ui::View_state_changed_event ev;
            {
                std::lock_guard<std::mutex> lock(mu_);
                state_.node_status = ::storage_ui::Node_status::Error;
                ev.node_status = state_.node_status;
            }
            emit_state_change(ev);
        }
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Start_node_response>(make_failure(res.error));
    }

    const auto readiness = parse_readiness(res.value.readiness);
    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.node_status = ::storage_ui::Node_status::Running;
            state_.readiness = readiness;
            state_.last_error.clear();
            ev.node_status = state_.node_status;
            ev.readiness = state_.readiness;
            ev.last_error = state_.last_error;
        }
        emit_state_change(ev);
    }
    (void)refresh_status();

    return make_ok_resp<::storage_ui::Start_node_response>([&](auto& ok) { ok.readiness = readiness; });
}

::storage_ui::Stop_node_response StorageUiEngine::stop_node(const ::storage_ui::Stop_node_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Stop_node_response>({"unavailable", "storage client not configured"});
    }
    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.node_status = ::storage_ui::Node_status::Stopping;
            ev.node_status = state_.node_status;
        }
        emit_state_change(ev);
    }

    auto res = client_->stop(req.drain_ms);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Stop_node_response>(make_failure(res.error));
    }

    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.node_status = ::storage_ui::Node_status::Stopped;
            state_.readiness = ::storage_ui::Readiness::Offline;
            state_.peers = 0u;
            upload_sessions_.clear();
            download_sessions_.clear();
            ev.node_status = state_.node_status;
            ev.readiness = state_.readiness;
            ev.peers = state_.peers;
        }
        emit_state_change(ev);
    }

    return make_ok_resp<::storage_ui::Stop_node_response>([&](auto& ok) {
        ok.drained = res.value.drained;
        ok.cancelled = res.value.cancelled;
        ok.discovery_stopped = res.value.discovery_stopped;
    });
}

::storage_ui::Refresh_status_response StorageUiEngine::refresh_status() {
    if (!client_) {
        return make_err_resp<::storage_ui::Refresh_status_response>({"unavailable", "storage client not configured"});
    }

    auto st = client_->status();
    if (!st.ok) {
        record_error(st.error.code, st.error.detail);
        return make_err_resp<::storage_ui::Refresh_status_response>(make_failure(st.error));
    }

    ::storage_ui::View_state_changed_event ev;
    const auto node_status = parse_node_status(st.value.node);
    const auto readiness = parse_readiness(st.value.readiness);

    {
        std::lock_guard<std::mutex> lock(mu_);
        state_.node_status = node_status;
        state_.readiness = readiness;
        state_.peers = st.value.peers;
        state_.last_error.clear();
        ev.node_status = state_.node_status;
        ev.readiness = state_.readiness;
        ev.peers = state_.peers;
        ev.last_error = state_.last_error;
    }

    if (auto lv = client_->library_version(); lv.ok) {
        std::string combined = lv.value.version;
        if (!lv.value.revision.empty()) combined += " (" + lv.value.revision + ")";
        std::lock_guard<std::mutex> lock(mu_);
        state_.library_version = clamp_str(std::move(combined), 128u);
        ev.library_version = state_.library_version;
    }
    if (auto mv = client_->module_version(); mv.ok) {
        std::lock_guard<std::mutex> lock(mu_);
        state_.module_version = clamp_str(mv.value, 64u);
        ev.module_version = state_.module_version;
    }
    if (auto dd = client_->data_dir(); dd.ok) {
        std::lock_guard<std::mutex> lock(mu_);
        state_.data_dir = clamp_str(dd.value, 4096u);
        ev.data_dir = state_.data_dir;
    }
    if (auto dbg = client_->debug(); dbg.ok) {
        std::lock_guard<std::mutex> lock(mu_);
        state_.peer_id = clamp_str(dbg.value.peer_id, 128u);
        state_.spr = clamp_str(dbg.value.spr, 2048u);
        ev.peer_id = state_.peer_id;
        ev.spr = state_.spr;
    } else {
        if (auto pid = client_->peer_id(); pid.ok) {
            std::lock_guard<std::mutex> lock(mu_);
            state_.peer_id = clamp_str(pid.value, 128u);
            ev.peer_id = state_.peer_id;
        }
        if (auto s = client_->spr(); s.ok) {
            std::lock_guard<std::mutex> lock(mu_);
            state_.spr = clamp_str(s.value, 2048u);
            ev.spr = state_.spr;
        }
    }

    emit_state_change(ev);

    // Poll any in-flight fetch transfers so active fetches never stay stale across refreshes.
    std::vector<std::pair<std::string, std::uint64_t>> active_fetches;
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& r : transfers_.rows()) {
            if (r.kind == ::storage_ui::Transfer_kind::Fetch &&
                r.status == ::storage_ui::Transfer_status::Active &&
                r.transfer_id.rfind("fetch-", 0) == 0 &&
                !r.cid.empty()) {
                try {
                    const auto dl_id = std::stoull(r.transfer_id.substr(6));
                    active_fetches.emplace_back(r.cid, static_cast<std::uint64_t>(dl_id));
                } catch (...) {
                }
            }
        }
    }
    for (const auto& [cid, dl_id] : active_fetches) {
        ::storage_ui::Fetch_status_request freq;
        freq.cid = cid;
        freq.download_id = dl_id;
        (void)fetch_status(freq);
    }

    refresh_manifests_and_space_best_effort();

    std::lock_guard<std::mutex> lock(mu_);
    return make_ok_resp<::storage_ui::Refresh_status_response>([&](auto& ok) {
        ok.node_status = state_.node_status;
        ok.readiness = state_.readiness;
        ok.peers = state_.peers;
        ok.total_blocks = state_.total_blocks;
        ok.quota_max_bytes = state_.quota_max_bytes;
        ok.quota_used_bytes = state_.quota_used_bytes;
        ok.quota_reserved_bytes = state_.quota_reserved_bytes;
        ok.manifests_total = static_cast<std::uint32_t>(manifests_.size());
    });
}

::storage_ui::Get_debug_info_response StorageUiEngine::get_debug_info() {
    if (!client_) {
        return make_err_resp<::storage_ui::Get_debug_info_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->debug();
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Get_debug_info_response>(make_failure(res.error));
    }

    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.peer_id = clamp_str(res.value.peer_id, 128u);
            state_.spr = clamp_str(res.value.spr, 2048u);
            ev.peer_id = state_.peer_id;
            ev.spr = state_.spr;
        }
        emit_state_change(ev);
    }

    return make_ok_resp<::storage_ui::Get_debug_info_response>([&](auto& ok) {
        ok.peer_id = clamp_str(res.value.peer_id, 128u);
        ok.addrs = res.value.addrs;
        ok.spr = clamp_str(res.value.spr, 2048u);
        ok.routing_peers.reserve(res.value.routing_peers.size());
        for (const auto& p : res.value.routing_peers) {
            ::storage_ui::Routing_peer rp;
            rp.peer_id = clamp_str(p.peer_id, 128u);
            rp.addrs = p.addrs;
            rp.last_seen_ms = p.last_seen_ms;
            ok.routing_peers.push_back(std::move(rp));
        }
    });
}

::storage_ui::Set_log_level_response StorageUiEngine::set_log_level(const ::storage_ui::Set_log_level_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Set_log_level_response>({"unavailable", "storage client not configured"});
    }
    std::vector<LogTopicSpec> topics;
    if (req.topics.has_value()) {
        topics.reserve(req.topics->size());
        for (const auto& t : *req.topics) {
            topics.push_back({t.topic, log_level_to_string(t.level)});
        }
    }
    auto res = client_->set_log_level(log_level_to_string(req.level), topics);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Set_log_level_response>(make_failure(res.error));
    }
    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.log_level = req.level;
            ev.log_level = req.level;
        }
        emit_state_change(ev);
    }
    return make_ok_resp<::storage_ui::Set_log_level_response>([&](auto& ok) { ok.level = req.level; });
}

::storage_ui::Connect_peer_response StorageUiEngine::connect_peer(const ::storage_ui::Connect_peer_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Connect_peer_response>({"unavailable", "storage client not configured"});
    }
    std::vector<std::string> addrs = req.addrs.value_or(std::vector<std::string>{});
    auto res = client_->connect(req.peer_id, addrs);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Connect_peer_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Connect_peer_response>([&](auto& ok) { ok.connected = true; });
}

// -- Sandboxed chunked upload / download --

::storage_ui::Upload_init_response StorageUiEngine::upload_init(const ::storage_ui::Upload_init_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Upload_init_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->upload_init(req.filename, req.mimetype, req.chunk_size, req.advertise);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Upload_init_response>(make_failure(res.error));
    }
    const std::string session = clamp_str(res.value, 128u);
    const std::string fname = clamp_str(req.filename.value_or(""), 255u);
    {
        std::lock_guard<std::mutex> lock(mu_);
        upload_sessions_[session] = UploadSessionState{fname, 0u};
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = session;
    row.kind = ::storage_ui::Transfer_kind::Upload;
    row.status = ::storage_ui::Transfer_status::Active;
    row.filename = fname;
    row.bytes_done = 0u;
    row.bytes_total = 0u;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Upload_init_response>([&](auto& ok) { ok.session = session; });
}

::storage_ui::Upload_chunk_response StorageUiEngine::upload_chunk(const ::storage_ui::Upload_chunk_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Upload_chunk_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->upload_chunk(req.session, req.data);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Upload_chunk_response>(make_failure(res.error));
    }
    std::string fname;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = upload_sessions_.find(req.session);
        if (it != upload_sessions_.end()) {
            it->second.sent_bytes = res.value;
            fname = it->second.filename;
        }
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = clamp_str(req.session, 128u);
    row.kind = ::storage_ui::Transfer_kind::Upload;
    row.status = ::storage_ui::Transfer_status::Active;
    row.filename = fname;
    row.bytes_done = res.value;
    row.bytes_total = res.value;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Upload_chunk_response>([&](auto& ok) { ok.bytes = res.value; });
}

::storage_ui::Upload_finalize_response StorageUiEngine::upload_finalize(
    const ::storage_ui::Upload_finalize_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Upload_finalize_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->upload_finalize(req.session);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Upload_finalize_response>(make_failure(res.error));
    }

    UploadSessionState prev{};
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (auto it = upload_sessions_.find(req.session); it != upload_sessions_.end()) {
            prev = it->second;
            upload_sessions_.erase(it);
        }
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = clamp_str(req.session, 128u);
    row.kind = ::storage_ui::Transfer_kind::Upload;
    row.status = ::storage_ui::Transfer_status::Completed;
    row.cid = clamp_str(res.value.cid, 128u);
    row.filename = prev.filename;
    row.bytes_done = prev.sent_bytes;
    row.bytes_total = prev.sent_bytes;
    upsert_transfer(row);

    refresh_manifests_and_space_best_effort();

    return make_ok_resp<::storage_ui::Upload_finalize_response>([&](auto& ok) {
        ok.cid = clamp_str(res.value.cid, 128u);
        ok.locator = res.value.locator;
    });
}

::storage_ui::Upload_cancel_response StorageUiEngine::upload_cancel(const ::storage_ui::Upload_cancel_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Upload_cancel_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->upload_cancel(req.session);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Upload_cancel_response>(make_failure(res.error));
    }
    UploadSessionState prev{};
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (auto it = upload_sessions_.find(req.session); it != upload_sessions_.end()) {
            prev = it->second;
            upload_sessions_.erase(it);
        }
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = clamp_str(req.session, 128u);
    row.kind = ::storage_ui::Transfer_kind::Upload;
    row.status = ::storage_ui::Transfer_status::Cancelled;
    row.filename = prev.filename;
    row.bytes_done = prev.sent_bytes;
    row.bytes_total = prev.sent_bytes;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Upload_cancel_response>([&](auto& ok) { ok.cancelled = true; });
}

::storage_ui::Download_init_response StorageUiEngine::download_init(const ::storage_ui::Download_init_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Download_init_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->download_init(req.cid, req.local, req.private_);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Download_init_response>(make_failure(res.error));
    }
    const std::string session = clamp_str(res.value.session, 128u);
    {
        std::lock_guard<std::mutex> lock(mu_);
        download_sessions_[session] = DownloadSessionState{req.cid, res.value.size, 0u, false};
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = session;
    row.kind = ::storage_ui::Transfer_kind::Download;
    row.status = ::storage_ui::Transfer_status::Active;
    row.cid = clamp_str(req.cid, 128u);
    row.bytes_done = 0u;
    row.bytes_total = res.value.size;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Download_init_response>([&](auto& ok) {
        ok.session = session;
        ok.size = res.value.size;
    });
}

::storage_ui::Download_chunk_response StorageUiEngine::download_chunk(
    const ::storage_ui::Download_chunk_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Download_chunk_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->download_chunk(req.session, req.max);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Download_chunk_response>(make_failure(res.error));
    }
    DownloadSessionState cur{};
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = download_sessions_.find(req.session);
        if (it != download_sessions_.end()) {
            it->second.received_bytes += res.value.data.size();
            it->second.eof = res.value.eof;
            cur = it->second;
        }
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = clamp_str(req.session, 128u);
    row.kind = ::storage_ui::Transfer_kind::Download;
    row.status = res.value.eof ? ::storage_ui::Transfer_status::Completed : ::storage_ui::Transfer_status::Active;
    row.cid = clamp_str(cur.cid, 128u);
    row.bytes_done = cur.received_bytes;
    row.bytes_total = cur.total_bytes;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Download_chunk_response>([&](auto& ok) {
        ok.data = std::move(res.value.data);
        ok.eof = res.value.eof;
    });
}

::storage_ui::Download_finalize_response StorageUiEngine::download_finalize(
    const ::storage_ui::Download_finalize_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Download_finalize_response>(
            {"unavailable", "storage client not configured"});
    }
    DownloadSessionState cur{};
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (auto it = download_sessions_.find(req.session); it != download_sessions_.end()) {
            cur = it->second;
            found = true;
            download_sessions_.erase(it);
        }
    }
    if (!found) {
        return make_err_resp<::storage_ui::Download_finalize_response>(
            {"session-unknown", "unknown download session"});
    }
    if (!cur.eof) {
        // Session finalized early before EOF; release core session cleanly.
        (void)client_->download_cancel(req.session);
    }

    ::storage_ui::Transfer_row row;
    row.transfer_id = clamp_str(req.session, 128u);
    row.kind = ::storage_ui::Transfer_kind::Download;
    row.status = ::storage_ui::Transfer_status::Completed;
    row.cid = clamp_str(cur.cid, 128u);
    row.bytes_done = cur.received_bytes;
    row.bytes_total = cur.total_bytes;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Download_finalize_response>([&](auto& ok) {
        ok.finalized = true;
        ok.bytes = cur.received_bytes;
    });
}

::storage_ui::Download_cancel_response StorageUiEngine::download_cancel(
    const ::storage_ui::Download_cancel_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Download_cancel_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->download_cancel(req.session);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Download_cancel_response>(make_failure(res.error));
    }
    DownloadSessionState prev{};
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (auto it = download_sessions_.find(req.session); it != download_sessions_.end()) {
            prev = it->second;
            download_sessions_.erase(it);
        }
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = clamp_str(req.session, 128u);
    row.kind = ::storage_ui::Transfer_kind::Download;
    row.status = ::storage_ui::Transfer_status::Cancelled;
    row.cid = clamp_str(prev.cid, 128u);
    row.bytes_done = prev.received_bytes;
    row.bytes_total = prev.total_bytes;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Download_cancel_response>([&](auto& ok) { ok.cancelled = true; });
}

// -- Configured import_roots / export_roots file transfers (with scoped progress) --

::storage_ui::Upload_file_response StorageUiEngine::upload_file(const ::storage_ui::Upload_file_request& req,
                                                                const ProgressFn& on_scoped_progress) {
    if (!client_) {
        return make_err_resp<::storage_ui::Upload_file_response>({"unavailable", "storage client not configured"});
    }
    const std::string tid = next_transfer_id("upload-file");
    const std::string fname = basename_from_path(req.path);

    ::storage_ui::Transfer_row row;
    row.transfer_id = tid;
    row.kind = ::storage_ui::Transfer_kind::Upload;
    row.status = ::storage_ui::Transfer_status::Active;
    row.filename = fname;
    upsert_transfer(row);

    std::uint64_t last_bytes = 0u;
    std::uint64_t last_total = 0u;
    ProgressFn relay = [&](std::uint64_t bytes, std::optional<std::uint64_t> total) {
        last_bytes = bytes;
        if (total.has_value()) last_total = *total;
        row.bytes_done = bytes;
        row.bytes_total = total.value_or(last_total);
        upsert_transfer(row);
        if (on_scoped_progress) on_scoped_progress(bytes, total);
    };

    auto res = client_->upload_file(req.path, req.chunk_size, req.advertise, relay);
    if (!res.ok) {
        row.status = ::storage_ui::Transfer_status::Failed;
        row.detail = clamp_str(res.error.detail.empty() ? res.error.code : res.error.detail, 256u);
        upsert_transfer(row);
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Upload_file_response>(make_failure(res.error));
    }

    row.status = ::storage_ui::Transfer_status::Completed;
    row.cid = clamp_str(res.value.cid, 128u);
    row.bytes_done = last_bytes;
    row.bytes_total = last_total > 0u ? last_total : last_bytes;
    upsert_transfer(row);

    refresh_manifests_and_space_best_effort();

    return make_ok_resp<::storage_ui::Upload_file_response>([&](auto& ok) {
        ok.cid = clamp_str(res.value.cid, 128u);
        ok.locator = res.value.locator;
    });
}

::storage_ui::Download_to_file_response StorageUiEngine::download_to_file(
    const ::storage_ui::Download_to_file_request& req, const ProgressFn& on_scoped_progress) {
    if (!client_) {
        return make_err_resp<::storage_ui::Download_to_file_response>(
            {"unavailable", "storage client not configured"});
    }
    const std::string tid = next_transfer_id("download-file");
    const std::string fname = basename_from_path(req.path);

    ::storage_ui::Transfer_row row;
    row.transfer_id = tid;
    row.kind = ::storage_ui::Transfer_kind::Download;
    row.status = ::storage_ui::Transfer_status::Active;
    row.cid = clamp_str(req.cid, 128u);
    row.filename = fname;
    upsert_transfer(row);

    std::uint64_t last_total = 0u;
    ProgressFn relay = [&](std::uint64_t bytes, std::optional<std::uint64_t> total) {
        if (total.has_value()) last_total = *total;
        row.bytes_done = bytes;
        row.bytes_total = total.value_or(last_total);
        upsert_transfer(row);
        if (on_scoped_progress) on_scoped_progress(bytes, total);
    };

    auto res = client_->download_to_file(req.cid, req.path, req.local, req.private_, req.chunk_size, relay);
    if (!res.ok) {
        row.status = ::storage_ui::Transfer_status::Failed;
        row.detail = clamp_str(res.error.detail.empty() ? res.error.code : res.error.detail, 256u);
        upsert_transfer(row);
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Download_to_file_response>(make_failure(res.error));
    }

    row.status = ::storage_ui::Transfer_status::Completed;
    row.bytes_done = res.value;
    row.bytes_total = last_total > 0u ? last_total : res.value;
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Download_to_file_response>([&](auto& ok) { ok.bytes = res.value; });
}

// -- Manifest & store operations --

::storage_ui::Download_manifest_response StorageUiEngine::download_manifest(
    const ::storage_ui::Download_manifest_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Download_manifest_response>(
            {"unavailable", "storage client not configured"});
    }
    auto res = client_->download_manifest(req.cid, req.private_);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Download_manifest_response>(make_failure(res.error));
    }
    refresh_manifests_and_space_best_effort();

    return make_ok_resp<::storage_ui::Download_manifest_response>([&](auto& ok) {
        ok.cid = clamp_str(req.cid, 128u);
        ok.tree_cid = clamp_str(res.value.tree_cid, 128u);
        ok.dataset_size = res.value.dataset_size;
        ok.block_size = res.value.block_size;
        ok.filename = res.value.filename;
        ok.mimetype = res.value.mimetype;
    });
}

::storage_ui::Exists_response StorageUiEngine::exists(const ::storage_ui::Exists_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Exists_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->exists(req.cid);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Exists_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Exists_response>([&](auto& ok) { ok.exists = res.value; });
}

::storage_ui::Remove_response StorageUiEngine::remove(const ::storage_ui::Remove_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Remove_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->remove(req.cid);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Remove_response>(make_failure(res.error));
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        const auto& rows = manifests_.rows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].cid == req.cid) {
                manifests_.remove(i, 1u);
                break;
            }
        }
    }
    refresh_manifests_and_space_best_effort();

    return make_ok_resp<::storage_ui::Remove_response>([&](auto& ok) {
        using RemovedEnum = std::decay_t<decltype(ok.removed)>;
        // Choice order in CDDL: "block" / "dataset"
        ok.removed = (res.value == "block") ? RemovedEnum::Block : RemovedEnum::Dataset;
    });
}

::storage_ui::Fetch_response StorageUiEngine::fetch(const ::storage_ui::Fetch_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Fetch_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->fetch(req.cid, req.private_);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Fetch_response>(make_failure(res.error));
    }

    std::string known_filename;
    std::uint64_t known_size = 0u;
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& m : manifests_.rows()) {
            if (m.cid == req.cid) {
                known_filename = m.filename;
                known_size = m.dataset_size;
                break;
            }
        }
    }

    ::storage_ui::Transfer_row row;
    row.transfer_id = "fetch-" + std::to_string(res.value);
    row.kind = ::storage_ui::Transfer_kind::Fetch;
    row.status = ::storage_ui::Transfer_status::Active;
    row.cid = clamp_str(req.cid, 128u);
    row.filename = known_filename;
    row.bytes_done = 0u;
    row.bytes_total = known_size;

    // Immediately sample fetch_status once in case the dataset is already cached locally.
    if (auto st = client_->fetch_status(req.cid, res.value); st.ok) {
        constexpr std::uint64_t kBlockSize = 65536u;
        const std::uint64_t total_bytes =
            known_size > 0u ? known_size : (st.value.blocks_total * kBlockSize);
        const std::uint64_t done_bytes = st.value.done
            ? total_bytes
            : (known_size > 0u
                   ? std::min<std::uint64_t>(known_size, st.value.blocks_done * kBlockSize)
                   : (st.value.blocks_done * kBlockSize));
        row.status = st.value.done ? ::storage_ui::Transfer_status::Completed : ::storage_ui::Transfer_status::Active;
        row.bytes_done = done_bytes;
        row.bytes_total = total_bytes;
    }

    upsert_transfer(row);
    if (row.status == ::storage_ui::Transfer_status::Completed) {
        refresh_manifests_and_space_best_effort();
    }

    return make_ok_resp<::storage_ui::Fetch_response>([&](auto& ok) { ok.download_id = res.value; });
}

::storage_ui::Fetch_status_response StorageUiEngine::fetch_status(const ::storage_ui::Fetch_status_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Fetch_status_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->fetch_status(req.cid, req.download_id);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Fetch_status_response>(make_failure(res.error));
    }

    std::string known_filename;
    std::uint64_t known_size = 0u;
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& m : manifests_.rows()) {
            if (m.cid == req.cid) {
                known_filename = m.filename;
                known_size = m.dataset_size;
                break;
            }
        }
    }

    constexpr std::uint64_t kBlockSize = 65536u;
    const std::uint64_t total_bytes =
        known_size > 0u ? known_size : (res.value.blocks_total * kBlockSize);
    const std::uint64_t done_bytes = res.value.done
        ? total_bytes
        : (known_size > 0u
               ? std::min<std::uint64_t>(known_size, res.value.blocks_done * kBlockSize)
               : (res.value.blocks_done * kBlockSize));

    ::storage_ui::Transfer_row row;
    row.transfer_id = "fetch-" + std::to_string(req.download_id);
    row.kind = ::storage_ui::Transfer_kind::Fetch;
    row.status = res.value.done ? ::storage_ui::Transfer_status::Completed : ::storage_ui::Transfer_status::Active;
    row.cid = clamp_str(req.cid, 128u);
    row.filename = known_filename;
    row.bytes_done = done_bytes;
    row.bytes_total = total_bytes;
    upsert_transfer(row);

    if (res.value.done) {
        refresh_manifests_and_space_best_effort();
    }

    return make_ok_resp<::storage_ui::Fetch_status_response>([&](auto& ok) {
        ok.blocks_done = res.value.blocks_done;
        ok.blocks_total = res.value.blocks_total;
        ok.done = res.value.done;
    });
}

::storage_ui::Fetch_cancel_response StorageUiEngine::fetch_cancel(const ::storage_ui::Fetch_cancel_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Fetch_cancel_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->fetch_cancel(req.cid, req.download_id);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Fetch_cancel_response>(make_failure(res.error));
    }
    ::storage_ui::Transfer_row row;
    row.transfer_id = "fetch-" + std::to_string(req.download_id);
    row.kind = ::storage_ui::Transfer_kind::Fetch;
    row.status = ::storage_ui::Transfer_status::Cancelled;
    row.cid = clamp_str(req.cid, 128u);
    upsert_transfer(row);

    return make_ok_resp<::storage_ui::Fetch_cancel_response>([&](auto& ok) { ok.cancelled = true; });
}

::storage_ui::Get_advertise_response StorageUiEngine::get_advertise(const ::storage_ui::Get_advertise_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Get_advertise_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->get_advertise(req.cid);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Get_advertise_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Get_advertise_response>([&](auto& ok) { ok.advertise = res.value; });
}

::storage_ui::Set_advertise_response StorageUiEngine::set_advertise(const ::storage_ui::Set_advertise_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Set_advertise_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->set_advertise(req.cid, req.advertise);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Set_advertise_response>(make_failure(res.error));
    }
    {
        ::storage_ui::View_state_changed_event ev;
        {
            std::lock_guard<std::mutex> lock(mu_);
            state_.advertise = req.advertise;
            ev.advertise = req.advertise;
            const auto& rows = manifests_.rows();
            for (std::size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].cid == req.cid) {
                    auto updated = rows[i];
                    updated.advertised = req.advertise;
                    manifests_.update(i, std::move(updated), {"advertised"});
                    break;
                }
            }
        }
        emit_state_change(ev);
    }
    return make_ok_resp<::storage_ui::Set_advertise_response>([&](auto& ok) { ok.advertise = req.advertise; });
}

// -- Storage Name Service (SNS, G480) --

::storage_ui::Name_publish_response StorageUiEngine::name_publish(const ::storage_ui::Name_publish_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_publish_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->name_publish(req.label, req.cid, req.seqnum);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_publish_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_publish_response>(
        [&](auto& ok) { ok.name_key = clamp_str(res.value, 128u); });
}

::storage_ui::Name_stop_publishing_response StorageUiEngine::name_stop_publishing(
    const ::storage_ui::Name_stop_publishing_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_stop_publishing_response>(
            {"unavailable", "storage client not configured"});
    }
    auto res = client_->name_stop_publishing(req.label);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_stop_publishing_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_stop_publishing_response>([&](auto& ok) { ok.stopped = true; });
}

::storage_ui::Name_list_response StorageUiEngine::name_list() {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_list_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->name_list();
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_list_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_list_response>([&](auto& ok) {
        ok.names.reserve(res.value.size());
        for (const auto& n : res.value) {
            ::storage_ui::Published_name item;
            item.label = clamp_str(n.label, 256u);
            item.cid = clamp_str(n.cid, 128u);
            item.name_key = clamp_str(n.name_key, 128u);
            ok.names.push_back(std::move(item));
        }
    });
}

::storage_ui::Name_refresh_response StorageUiEngine::name_refresh(const ::storage_ui::Name_refresh_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_refresh_response>({"unavailable", "storage client not configured"});
    }
    if (req.name_key.empty() || req.record.empty() || req.record.size() > 4096u) {
        record_error("invalid-argument", "name_key and signed record (1..4096 bytes) are required");
        return make_err_resp<::storage_ui::Name_refresh_response>(
            {"invalid-argument", "name_key and signed record (1..4096 bytes) are required"});
    }
    auto res = client_->name_refresh(req.name_key, req.record);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_refresh_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_refresh_response>([&](auto& ok) { ok.refreshed = true; });
}

::storage_ui::Name_resolve_response StorageUiEngine::name_resolve(const ::storage_ui::Name_resolve_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_resolve_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->name_resolve(req.name_key);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_resolve_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_resolve_response>([&](auto& ok) {
        ok.found = res.value.has_value();
        if (res.value.has_value()) ok.cid = clamp_str(*res.value, 128u);
    });
}

::storage_ui::Name_is_key_response StorageUiEngine::name_is_key(const ::storage_ui::Name_is_key_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_is_key_response>({"unavailable", "storage client not configured"});
    }
    auto res = client_->name_is_key(req.name_key);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_is_key_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_is_key_response>([&](auto& ok) { ok.is_key = res.value; });
}

::storage_ui::Name_resolve_key_response StorageUiEngine::name_resolve_key(
    const ::storage_ui::Name_resolve_key_request& req) {
    if (!client_) {
        return make_err_resp<::storage_ui::Name_resolve_key_response>(
            {"unavailable", "storage client not configured"});
    }
    auto res = client_->name_resolve_key(req.peer_id, req.label);
    if (!res.ok) {
        record_error(res.error.code, res.error.detail);
        return make_err_resp<::storage_ui::Name_resolve_key_response>(make_failure(res.error));
    }
    return make_ok_resp<::storage_ui::Name_resolve_key_response>([&](auto& ok) {
        ok.found = res.value.has_value();
        if (res.value.has_value()) ok.cid = clamp_str(*res.value, 128u);
    });
}

}  // namespace storage_ui_backend
