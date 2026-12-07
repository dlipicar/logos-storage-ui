#include "logos_storage_client.hpp"

#include "storage_module_client.hpp"
#include "storage_module_schema.hpp"

#include <logos/sdk/cbor.hpp>
#include <logos/sdk/codec.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <random>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace storage_ui_backend {

namespace {

using namespace ::logos::sdk;
using ::logos::client::StorageModuleClient;

template <class T>
concept HasFailureField = requires(T t) { t.failure; };

template <class Enum>
std::string enum_to_wire_string(Enum value, std::string_view fallback) {
    auto enc = ::logos::sdk::encode(value);
    if (!enc) return std::string(fallback);
    auto dec = ::logos::sdk::cbor::decode(*enc);
    if (!dec || dec->kind() != ::logos::sdk::cbor::Kind::Text) return std::string(fallback);
    return std::string(dec->text_view());
}

template <class Enum>
Enum wire_string_to_enum(std::string_view text, Enum fallback) {
    const auto bytes = ::logos::sdk::cbor::encode(::logos::sdk::cbor::Value::text(std::string(text)));
    auto dec = ::logos::sdk::decode<Enum>(bytes);
    return dec ? *dec : fallback;
}

std::string sdk_error_code_to_str(ErrorCode code) {
    switch (code) {
        case ErrorCode::Ok:
            return "ok";
        case ErrorCode::MethodNotFound:
            return "method-not-found";
        case ErrorCode::InvalidParams:
            return "invalid-argument";
        case ErrorCode::NotAuthorised:
            return "not-authorised";
        case ErrorCode::Transport:
            return "transport";
        case ErrorCode::Timeout:
            return "timed-out";
        case ErrorCode::VersionMismatch:
            return "version-mismatch";
        case ErrorCode::Module:
            return "module-error";
        case ErrorCode::NotReady:
            return "not-ready";
        case ErrorCode::Cancelled:
            return "cancelled";
    }
    return "unavailable";
}

template <class T>
ClientResult<T> from_sdk_failure(const Failure& f) {
    return ClientResult<T>::failure(sdk_error_code_to_str(f.code), f.message.value_or(""));
}

template <class Out, class CoreResp, class ExtractOk>
ClientResult<Out> unwrap_core_result(Result<CoreResp>&& r, ExtractOk&& extract) {
    if (!r) return from_sdk_failure<Out>(r.error());
    return std::visit(
        [&](const auto& arm) -> ClientResult<Out> {
            using Arm = std::decay_t<decltype(arm)>;
            if constexpr (HasFailureField<Arm>) {
                return ClientResult<Out>::failure(
                    enum_to_wire_string(arm.failure.code, "failed"),
                    arm.failure.detail.value_or(""));
            } else {
                return ClientResult<Out>::success(extract(arm));
            }
        },
        r->arm);
}

}  // namespace

LogosStorageClient::LogosStorageClient(const Services& services, std::uint64_t call_timeout_ms)
    : route_set_(RouteSet::create(services)),
      schema_cbor_(storage_ui_schemas::kStorageModuleSchemaCbor.begin(),
                   storage_ui_schemas::kStorageModuleSchemaCbor.end()),
      timeout_ms_(call_timeout_ms) {}

LogosStorageClient::~LogosStorageClient() { close(); }

void LogosStorageClient::close() noexcept {
    closed_.store(true, std::memory_order_release);
    std::optional<Route> prev;
    {
        std::lock_guard<std::mutex> lock(route_mu_);
        prev = std::move(route_);
        route_.reset();
        route_alive_.reset();
    }
    if (prev) prev->release();
    route_set_.close();
}

Result<Route> LogosStorageClient::ensure_route(bool* was_cached) {
    if (was_cached) *was_cached = false;
    if (closed_.load(std::memory_order_acquire) || !route_set_) {
        return unexpected(Failure(ErrorCode::NotReady, "storage_ui_backend is stopping"));
    }
    {
        std::lock_guard<std::mutex> lock(route_mu_);
        if (route_ && route_alive_ && route_alive_->load(std::memory_order_acquire)) {
            if (was_cached) *was_cached = true;
            return *route_;
        }
    }

    std::lock_guard<std::mutex> open_lock(route_open_mu_);
    if (closed_.load(std::memory_order_acquire) || !route_set_) {
        return unexpected(Failure(ErrorCode::NotReady, "storage_ui_backend is stopping"));
    }
    {
        std::lock_guard<std::mutex> lock(route_mu_);
        if (route_ && route_alive_ && route_alive_->load(std::memory_order_acquire)) {
            if (was_cached) *was_cached = true;
            return *route_;
        }
    }

    static std::atomic<std::uint64_t> rk_seq{0};
    static const std::uint64_t rk_nonce = [] {
        std::random_device rd;
        const auto t = static_cast<std::uint64_t>(
            std::chrono::system_clock::now().time_since_epoch().count());
        return (static_cast<std::uint64_t>(rd()) << 32) ^ static_cast<std::uint64_t>(rd()) ^ t;
    }();
    RouteRequest req;
    req.cardinality = RouteCardinality::Single;
    req.contract_root = ::logos::sdk::gen::doc_storage::document.root;
    req.schema_cbor = schema_cbor_;
    req.request_key = "sui-" + std::to_string(rk_nonce) + "-" +
                      std::to_string(rk_seq.fetch_add(1, std::memory_order_relaxed) + 1);

    auto alive = std::make_shared<std::atomic<bool>>(true);
    auto opened = route_set_.open_route(req, [alive](ErrorCode) {
        alive->store(false, std::memory_order_release);
    });
    if (!opened) return unexpected(std::move(opened).error());

    std::optional<Route> chosen;
    std::optional<Failure> first_err;
    std::vector<Route> extras;
    for (auto& o : opened->routes) {
        if (!o.route) {
            if (!first_err) first_err = o.route.error();
            continue;
        }
        if (!chosen) {
            chosen = std::move(*o.route);
        } else {
            extras.push_back(std::move(*o.route));
        }
    }
    for (const auto& extra : extras) extra.release();

    if (!chosen) {
        if (first_err) return unexpected(std::move(*first_err));
        return unexpected(Failure(ErrorCode::NotReady, "no storage_module v2 provider available"));
    }

    std::optional<Route> replaced;
    {
        std::lock_guard<std::mutex> lock(route_mu_);
        if (route_) replaced = std::move(route_);
        route_ = *chosen;
        route_alive_ = std::move(alive);
    }
    if (replaced) replaced->release();
    return *chosen;
}

void LogosStorageClient::invalidate_route(std::uint64_t route_id) noexcept {
    std::optional<Route> to_release;
    {
        std::lock_guard<std::mutex> lock(route_mu_);
        if (route_ && route_->route_id() == route_id) {
            to_release = std::move(route_);
            route_.reset();
            route_alive_.reset();
        }
    }
    if (to_release) to_release->release();
}

template <class CoreResp, class PrepareFn>
Result<CoreResp> LogosStorageClient::invoke_route(PrepareFn&& prepare_fn, std::uint64_t timeout_ms) {
    auto is_stale_route_err = [](ErrorCode c) {
        return c == ErrorCode::NotReady || c == ErrorCode::Transport || c == ErrorCode::NotAuthorised;
    };

    for (int attempt = 0; attempt < 2; ++attempt) {
        bool was_cached = false;
        auto route = ensure_route(&was_cached);
        if (!route) return unexpected(std::move(route).error());
        const std::uint64_t rid = route->route_id();

        struct WaitState {
            std::mutex mu;
            std::condition_variable cv;
            bool done = false;
            Result<CoreResp> result = unexpected(Failure(ErrorCode::Timeout, "storage_module call timed out"));
        };
        auto wait = std::make_shared<WaitState>();

        StorageModuleClient client(*route);
        auto prepared = prepare_fn(client, [wait](Result<CoreResp> r) {
            {
                std::lock_guard<std::mutex> lock(wait->mu);
                wait->result = std::move(r);
                wait->done = true;
            }
            wait->cv.notify_one();
        });
        if (!prepared) {
            if (is_stale_route_err(prepared.error().code)) {
                invalidate_route(rid);
                if (attempt == 0 && was_cached) continue;
            }
            return unexpected(std::move(prepared).error());
        }
        if (auto sub = prepared->submit(); !sub) {
            prepared->release();
            if (is_stale_route_err(sub.error().code)) {
                invalidate_route(rid);
                if (attempt == 0 && was_cached) continue;
            }
            return unexpected(std::move(sub).error());
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms + 2000u);
        std::unique_lock<std::mutex> lock(wait->mu);
        while (!wait->done) {
            const auto now = std::chrono::steady_clock::now();
            if (closed_.load(std::memory_order_acquire) || now >= deadline) {
                lock.unlock();
                prepared->cancel();
                prepared->release();
                return closed_.load(std::memory_order_acquire)
                           ? unexpected(Failure(ErrorCode::Cancelled, "module shutting down"))
                           : unexpected(Failure(ErrorCode::Timeout, "storage_module call timed out"));
            }
            wait->cv.wait_until(lock, std::min(deadline, now + std::chrono::milliseconds(50)));
        }
        Result<CoreResp> out = std::move(wait->result);
        lock.unlock();
        prepared->release();

        if (!out && is_stale_route_err(out.error().code)) {
            invalidate_route(rid);
            if (attempt == 0 && was_cached) continue;
        }
        return out;
    }
    return unexpected(Failure(ErrorCode::NotReady, "storage_module route unavailable"));
}

ClientResult<StartResult> LogosStorageClient::start() {
    ::storage::Start_request req;
    auto r = invoke_route<::storage::Start_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_start(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<StartResult>(std::move(r), [](const auto& ok) {
        return StartResult{enum_to_wire_string(ok.readiness, "starting")};
    });
}

ClientResult<StopResult> LogosStorageClient::stop(std::optional<std::uint32_t> drain_ms) {
    ::storage::Stop_request req;
    req.drain_ms = drain_ms;
    const std::uint64_t wait_ms = drain_ms.value_or(30000u) + 10000u;
    auto r = invoke_route<::storage::Stop_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_stop(req, wait_ms, std::forward<decltype(cb)>(cb));
        },
        wait_ms);
    return unwrap_core_result<StopResult>(std::move(r), [](const auto& ok) {
        return StopResult{ok.drained, ok.cancelled, ok.discovery_stopped};
    });
}

ClientResult<StatusResult> LogosStorageClient::status() {
    ::storage::Status_request req;
    auto r = invoke_route<::storage::Status_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_status(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<StatusResult>(std::move(r), [](const auto& ok) {
        return StatusResult{
            enum_to_wire_string(ok.node, "stopped"),
            enum_to_wire_string(ok.readiness, "offline"),
            ok.peers,
        };
    });
}

ClientResult<LibraryVersionResult> LogosStorageClient::library_version() {
    ::storage::Library_version_request req;
    auto r = invoke_route<::storage::Library_version_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_library_version(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<LibraryVersionResult>(std::move(r), [](const auto& ok) {
        return LibraryVersionResult{ok.version, ok.revision};
    });
}

ClientResult<std::string> LogosStorageClient::module_version() {
    ::storage::Module_version_request req;
    auto r = invoke_route<::storage::Module_version_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_module_version(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) { return ok.version; });
}

ClientResult<std::string> LogosStorageClient::data_dir() {
    ::storage::Data_dir_request req;
    auto r = invoke_route<::storage::Data_dir_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_data_dir(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) { return ok.path; });
}

ClientResult<std::string> LogosStorageClient::peer_id() {
    ::storage::Peer_id_request req;
    auto r = invoke_route<::storage::Peer_id_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_peer_id(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) { return ok.peer_id; });
}

ClientResult<std::string> LogosStorageClient::spr() {
    ::storage::Spr_request req;
    auto r = invoke_route<::storage::Spr_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_spr(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) { return ok.spr; });
}

ClientResult<DebugInfoResult> LogosStorageClient::debug() {
    ::storage::Debug_request req;
    auto r = invoke_route<::storage::Debug_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_debug(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<DebugInfoResult>(std::move(r), [](const auto& ok) {
        DebugInfoResult out;
        out.peer_id = ok.peer_id;
        out.addrs = ok.addrs;
        out.spr = ok.spr;
        out.routing_peers.reserve(ok.routing_table.peers.size());
        for (const auto& p : ok.routing_table.peers) {
            out.routing_peers.push_back({p.peer_id, p.addrs, p.last_seen_ms});
        }
        return out;
    });
}

ClientResult<Unit> LogosStorageClient::set_log_level(const std::string& level,
                                                     const std::vector<LogTopicSpec>& topics) {
    ::storage::Set_log_level_request req;
    req.level = wire_string_to_enum<::storage::Log_level>(level, ::storage::Log_level::Info);
    if (!topics.empty()) {
        std::remove_reference_t<decltype(*req.topics)> list;
        list.reserve(topics.size());
        for (const auto& t : topics) {
            typename decltype(list)::value_type item;
            item.topic = t.topic;
            item.level = wire_string_to_enum<::storage::Log_level>(t.level, ::storage::Log_level::Info);
            list.push_back(std::move(item));
        }
        req.topics = std::move(list);
    }
    auto r = invoke_route<::storage::Set_log_level_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_set_log_level(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<Unit> LogosStorageClient::connect(const std::string& peer_id, const std::vector<std::string>& addrs) {
    ::storage::Connect_request req;
    req.peer_id = peer_id;
    if (!addrs.empty()) req.addrs = addrs;
    auto r = invoke_route<::storage::Connect_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_connect(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<UploadCompleteResult> LogosStorageClient::upload_file(const std::string& path,
                                                                   std::optional<std::uint32_t> chunk_size,
                                                                   std::optional<bool> advertise,
                                                                   const ProgressFn& on_progress) {
    auto route = ensure_route();
    if (!route) return from_sdk_failure<UploadCompleteResult>(route.error());

    std::optional<Subscription> progress_sub;
    if (on_progress) {
        StorageModuleClient sub_client(*route);
        auto sub = sub_client.subscribe_upload_progress_event(
            [on_progress](const ::storage::Upload_progress_event& ev) { on_progress(ev.bytes, ev.total); });
        if (sub) progress_sub = std::move(*sub);
    }

    ::storage::Upload_file_request req;
    req.path = path;
    req.chunk_size = chunk_size;
    req.advertise = advertise;
    const std::uint64_t transfer_timeout_ms = 300000u;
    auto r = invoke_route<::storage::Upload_file_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_upload_file(req, transfer_timeout_ms, std::forward<decltype(cb)>(cb));
        },
        transfer_timeout_ms);

    if (progress_sub) (void)progress_sub->unsubscribe();

    return unwrap_core_result<UploadCompleteResult>(std::move(r), [](const auto& ok) {
        return UploadCompleteResult{ok.cid, ok.locator};
    });
}

ClientResult<std::string> LogosStorageClient::upload_init(const std::optional<std::string>& filename,
                                                          const std::optional<std::string>& mimetype,
                                                          std::optional<std::uint32_t> chunk_size,
                                                          std::optional<bool> advertise) {
    ::storage::Upload_init_request req;
    req.filename = filename;
    req.mimetype = mimetype;
    req.chunk_size = chunk_size;
    req.advertise = advertise;
    auto r = invoke_route<::storage::Upload_init_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_upload_init(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) { return ok.session; });
}

ClientResult<std::uint64_t> LogosStorageClient::upload_chunk(const std::string& session,
                                                             const std::vector<std::uint8_t>& data) {
    ::storage::Upload_chunk_request req;
    req.session = session;
    req.data = data;
    auto r = invoke_route<::storage::Upload_chunk_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_upload_chunk(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::uint64_t>(std::move(r), [](const auto& ok) { return ok.bytes; });
}

ClientResult<UploadCompleteResult> LogosStorageClient::upload_finalize(const std::string& session) {
    ::storage::Upload_finalize_request req;
    req.session = session;
    const std::uint64_t fin_timeout_ms = 120000u;
    auto r = invoke_route<::storage::Upload_finalize_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_upload_finalize(req, fin_timeout_ms, std::forward<decltype(cb)>(cb));
        },
        fin_timeout_ms);
    return unwrap_core_result<UploadCompleteResult>(std::move(r), [](const auto& ok) {
        return UploadCompleteResult{ok.cid, ok.locator};
    });
}

ClientResult<Unit> LogosStorageClient::upload_cancel(const std::string& session) {
    ::storage::Upload_cancel_request req;
    req.session = session;
    auto r = invoke_route<::storage::Upload_cancel_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_upload_cancel(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<std::uint64_t> LogosStorageClient::download_to_file(const std::string& cid,
                                                                 const std::string& path,
                                                                 std::optional<bool> local,
                                                                 std::optional<bool> is_private,
                                                                 std::optional<std::uint32_t> chunk_size,
                                                                 const ProgressFn& on_progress) {
    auto route = ensure_route();
    if (!route) return from_sdk_failure<std::uint64_t>(route.error());

    std::optional<Subscription> progress_sub;
    if (on_progress) {
        StorageModuleClient sub_client(*route);
        auto sub = sub_client.subscribe_download_progress_event(
            [on_progress](const ::storage::Download_progress_event& ev) { on_progress(ev.bytes, ev.total); });
        if (sub) progress_sub = std::move(*sub);
    }

    ::storage::Download_to_file_request req;
    req.cid = cid;
    req.path = path;
    req.local = local;
    req.private_ = is_private;
    req.chunk_size = chunk_size;
    const std::uint64_t transfer_timeout_ms = 300000u;
    auto r = invoke_route<::storage::Download_to_file_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_download_to_file(req, transfer_timeout_ms, std::forward<decltype(cb)>(cb));
        },
        transfer_timeout_ms);

    if (progress_sub) (void)progress_sub->unsubscribe();

    return unwrap_core_result<std::uint64_t>(std::move(r), [](const auto& ok) { return ok.bytes; });
}

ClientResult<DownloadInitResult> LogosStorageClient::download_init(const std::string& cid,
                                                                   std::optional<bool> local,
                                                                   std::optional<bool> is_private) {
    ::storage::Download_init_request req;
    req.cid = cid;
    req.local = local;
    req.private_ = is_private;
    auto r = invoke_route<::storage::Download_init_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_download_init(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<DownloadInitResult>(std::move(r), [](const auto& ok) {
        return DownloadInitResult{ok.session, ok.size};
    });
}

ClientResult<DownloadChunkResult> LogosStorageClient::download_chunk(const std::string& session,
                                                                     std::optional<std::uint32_t> max_bytes) {
    ::storage::Download_chunk_request req;
    req.session = session;
    req.max = max_bytes;
    auto r = invoke_route<::storage::Download_chunk_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_download_chunk(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<DownloadChunkResult>(std::move(r), [](const auto& ok) {
        return DownloadChunkResult{ok.data, ok.eof};
    });
}

ClientResult<Unit> LogosStorageClient::download_cancel(const std::string& session) {
    ::storage::Download_cancel_request req;
    req.session = session;
    auto r = invoke_route<::storage::Download_cancel_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_download_cancel(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<ManifestInfo> LogosStorageClient::download_manifest(const std::string& cid,
                                                                 std::optional<bool> is_private) {
    ::storage::Download_manifest_request req;
    req.cid = cid;
    req.private_ = is_private;
    auto r = invoke_route<::storage::Download_manifest_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_download_manifest(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<ManifestInfo>(std::move(r), [&](const auto& ok) {
        ManifestInfo m;
        m.cid = cid;
        m.tree_cid = ok.tree_cid;
        m.dataset_size = ok.dataset_size;
        m.block_size = ok.block_size;
        m.filename = ok.filename;
        m.mimetype = ok.mimetype;
        return m;
    });
}

ClientResult<bool> LogosStorageClient::exists(const std::string& cid) {
    ::storage::Exists_request req;
    req.cid = cid;
    auto r = invoke_route<::storage::Exists_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_exists(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<bool>(std::move(r), [](const auto& ok) { return ok.exists; });
}

ClientResult<std::string> LogosStorageClient::remove(const std::string& cid) {
    ::storage::Remove_request req;
    req.cid = cid;
    auto r = invoke_route<::storage::Remove_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_remove(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) {
        return enum_to_wire_string(ok.removed, "dataset");
    });
}

ClientResult<std::uint64_t> LogosStorageClient::fetch(const std::string& cid, std::optional<bool> is_private) {
    ::storage::Fetch_request req;
    req.cid = cid;
    req.private_ = is_private;
    auto r = invoke_route<::storage::Fetch_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_fetch(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::uint64_t>(std::move(r), [](const auto& ok) { return ok.download_id; });
}

ClientResult<FetchStatusResult> LogosStorageClient::fetch_status(const std::string& cid, std::uint64_t download_id) {
    ::storage::Fetch_status_request req;
    req.cid = cid;
    req.download_id = download_id;
    auto r = invoke_route<::storage::Fetch_status_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_fetch_status(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<FetchStatusResult>(std::move(r), [](const auto& ok) {
        return FetchStatusResult{ok.blocks_done, ok.blocks_total, ok.done};
    });
}

ClientResult<Unit> LogosStorageClient::fetch_cancel(const std::string& cid, std::uint64_t download_id) {
    ::storage::Fetch_cancel_request req;
    req.cid = cid;
    req.download_id = download_id;
    auto r = invoke_route<::storage::Fetch_cancel_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_fetch_cancel(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<SpaceResult> LogosStorageClient::space() {
    ::storage::Space_request req;
    auto r = invoke_route<::storage::Space_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_space(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<SpaceResult>(std::move(r), [](const auto& ok) {
        return SpaceResult{ok.total_blocks, ok.quota_max_bytes, ok.quota_used_bytes, ok.quota_reserved_bytes};
    });
}

ClientResult<ManifestsPage> LogosStorageClient::manifests(const std::optional<std::string>& after,
                                                          std::optional<std::uint16_t> limit) {
    ::storage::Manifests_request req;
    req.after = after;
    req.limit = limit;
    auto r = invoke_route<::storage::Manifests_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_manifests(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<ManifestsPage>(std::move(r), [](const auto& ok) {
        ManifestsPage page;
        page.manifests.reserve(ok.manifests.size());
        for (const auto& m : ok.manifests) {
            ManifestInfo info;
            info.cid = m.cid;
            info.tree_cid = m.tree_cid;
            info.dataset_size = m.dataset_size;
            info.filename = m.filename;
            info.mimetype = m.mimetype;
            page.manifests.push_back(std::move(info));
        }
        page.next = ok.next;
        return page;
    });
}

ClientResult<bool> LogosStorageClient::get_advertise(const std::string& cid) {
    ::storage::Get_advertise_request req;
    req.cid = cid;
    auto r = invoke_route<::storage::Get_advertise_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_get_advertise(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<bool>(std::move(r), [](const auto& ok) { return ok.advertise; });
}

ClientResult<Unit> LogosStorageClient::set_advertise(const std::string& cid, bool advertise) {
    ::storage::Set_advertise_request req;
    req.cid = cid;
    req.advertise = advertise;
    auto r = invoke_route<::storage::Set_advertise_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_set_advertise(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<std::string> LogosStorageClient::name_publish(const std::string& label,
                                                           const std::string& cid,
                                                           std::optional<std::uint64_t> seqnum) {
    ::storage::Name_publish_request req;
    req.label = label;
    req.cid = cid;
    req.seqnum = seqnum;
    auto r = invoke_route<::storage::Name_publish_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_name_publish(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::string>(std::move(r), [](const auto& ok) { return ok.name_key; });
}

ClientResult<Unit> LogosStorageClient::name_stop_publishing(const std::string& label) {
    ::storage::Name_stop_publishing_request req;
    req.label = label;
    auto r = invoke_route<::storage::Name_stop_publishing_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_name_stop_publishing(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<Unit> LogosStorageClient::name_refresh(const std::string& name_key) {
    ::storage::Name_refresh_request req;
    req.name_key = name_key;
    auto r = invoke_route<::storage::Name_refresh_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_name_refresh(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<Unit>(std::move(r), [](const auto&) { return Unit{}; });
}

ClientResult<std::optional<std::string>> LogosStorageClient::name_resolve(const std::string& name_key) {
    ::storage::Name_resolve_request req;
    req.name_key = name_key;
    auto r = invoke_route<::storage::Name_resolve_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_name_resolve(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::optional<std::string>>(std::move(r), [](const auto& ok) { return ok.cid; });
}

ClientResult<bool> LogosStorageClient::name_is_key(const std::string& name_key) {
    ::storage::Name_is_key_request req;
    req.name_key = name_key;
    auto r = invoke_route<::storage::Name_is_key_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_name_is_key(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<bool>(std::move(r), [](const auto& ok) { return ok.is_key; });
}

ClientResult<std::optional<std::string>> LogosStorageClient::name_resolve_key(const std::string& peer_id,
                                                                              const std::string& label) {
    ::storage::Name_resolve_key_request req;
    req.peer_id = peer_id;
    req.label = label;
    auto r = invoke_route<::storage::Name_resolve_key_response>(
        [&](StorageModuleClient& c, auto&& cb) {
            return c.prepare_name_resolve_key(req, timeout_ms_, std::forward<decltype(cb)>(cb));
        },
        timeout_ms_);
    return unwrap_core_result<std::optional<std::string>>(std::move(r), [](const auto& ok) { return ok.cid; });
}

}  // namespace storage_ui_backend
