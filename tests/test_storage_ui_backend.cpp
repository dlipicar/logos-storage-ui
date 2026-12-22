// Comprehensive C++20 unit + C ABI contract test suite for `storage_ui_backend`
// (`logos-storage-ui` v2 on `logos-core-nim`, `placement: "sandbox"`, `permissions: []`).

#include "storage_client_iface.hpp"
#include "storage_module_client.hpp"
#include "storage_ui_backend.hpp"
#include "storage_ui_engine.hpp"

#include <logos/sdk/abi.hpp>
#include <logos/sdk/cbor.hpp>
#include <logos/sdk/codec.hpp>

#include <dlfcn.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace {

int g_checks = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "FAIL [" << __FILE__ << ":" << __LINE__ << "]: " #cond << "\n"; \
            std::abort();                                                                \
        }                                                                                \
        ++g_checks;                                                                      \
    } while (0)

template <class T>
concept HasFailureField = requires(T t) { t.failure; };

template <class Resp>
bool is_ok_resp(const Resp& r) {
    return std::visit(
        [](const auto& arm) { return !HasFailureField<std::decay_t<decltype(arm)>>; },
        r.arm);
}

template <class Resp, class Fn>
void with_ok(const Resp& r, Fn&& fn) {
    std::visit(
        [&](const auto& arm) {
            if constexpr (!HasFailureField<std::decay_t<decltype(arm)>>) {
                fn(arm);
            } else {
                std::cerr << "Expected OK arm, got failure: " << arm.failure.code << "\n";
                std::abort();
            }
        },
        r.arm);
}

template <class Resp>
::storage_ui::Failure get_failure(const Resp& r) {
    ::storage_ui::Failure out;
    std::visit(
        [&](const auto& arm) {
            if constexpr (HasFailureField<std::decay_t<decltype(arm)>>) {
                out = arm.failure;
            } else {
                std::cerr << "Expected failure arm, got OK\n";
                std::abort();
            }
        },
        r.arm);
    return out;
}

class MockStorageClient final : public storage_ui_backend::IStorageClient {
public:
    using Unit = storage_ui_backend::Unit;
    template <class T>
    using R = storage_ui_backend::ClientResult<T>;

    bool running = false;
    std::uint32_t peers = 3;
    std::string cur_log_level = "info";
    std::optional<std::uint32_t> last_drain_ms;
    std::string last_connected_peer;

    std::unordered_map<std::string, std::vector<std::uint8_t>> store;
    std::unordered_map<std::string, storage_ui_backend::ManifestInfo> manifests_map;
    std::unordered_map<std::string, bool> advertise_map;
    std::unordered_map<std::string, std::vector<std::uint8_t>> upload_bufs;
    std::unordered_map<std::string, std::string> upload_filenames;
    std::unordered_map<std::string, std::pair<std::string, std::size_t>> download_pos;
    std::unordered_map<std::string, std::string> sns_label_to_key;
    std::unordered_map<std::string, std::string> sns_key_to_cid;
    std::string last_refreshed_key;
    std::string last_refreshed_record;
    std::size_t name_refresh_calls = 0;
    std::uint64_t next_id = 1;
    std::uint64_t fetch_seq = 100;
    bool fetch_cancelled = false;

    R<storage_ui_backend::StartResult> start() override {
        running = true;
        return R<storage_ui_backend::StartResult>::success({"ready"});
    }

    R<storage_ui_backend::StopResult> stop(std::optional<std::uint32_t> drain_ms) override {
        last_drain_ms = drain_ms;
        running = false;
        return R<storage_ui_backend::StopResult>::success({2u, 0u, true});
    }

    R<storage_ui_backend::StatusResult> status() override {
        return R<storage_ui_backend::StatusResult>::success({
            running ? "running" : "stopped",
            running ? "ready" : "offline",
            running ? peers : 0u,
        });
    }

    R<storage_ui_backend::LibraryVersionResult> library_version() override {
        return R<storage_ui_backend::LibraryVersionResult>::success({"0.6.0", "e614fea3"});
    }

    R<std::string> module_version() override { return R<std::string>::success("2.0.0"); }
    R<std::string> data_dir() override { return R<std::string>::success("/var/lib/logos/storage"); }
    R<std::string> peer_id() override { return R<std::string>::success("16Uiu2HAmMockPeerId"); }
    R<std::string> spr() override { return R<std::string>::success("spr:MockSprRecord"); }

    R<storage_ui_backend::DebugInfoResult> debug() override {
        storage_ui_backend::DebugInfoResult d;
        d.peer_id = "16Uiu2HAmMockPeerId";
        d.addrs = {"/ip4/127.0.0.1/tcp/8070"};
        d.spr = "spr:MockSprRecord";
        d.routing_peers.push_back({"16Uiu2HAmRemotePeer1", {"/ip4/10.0.0.2/tcp/8070"}, 42u});
        return R<storage_ui_backend::DebugInfoResult>::success(std::move(d));
    }

    R<Unit> set_log_level(const std::string& level,
                          const std::vector<storage_ui_backend::LogTopicSpec>&) override {
        cur_log_level = level;
        return R<Unit>::success({});
    }

    R<Unit> connect(const std::string& peer_id, const std::vector<std::string>&) override {
        last_connected_peer = peer_id;
        ++peers;
        return R<Unit>::success({});
    }

    R<storage_ui_backend::UploadCompleteResult> upload_file(const std::string& path,
                                                            std::optional<std::uint32_t>,
                                                            std::optional<bool> advertise,
                                                            const storage_ui_backend::ProgressFn& on_progress) override {
        if (path.find("..") != std::string::npos) {
            return R<storage_ui_backend::UploadCompleteResult>::failure("invalid-path", "path contains ..");
        }
        if (on_progress) {
            on_progress(512u, 1024u);
            on_progress(1024u, 1024u);
        }
        const std::string cid = "zDvFileCid" + std::to_string(next_id++);
        store[cid] = std::vector<std::uint8_t>(1024u, 0xAB);
        storage_ui_backend::ManifestInfo m;
        m.cid = cid;
        m.tree_cid = "zTree" + cid;
        m.dataset_size = 1024u;
        m.block_size = 65536u;
        m.filename = "imported.bin";
        manifests_map[cid] = m;
        advertise_map[cid] = advertise.value_or(false);
        return R<storage_ui_backend::UploadCompleteResult>::success({cid, {0x01, 0x02, 0x03, 0x04}});
    }

    R<std::string> upload_init(const std::optional<std::string>& filename,
                               const std::optional<std::string>&,
                               std::optional<std::uint32_t>,
                               std::optional<bool>) override {
        const std::string sess = "0000000000000000000000000000000" + std::to_string(next_id++);
        upload_bufs[sess] = {};
        upload_filenames[sess] = filename.value_or("unnamed.dat");
        return R<std::string>::success(sess);
    }

    R<std::uint64_t> upload_chunk(const std::string& session, const std::vector<std::uint8_t>& data) override {
        auto it = upload_bufs.find(session);
        if (it == upload_bufs.end()) return R<std::uint64_t>::failure("session-unknown", "unknown session");
        it->second.insert(it->second.end(), data.begin(), data.end());
        return R<std::uint64_t>::success(it->second.size());
    }

    R<storage_ui_backend::UploadCompleteResult> upload_finalize(const std::string& session) override {
        auto it = upload_bufs.find(session);
        if (it == upload_bufs.end()) {
            return R<storage_ui_backend::UploadCompleteResult>::failure("session-unknown", "unknown session");
        }
        const std::string cid = "zDvChunkCid" + std::to_string(next_id++);
        store[cid] = it->second;
        storage_ui_backend::ManifestInfo m;
        m.cid = cid;
        m.tree_cid = "zTree" + cid;
        m.dataset_size = it->second.size();
        m.block_size = 65536u;
        m.filename = upload_filenames[session];
        m.mimetype = "application/octet-stream";
        manifests_map[cid] = m;
        advertise_map[cid] = false;
        upload_bufs.erase(it);
        return R<storage_ui_backend::UploadCompleteResult>::success({cid, {0xAA, 0xBB, 0xCC}});
    }

    R<Unit> upload_cancel(const std::string& session) override {
        if (upload_bufs.erase(session) == 0) return R<Unit>::failure("session-unknown", "unknown session");
        return R<Unit>::success({});
    }

    R<std::uint64_t> download_to_file(const std::string& cid,
                                      const std::string&,
                                      std::optional<bool>,
                                      std::optional<bool>,
                                      std::optional<std::uint32_t>,
                                      const storage_ui_backend::ProgressFn& on_progress) override {
        auto it = store.find(cid);
        if (it == store.end()) return R<std::uint64_t>::failure("not-found", "cid missing");
        const std::uint64_t total = it->second.size();
        if (on_progress) {
            on_progress(total / 2, total);
            on_progress(total, total);
        }
        return R<std::uint64_t>::success(total);
    }

    R<storage_ui_backend::DownloadInitResult> download_init(const std::string& cid,
                                                            std::optional<bool>,
                                                            std::optional<bool>) override {
        auto it = store.find(cid);
        if (it == store.end()) {
            return R<storage_ui_backend::DownloadInitResult>::failure("not-found", "cid missing");
        }
        const std::string sess = "ddddddddddddddddddddddddddddddd" + std::to_string(next_id++);
        download_pos[sess] = {cid, 0u};
        return R<storage_ui_backend::DownloadInitResult>::success({sess, it->second.size()});
    }

    R<storage_ui_backend::DownloadChunkResult> download_chunk(const std::string& session,
                                                              std::optional<std::uint32_t> max_bytes) override {
        auto it = download_pos.find(session);
        if (it == download_pos.end()) {
            return R<storage_ui_backend::DownloadChunkResult>::failure("session-unknown", "unknown session");
        }
        const auto& blob = store.at(it->second.first);
        const std::size_t off = it->second.second;
        const std::size_t max_len = max_bytes.value_or(1048576u);
        const std::size_t take = std::min(max_len, blob.size() - off);
        std::vector<std::uint8_t> slice(blob.begin() + static_cast<std::ptrdiff_t>(off),
                                        blob.begin() + static_cast<std::ptrdiff_t>(off + take));
        it->second.second += take;
        const bool eof = (it->second.second >= blob.size());
        if (eof) download_pos.erase(it);
        return R<storage_ui_backend::DownloadChunkResult>::success({std::move(slice), eof});
    }

    R<Unit> download_cancel(const std::string& session) override {
        download_pos.erase(session);
        return R<Unit>::success({});
    }

    R<storage_ui_backend::ManifestInfo> download_manifest(const std::string& cid, std::optional<bool>) override {
        auto it = manifests_map.find(cid);
        if (it == manifests_map.end()) {
            return R<storage_ui_backend::ManifestInfo>::failure("not-found", "manifest missing");
        }
        return R<storage_ui_backend::ManifestInfo>::success(it->second);
    }

    R<bool> exists(const std::string& cid) override { return R<bool>::success(store.contains(cid)); }

    R<std::string> remove(const std::string& cid) override {
        if (!manifests_map.contains(cid)) return R<std::string>::failure("not-found", "not found");
        manifests_map.erase(cid);
        store.erase(cid);
        advertise_map.erase(cid);
        return R<std::string>::success("dataset");
    }

    R<std::uint64_t> fetch(const std::string&, std::optional<bool>) override {
        return R<std::uint64_t>::success(++fetch_seq);
    }

    R<storage_ui_backend::FetchStatusResult> fetch_status(const std::string&, std::uint64_t) override {
        return R<storage_ui_backend::FetchStatusResult>::success({8u, 10u, false});
    }

    R<Unit> fetch_cancel(const std::string&, std::uint64_t) override {
        fetch_cancelled = true;
        return R<Unit>::success({});
    }

    R<storage_ui_backend::SpaceResult> space() override {
        std::uint64_t used = 0;
        for (const auto& [_, b] : store) used += b.size();
        return R<storage_ui_backend::SpaceResult>::success(
            {static_cast<std::uint64_t>(store.size()), 1073741824u, used, 4096u});
    }

    R<storage_ui_backend::ManifestsPage> manifests(const std::optional<std::string>&,
                                                   std::optional<std::uint16_t>) override {
        storage_ui_backend::ManifestsPage page;
        for (const auto& [_, m] : manifests_map) page.manifests.push_back(m);
        return R<storage_ui_backend::ManifestsPage>::success(std::move(page));
    }

    R<bool> get_advertise(const std::string& cid) override {
        auto it = advertise_map.find(cid);
        if (it == advertise_map.end()) return R<bool>::failure("not-found", "missing");
        return R<bool>::success(it->second);
    }

    R<Unit> set_advertise(const std::string& cid, bool advertise) override {
        if (!manifests_map.contains(cid)) return R<Unit>::failure("not-found", "missing");
        advertise_map[cid] = advertise;
        return R<Unit>::success({});
    }

    R<std::string> name_publish(const std::string& label,
                                const std::string& cid,
                                std::optional<std::uint64_t>) override {
        const std::string key = "k51qzi5uqu5mock" + label;
        sns_label_to_key[label] = key;
        sns_key_to_cid[key] = cid;
        return R<std::string>::success(key);
    }

    R<Unit> name_stop_publishing(const std::string& label) override {
        auto it = sns_label_to_key.find(label);
        if (it != sns_label_to_key.end()) {
            sns_key_to_cid.erase(it->second);
            sns_label_to_key.erase(it);
        }
        return R<Unit>::success({});
    }

    R<std::vector<storage_ui_backend::PublishedNameInfo>> name_list() override {
        std::vector<storage_ui_backend::PublishedNameInfo> out;
        out.reserve(sns_label_to_key.size());
        for (const auto& [label, key] : sns_label_to_key) {
            auto cid_it = sns_key_to_cid.find(key);
            out.push_back({label, cid_it != sns_key_to_cid.end() ? cid_it->second : "", key});
        }
        return R<std::vector<storage_ui_backend::PublishedNameInfo>>::success(std::move(out));
    }

    R<Unit> name_refresh(const std::string& name_key, const std::string& record) override {
        ++name_refresh_calls;
        if (record.empty()) return R<Unit>::failure("invalid-argument", "empty signed record");
        if (!sns_key_to_cid.contains(name_key)) return R<Unit>::failure("invalid-argument", "unknown key");
        last_refreshed_key = name_key;
        last_refreshed_record = record;
        return R<Unit>::success({});
    }

    R<std::optional<std::string>> name_resolve(const std::string& name_key) override {
        auto it = sns_key_to_cid.find(name_key);
        if (it == sns_key_to_cid.end()) return R<std::optional<std::string>>::success(std::nullopt);
        return R<std::optional<std::string>>::success(it->second);
    }

    R<bool> name_is_key(const std::string& name_key) override {
        return R<bool>::success(name_key.starts_with("k51q"));
    }

    R<std::optional<std::string>> name_resolve_key(const std::string&, const std::string& label) override {
        auto it = sns_label_to_key.find(label);
        if (it == sns_label_to_key.end()) return R<std::optional<std::string>>::success(std::nullopt);
        return R<std::optional<std::string>>::success(sns_key_to_cid[it->second]);
    }
};

void test_engine_full_surface() {
    std::cout << "[1/3] Testing StorageUiEngine across all storage_module v3 operations...\n";
    auto mock = std::make_shared<MockStorageClient>();

    std::vector<::storage_ui::View_state_changed_event> state_events;
    std::vector<::storage_ui::Error_event> error_events;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> manifest_deltas;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> transfer_deltas;

    storage_ui_backend::EngineCallbacks cb;
    cb.on_view_state_changed = [&](const ::storage_ui::View_state_changed_event& ev) {
        state_events.push_back(ev);
    };
    cb.on_error = [&](const ::storage_ui::Error_event& ev) { error_events.push_back(ev); };
    cb.on_manifests_delta = [&](std::string_view id, std::span<const std::uint8_t> bytes) -> ::logos::sdk::Result<void> {
        manifest_deltas.emplace_back(std::string(id), std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        return {};
    };
    cb.on_transfers_delta = [&](std::string_view id, std::span<const std::uint8_t> bytes) -> ::logos::sdk::Result<void> {
        transfer_deltas.emplace_back(std::string(id), std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        return {};
    };

    storage_ui_backend::StorageUiEngine engine(mock, std::move(cb), "4.0.0");

    // Initial state
    {
        auto vs = engine.get_view_state();
        CHECK(vs.node_status == ::storage_ui::Node_status::Stopped);
        CHECK(vs.readiness == ::storage_ui::Readiness::Offline);
        CHECK(vs.ui_version == "4.0.0");
    }

    // Start node + refresh status + debug + log level + connect peer
    {
        auto sr = engine.start_node();
        with_ok(sr, [](const auto& ok) { CHECK(ok.readiness == ::storage_ui::Readiness::Ready); });

        auto vs = engine.get_view_state();
        CHECK(vs.node_status == ::storage_ui::Node_status::Running);
        CHECK(vs.peers == 3u);
        CHECK(vs.peer_id == "16Uiu2HAmMockPeerId");
        CHECK(vs.spr == "spr:MockSprRecord");
        CHECK(vs.data_dir == "/var/lib/logos/storage");
        CHECK(vs.module_version == "2.0.0");
        CHECK(vs.library_version.find("0.6.0") != std::string::npos);
        CHECK(vs.quota_max_bytes == 1073741824u);

        auto dbg = engine.get_debug_info();
        with_ok(dbg, [](const auto& ok) {
            CHECK(ok.peer_id == "16Uiu2HAmMockPeerId");
            CHECK(ok.routing_peers.size() == 1u);
        });

        ::storage_ui::Set_log_level_request ll;
        ll.level = ::storage_ui::Log_level::Debug;
        auto llr = engine.set_log_level(ll);
        with_ok(llr, [](const auto& ok) { CHECK(ok.level == ::storage_ui::Log_level::Debug); });
        CHECK(mock->cur_log_level == "debug");
        CHECK(engine.get_view_state().log_level == ::storage_ui::Log_level::Debug);

        ::storage_ui::Connect_peer_request cp;
        cp.peer_id = "16Uiu2HAmDialTarget";
        auto cpr = engine.connect_peer(cp);
        with_ok(cpr, [](const auto& ok) { CHECK(ok.connected); });
        CHECK(mock->last_connected_peer == "16Uiu2HAmDialTarget");
    }

    // Sandboxed chunked upload (`upload_init` -> `upload_chunk` -> `upload_finalize`)
    std::string uploaded_cid;
    {
        ::storage_ui::Upload_init_request init_req;
        init_req.filename = "hello.txt";
        init_req.mimetype = "text/plain";
        std::string sess;
        with_ok(engine.upload_init(init_req), [&](const auto& ok) { sess = ok.session; });
        CHECK(!sess.empty());

        const std::vector<std::uint8_t> part1 = {'H', 'e', 'l', 'l', 'o', ' '};
        const std::vector<std::uint8_t> part2 = {'L', 'o', 'g', 'o', 's', '!'};
        {
            ::storage_ui::Upload_chunk_request c1;
            c1.session = sess;
            c1.data = part1;
            with_ok(engine.upload_chunk(c1), [](const auto& ok) { CHECK(ok.bytes == 6u); });
            ::storage_ui::Upload_chunk_request c2;
            c2.session = sess;
            c2.data = part2;
            with_ok(engine.upload_chunk(c2), [](const auto& ok) { CHECK(ok.bytes == 12u); });
        }

        ::storage_ui::Upload_finalize_request fin_req;
        fin_req.session = sess;
        with_ok(engine.upload_finalize(fin_req), [&](const auto& ok) {
            uploaded_cid = ok.cid;
            CHECK(!uploaded_cid.empty());
            CHECK(ok.locator.size() == 3u);
        });

        // Verify manifests CborListSource updated and emitted map-valued BC-C3 CBOR delta
        auto msnap = engine.manifests_snapshot({});
        CHECK(msnap.total == 1u);
        CHECK(msnap.rows.size() == 1u);
        CHECK(msnap.rows[0].cid == uploaded_cid);
        CHECK(msnap.rows[0].filename == "hello.txt");
        CHECK(msnap.rows[0].dataset_size == 12u);
        CHECK(!manifest_deltas.empty());
        CHECK(manifest_deltas.back().first == "storage_ui.manifests_delta_event");
        auto dec = ::logos::sdk::cbor::decode(manifest_deltas.back().second);
        CHECK(dec && dec->kind() == ::logos::sdk::cbor::Kind::Map);
    }

    // Sandboxed chunked download (`download_init` -> `download_chunk` x2 -> `download_finalize`)
    {
        std::string dsess;
        std::uint64_t dsize = 0;
        ::storage_ui::Download_init_request di;
        di.cid = uploaded_cid;
        di.local = true;
        di.private_ = false;
        with_ok(engine.download_init(di), [&](const auto& ok) {
            dsess = ok.session;
            dsize = ok.size;
        });
        CHECK(dsize == 12u);

        std::vector<std::uint8_t> assembled;
        ::storage_ui::Download_chunk_request dc1;
        dc1.session = dsess;
        dc1.max = 5u;
        with_ok(engine.download_chunk(dc1), [&](const auto& ok) {
            CHECK(!ok.eof);
            CHECK(ok.data.size() == 5u);
            assembled.insert(assembled.end(), ok.data.begin(), ok.data.end());
        });
        ::storage_ui::Download_chunk_request dc2;
        dc2.session = dsess;
        dc2.max = 64u;
        with_ok(engine.download_chunk(dc2), [&](const auto& ok) {
            CHECK(ok.eof);
            CHECK(ok.data.size() == 7u);
            assembled.insert(assembled.end(), ok.data.begin(), ok.data.end());
        });
        CHECK(std::string(assembled.begin(), assembled.end()) == "Hello Logos!");

        ::storage_ui::Download_finalize_request dfin;
        dfin.session = dsess;
        with_ok(engine.download_finalize(dfin), [](const auto& ok) {
            CHECK(ok.finalized);
            CHECK(ok.bytes == 12u);
        });
        CHECK(!transfer_deltas.empty());
        CHECK(transfer_deltas.back().first == "storage_ui.transfers_delta_event");
    }

    // Configured import_roots / export_roots `upload_file` & `download_to_file` with scoped progress
    {
        std::vector<std::pair<std::uint64_t, std::optional<std::uint64_t>>> up_prog;
        std::string file_cid;
        ::storage_ui::Upload_file_request ufr;
        ufr.path = "/imports/test.bin";
        ufr.chunk_size = 65536u;
        ufr.advertise = true;
        with_ok(engine.upload_file(ufr,
                                   [&](std::uint64_t b, std::optional<std::uint64_t> t) { up_prog.emplace_back(b, t); }),
                [&](const auto& ok) { file_cid = ok.cid; });
        CHECK(up_prog.size() == 2u);
        CHECK(up_prog[0].first == 512u && up_prog[1].first == 1024u);

        std::vector<std::pair<std::uint64_t, std::optional<std::uint64_t>>> dn_prog;
        ::storage_ui::Download_to_file_request dfr;
        dfr.cid = file_cid;
        dfr.path = "/exports/out.bin";
        dfr.local = true;
        dfr.private_ = false;
        dfr.chunk_size = 65536u;
        with_ok(engine.download_to_file(dfr,
                                        [&](std::uint64_t b, std::optional<std::uint64_t> t) {
                                            dn_prog.emplace_back(b, t);
                                        }),
                [](const auto& ok) { CHECK(ok.bytes == 1024u); });
        CHECK(dn_prog.size() == 2u);

        // Path traversal error propagates cleanly
        ::storage_ui::Upload_file_request bad_req;
        bad_req.path = "/imports/../etc/passwd";
        auto bad = engine.upload_file(bad_req, {});
        CHECK(!is_ok_resp(bad));
        CHECK(get_failure(bad).code == "invalid-path");
        CHECK(!error_events.empty());
    }

    // Manifest / store operations: download_manifest, exists, advertise, fetch/status/cancel, remove
    {
        ::storage_ui::Exists_request ex_req;
        ex_req.cid = uploaded_cid;
        with_ok(engine.exists(ex_req), [](const auto& ok) { CHECK(ok.exists); });

        ::storage_ui::Download_manifest_request dm_req;
        dm_req.cid = uploaded_cid;
        dm_req.private_ = false;
        with_ok(engine.download_manifest(dm_req), [&](const auto& ok) { CHECK(ok.dataset_size == 12u); });

        ::storage_ui::Set_advertise_request sa_req;
        sa_req.cid = uploaded_cid;
        sa_req.advertise = true;
        with_ok(engine.set_advertise(sa_req), [](const auto& ok) { CHECK(ok.advertise); });

        ::storage_ui::Get_advertise_request ga_req;
        ga_req.cid = uploaded_cid;
        with_ok(engine.get_advertise(ga_req), [](const auto& ok) { CHECK(ok.advertise); });

        // Verify manifest row updated to advertised=true
        auto msnap = engine.manifests_snapshot({});
        bool found_adv = false;
        for (const auto& row : msnap.rows) {
            if (row.cid == uploaded_cid) found_adv = row.advertised;
        }
        CHECK(found_adv);

        std::uint64_t dl_id = 0;
        ::storage_ui::Fetch_request fq;
        fq.cid = uploaded_cid;
        fq.private_ = false;
        with_ok(engine.fetch(fq), [&](const auto& ok) { dl_id = ok.download_id; });
        CHECK(dl_id > 0u);

        ::storage_ui::Fetch_status_request fs;
        fs.cid = uploaded_cid;
        fs.download_id = dl_id;
        with_ok(engine.fetch_status(fs), [](const auto& ok) {
            CHECK(ok.blocks_done == 8u && ok.blocks_total == 10u && !ok.done);
        });

        ::storage_ui::Fetch_cancel_request fc;
        fc.cid = uploaded_cid;
        fc.download_id = dl_id;
        with_ok(engine.fetch_cancel(fc), [](const auto& ok) { CHECK(ok.cancelled); });
        CHECK(mock->fetch_cancelled);
    }

    // Storage Name Service (G480 / storage_module v3)
    {
        with_ok(engine.name_list(), [](const auto& ok) { CHECK(ok.names.empty()); });

        std::string nkey;
        ::storage_ui::Name_publish_request np;
        np.label = "my-site";
        np.cid = uploaded_cid;
        np.seqnum = 1u;
        with_ok(engine.name_publish(np), [&](const auto& ok) { nkey = ok.name_key; });
        CHECK(!nkey.empty());

        with_ok(engine.name_list(), [&](const auto& ok) {
            CHECK(ok.names.size() == 1u);
            CHECK(ok.names[0].label == "my-site");
            CHECK(ok.names[0].cid == uploaded_cid);
            CHECK(ok.names[0].name_key == nkey);
        });

        ::storage_ui::Name_is_key_request ik1;
        ik1.name_key = nkey;
        with_ok(engine.name_is_key(ik1), [](const auto& ok) { CHECK(ok.is_key); });
        ::storage_ui::Name_is_key_request ik2;
        ik2.name_key = "not-a-key";
        with_ok(engine.name_is_key(ik2), [](const auto& ok) { CHECK(!ok.is_key); });

        // v3 name_refresh requires both name_key and signed base64url record (1..4096 bytes)
        const std::size_t calls_before_bad = mock->name_refresh_calls;
        {
            ::storage_ui::Name_refresh_request bad_empty_rec;
            bad_empty_rec.name_key = nkey;
            bad_empty_rec.record = "";
            auto r = engine.name_refresh(bad_empty_rec);
            CHECK(!is_ok_resp(r));
            CHECK(get_failure(r).code == "invalid-argument");
            CHECK(mock->name_refresh_calls == calls_before_bad);
        }
        {
            ::storage_ui::Name_refresh_request bad_long_rec;
            bad_long_rec.name_key = nkey;
            bad_long_rec.record = std::string(4097u, 'A');
            auto r = engine.name_refresh(bad_long_rec);
            CHECK(!is_ok_resp(r));
            CHECK(get_failure(r).code == "invalid-argument");
            CHECK(mock->name_refresh_calls == calls_before_bad);
        }
        {
            ::storage_ui::Name_refresh_request bad_empty_key;
            bad_empty_key.name_key = "";
            bad_empty_key.record = "c2lnbmVkLXJlY29yZA";
            auto r = engine.name_refresh(bad_empty_key);
            CHECK(!is_ok_resp(r));
            CHECK(get_failure(r).code == "invalid-argument");
            CHECK(mock->name_refresh_calls == calls_before_bad);
        }

        const std::string signed_record = "eyJ2ZXJzaW9uIjoxLCJuYW1lIjoibXktc2l0ZSIsInNpZyI6Im1vY2sifQ";
        ::storage_ui::Name_refresh_request nrf;
        nrf.name_key = nkey;
        nrf.record = signed_record;
        with_ok(engine.name_refresh(nrf), [](const auto& ok) { CHECK(ok.refreshed); });
        CHECK(mock->name_refresh_calls == calls_before_bad + 1u);
        CHECK(mock->last_refreshed_key == nkey);
        CHECK(mock->last_refreshed_record == signed_record);

        ::storage_ui::Name_resolve_request nres;
        nres.name_key = nkey;
        with_ok(engine.name_resolve(nres), [&](const auto& ok) {
            CHECK(ok.found && ok.cid.has_value() && *ok.cid == uploaded_cid);
        });

        ::storage_ui::Name_resolve_key_request nrk;
        nrk.peer_id = "16Uiu2HAmMockPeerId";
        nrk.label = "my-site";
        with_ok(engine.name_resolve_key(nrk), [&](const auto& ok) {
            CHECK(ok.found && ok.cid.has_value() && *ok.cid == uploaded_cid);
        });

        ::storage_ui::Name_stop_publishing_request nsp;
        nsp.label = "my-site";
        with_ok(engine.name_stop_publishing(nsp), [](const auto& ok) { CHECK(ok.stopped); });
        with_ok(engine.name_resolve(nres), [](const auto& ok) { CHECK(!ok.found && !ok.cid.has_value()); });
        with_ok(engine.name_list(), [](const auto& ok) { CHECK(ok.names.empty()); });
    }

    // Remove & stop_node (W3-S drain)
    {
        ::storage_ui::Remove_request rm;
        rm.cid = uploaded_cid;
        with_ok(engine.remove(rm), [](const auto& ok) { (void)ok; });
        ::storage_ui::Exists_request ex;
        ex.cid = uploaded_cid;
        with_ok(engine.exists(ex), [](const auto& ok) { CHECK(!ok.exists); });

        ::storage_ui::Stop_node_request sn;
        sn.drain_ms = 15000u;
        with_ok(engine.stop_node(sn), [](const auto& ok) {
            CHECK(ok.drained == 2u && ok.cancelled == 0u && ok.discovery_stopped);
        });
        CHECK(mock->last_drain_ms.has_value() && *mock->last_drain_ms == 15000u);
        CHECK(engine.get_view_state().node_status == ::storage_ui::Node_status::Stopped);
    }
}

void test_route_request_is_generated() {
    std::cout << "[2/3] The storage_module route request comes from the generated client...\n";
    using ::logos::client::StorageModuleClient;
    const ::logos::sdk::RouteRequest req = StorageModuleClient::route_request();
    // The root is the described document's, never one typed here.
    CHECK(req.contract_root == ::logos::sdk::gen::doc_storage::document.root);
    CHECK(req.contract_root == StorageModuleClient::contract_root);
    CHECK(req.schema_cbor.size() == StorageModuleClient::schema_response.size());
    CHECK(std::equal(req.schema_cbor.begin(), req.schema_cbor.end(), StorageModuleClient::schema_response.begin()));
    CHECK(req.cardinality == ::logos::sdk::RouteCardinality::Single);
    CHECK(req.request_key.empty());  // `open_route` makes a fresh one (G339)

    char hex[65];
    static constexpr char kHex[] = "0123456789abcdef";
    for (std::size_t i = 0; i < 32u; ++i) {
        hex[i * 2] = kHex[(req.contract_root[i] >> 4) & 0xFu];
        hex[i * 2 + 1] = kHex[req.contract_root[i] & 0xFu];
    }
    hex[64] = '\0';
    std::cout << "  storage_module route_request root: " << hex << "\n";
}

struct CabiHarness {
    static inline std::vector<std::pair<std::string, std::vector<std::uint8_t>>> published_events;

    static logos_result_t stub_call(const logos_runtime_control_binding_t*, const char*,
                                    const std::uint8_t*, std::size_t, std::uint8_t**, std::size_t*) {
        return logos_result_t{LOGOS_ERR_NOT_READY, nullptr, nullptr, 0};
    }
    static void stub_release_resp(const logos_runtime_control_binding_t*, std::uint8_t*, std::size_t) {}
    static logos_result_t stub_sub(const logos_runtime_control_binding_t*, const char*,
                                   logos_event_handler_t, void*, logos_subscription_id_t*) {
        return logos_result_t{LOGOS_ERR_NOT_READY, nullptr, nullptr, 0};
    }
    static logos_result_t stub_unsub(const logos_runtime_control_binding_t*, logos_subscription_id_t) {
        return logos_result_t{LOGOS_OK, nullptr, nullptr, 0};
    }
    static logos_result_t stub_mat(const logos_runtime_control_binding_t*, const char*,
                                   const std::uint8_t[32], const std::uint8_t*, std::size_t,
                                   logos_route_handle_t*) {
        return logos_result_t{LOGOS_ERR_NOT_READY, nullptr, nullptr, 0};
    }
    static logos_result_t stub_conn(const logos_runtime_control_binding_t*, const std::uint8_t*, std::size_t,
                                    const std::uint8_t[32], logos_runtime_control_binding_t*, std::uint64_t*) {
        return logos_result_t{LOGOS_ERR_NOT_READY, nullptr, nullptr, 0};
    }
    static void stub_rel(logos_runtime_control_binding_t*) {}
    static logos_result_t stub_prep(const logos_runtime_control_binding_t*, const char*,
                                    const std::uint8_t*, std::size_t,
                                    const logos_async_options_t*, const logos_async_callbacks_t*,
                                    logos_async_call_t*) {
        return logos_result_t{LOGOS_ERR_NOT_READY, nullptr, nullptr, 0};
    }
    static logos_result_t stub_obs(const logos_runtime_control_binding_t*,
                                   logos_subscription_end_handler_t, void*) {
        return logos_result_t{LOGOS_OK, nullptr, nullptr, 0};
    }
    static logos_result_t stub_caller(const logos_invocation_context_t*, logos_caller_view_t* out) {
        static const char kRt[] = "test-rt";
        static const char kMod[] = "basecamp_bridge";
        out->kind = LOGOS_CALLER_MODULE;
        out->value.module.runtime_instance_id = logos_utf8_view_t{reinterpret_cast<const std::uint8_t*>(kRt), sizeof(kRt) - 1u};
        out->value.module.module_instance_id = logos_utf8_view_t{reinterpret_cast<const std::uint8_t*>(kMod), sizeof(kMod) - 1u};
        return logos_result_t{LOGOS_OK, nullptr, nullptr, 0};
    }
    static bool stub_is_cancelled(const logos_invocation_context_t*) { return false; }
    static logos_result_t stub_inv_pub(const logos_invocation_context_t*, const char*,
                                       const std::uint8_t*, std::size_t) {
        return logos_result_t{LOGOS_OK, nullptr, nullptr, 0};
    }
    static const logos_invocation_context_t* stub_current(void* state) {
        return static_cast<const logos_invocation_context_t*>(state);
    }
    static logos_error_code_t stub_publish(void*, const char* ev_id,
                                           const std::uint8_t* data, std::size_t len) {
        published_events.emplace_back(std::string(ev_id), std::vector<std::uint8_t>(data, data + len));
        return LOGOS_OK;
    }
};

void test_c_abi_dlopen_contract(const char* lib_path) {
    std::cout << "[3/3] Testing C ABI dlopen lifecycle & CBOR dispatch on " << lib_path << "...\n";
    CabiHarness::published_events.clear();
    void* handle = dlopen(lib_path, RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        std::cerr << "dlopen failed: " << dlerror() << "\n";
        std::abort();
    }

    using InitFn = logos_result_t (*)(const logos_module_init_input_t*, void**);
    using DispatchFn = logos_result_t (*)(void*, const char*, const std::uint8_t*, std::size_t,
                                          std::uint8_t**, std::size_t*);
    using FreeFn = void (*)(void*, std::uint8_t*);
    using DestroyFn = void (*)(void*);

    auto fn_init = reinterpret_cast<InitFn>(dlsym(handle, "logos_storage_ui_backend_MODULE_init"));
    auto fn_dispatch = reinterpret_cast<DispatchFn>(dlsym(handle, "logos_storage_ui_backend_MODULE_dispatch"));
    auto fn_free = reinterpret_cast<FreeFn>(dlsym(handle, "logos_storage_ui_backend_MODULE_free"));
    auto fn_destroy = reinterpret_cast<DestroyFn>(dlsym(handle, "logos_storage_ui_backend_MODULE_destroy"));
    CHECK(fn_init && fn_dispatch && fn_free && fn_destroy);

    logos_runtime_control_vtable_t rc_vt{};
    rc_vt.abi_version = ::logos::sdk::kRuntimeControlVtableAbiVersion;
    rc_vt.struct_size = sizeof(rc_vt);
    std::memcpy(rc_vt.schema_root, ::logos::sdk::gen::desc_storage_ui_backend::expected_rc_schema_root.data(),
                sizeof(rc_vt.schema_root));
    rc_vt.call = &CabiHarness::stub_call;
    rc_vt.release_response = &CabiHarness::stub_release_resp;
    rc_vt.subscribe = &CabiHarness::stub_sub;
    rc_vt.unsubscribe = &CabiHarness::stub_unsub;
    rc_vt.materialize_route = &CabiHarness::stub_mat;
    rc_vt.connect_remote = &CabiHarness::stub_conn;
    rc_vt.release = &CabiHarness::stub_rel;
    rc_vt.prepare_call = &CabiHarness::stub_prep;
    rc_vt.observe_subscription_end = &CabiHarness::stub_obs;
    logos_runtime_control_binding_t rc_binding{&rc_vt, &rc_vt};

    logos_invocation_context_vtable_t inv_vt{};
    inv_vt.abi_version = ::logos::sdk::kInvocationContextAbiVersion;
    inv_vt.struct_size = sizeof(inv_vt);
    inv_vt.caller = &CabiHarness::stub_caller;
    inv_vt.is_cancelled = &CabiHarness::stub_is_cancelled;
    inv_vt.publish = &CabiHarness::stub_inv_pub;
    logos_invocation_context_t inv_ctx{&inv_vt, &inv_vt};

    logos_module_init_input_t init_in{};
    init_in.abi_version = ::logos::sdk::kModuleInitAbiVersion;
    init_in.struct_size = sizeof(init_in);
    init_in.runtime_control = &rc_binding;
    init_in.publish = &CabiHarness::stub_publish;
    init_in.publish_user_data = nullptr;
    init_in.state_dir = nullptr;
    init_in.invocation_access = logos_invocation_access_t{&inv_ctx, &CabiHarness::stub_current};

    void* inst = nullptr;
    logos_result_t ir = fn_init(&init_in, &inst);
    CHECK(ir.code == LOGOS_OK && inst != nullptr);

    const std::uint8_t empty_map[] = {0xa0};

    // 1. Call `get_view_state`
    {
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "get_view_state", empty_map, sizeof(empty_map), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_OK && out_ptr != nullptr && out_len > 0);
        auto dec = ::logos::sdk::decode<::storage_ui::Get_view_state_response>(std::span(out_ptr, out_len));
        CHECK(dec.has_value());
        CHECK(dec->node_status == ::storage_ui::Node_status::Stopped);
        fn_free(inst, out_ptr);
    }

    // 2. Call `manifests_snapshot` & `transfers_snapshot`
    {
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "manifests_snapshot", empty_map, sizeof(empty_map), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_OK);
        auto dec = ::logos::sdk::decode<::storage_ui::Manifests_snapshot_response>(std::span(out_ptr, out_len));
        CHECK(dec.has_value() && dec->total == 0u);
        fn_free(inst, out_ptr);
    }
    {
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "transfers_snapshot", empty_map, sizeof(empty_map), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_OK);
        auto dec = ::logos::sdk::decode<::storage_ui::Transfers_snapshot_response>(std::span(out_ptr, out_len));
        CHECK(dec.has_value() && dec->total == 0u);
        fn_free(inst, out_ptr);
    }

    // 3. Verify v3 SNS CBOR contract validation on C ABI dispatch (`name_refresh` requires `record`, `name_list` registered)
    {
        // v2-shaped `name_refresh` missing required `record` must be rejected by CBOR codec
        std::vector<std::uint8_t> v2_payload;
        ::logos::sdk::cbor::Writer w(v2_payload);
        w.map(1);
        w.text("name_key");
        w.text("k51qzi5uqu5mock");
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "name_refresh", v2_payload.data(), v2_payload.size(), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_ERR_INVALID_PARAMS);
        if (out_ptr) fn_free(inst, out_ptr);
    }
    {
        // `name_refresh` with empty `record` violates `tstr .size (1..4096)`
        std::vector<std::uint8_t> empty_rec_payload;
        ::logos::sdk::cbor::Writer w(empty_rec_payload);
        w.map(2);
        w.text("record");
        w.text("");
        w.text("name_key");
        w.text("k51qzi5uqu5mock");
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "name_refresh", empty_rec_payload.data(), empty_rec_payload.size(),
                                        &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_ERR_INVALID_PARAMS);
        if (out_ptr) fn_free(inst, out_ptr);
    }
    {
        // `name_list` is dispatched and decodes cleanly (returns failure arm without active storage_module route)
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "name_list", empty_map, sizeof(empty_map), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_OK && out_ptr != nullptr && out_len > 0);
        auto dec = ::logos::sdk::decode<::storage_ui::Name_list_response>(std::span(out_ptr, out_len));
        CHECK(dec.has_value() && !is_ok_resp(*dec));
        fn_free(inst, out_ptr);
    }

    // 4. Verify legacy `init` and `destroy` methods do NOT exist (Owner Row 63 / D6)
    {
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "init", empty_map, sizeof(empty_map), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_ERR_METHOD_NOT_FOUND);
        if (out_ptr) fn_free(inst, out_ptr);
    }
    {
        std::uint8_t* out_ptr = nullptr;
        std::size_t out_len = 0;
        logos_result_t cr = fn_dispatch(inst, "destroy", empty_map, sizeof(empty_map), &out_ptr, &out_len);
        CHECK(cr.code == LOGOS_ERR_METHOD_NOT_FOUND);
        if (out_ptr) fn_free(inst, out_ptr);
    }

    fn_destroy(inst);
    dlclose(handle);
}

}  // namespace

int main(int argc, char** argv) {
    test_engine_full_surface();
    test_route_request_is_generated();
    if (argc >= 2) {
        test_c_abi_dlopen_contract(argv[1]);
    }
    std::cout << "STORAGE_UI_BACKEND_TESTS_OK (" << g_checks << " checks passed)\n";
    return 0;
}
