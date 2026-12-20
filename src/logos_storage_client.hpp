#ifndef LOGOS_STORAGE_UI_LOGOS_STORAGE_CLIENT_HPP
#define LOGOS_STORAGE_UI_LOGOS_STORAGE_CLIENT_HPP

#include "storage_client_iface.hpp"

#include <logos/sdk/consumer.hpp>
#include <logos/sdk/provider.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace storage_ui_backend {

// For tests: the route set the lease is made on, and the lease's wall clock (ROUTE-LEASE R3). Unset: the
// instance's Runtime Control (`RouteSet::create`) and the system clock.
struct LeaseSetup {
    std::function<::logos::sdk::RouteSet()> route_set;
    ::logos::sdk::WallClock clock;
};

// Concrete `IStorageClient` talking to `storage_module` v3 (frozen root
// `f85e1f98f120b5220a227c1fe1b80fb6e97474d6342b77a9acca689ce175a506`) over
// a Logos Core Runtime route held by the SDK's lease (`RouteLease`, logos-sdk-common docs/ROUTE-LEASE.md,
// + generated `StorageModuleClient`).
class LogosStorageClient final : public IStorageClient {
public:
    explicit LogosStorageClient(const ::logos::sdk::Services& services,
                                std::uint64_t call_timeout_ms = 30000u,
                                LeaseSetup setup = {});
    ~LogosStorageClient() override;

    void close() noexcept;

    ClientResult<StartResult> start() override;
    ClientResult<StopResult> stop(std::optional<std::uint32_t> drain_ms) override;
    ClientResult<StatusResult> status() override;
    ClientResult<LibraryVersionResult> library_version() override;
    ClientResult<std::string> module_version() override;
    ClientResult<std::string> data_dir() override;
    ClientResult<std::string> peer_id() override;
    ClientResult<std::string> spr() override;
    ClientResult<DebugInfoResult> debug() override;
    ClientResult<Unit> set_log_level(const std::string& level,
                                     const std::vector<LogTopicSpec>& topics) override;
    ClientResult<Unit> connect(const std::string& peer_id,
                               const std::vector<std::string>& addrs) override;

    ClientResult<UploadCompleteResult> upload_file(const std::string& path,
                                                   std::optional<std::uint32_t> chunk_size,
                                                   std::optional<bool> advertise,
                                                   const ProgressFn& on_progress) override;
    ClientResult<std::string> upload_init(const std::optional<std::string>& filename,
                                          const std::optional<std::string>& mimetype,
                                          std::optional<std::uint32_t> chunk_size,
                                          std::optional<bool> advertise) override;
    ClientResult<std::uint64_t> upload_chunk(const std::string& session,
                                             const std::vector<std::uint8_t>& data) override;
    ClientResult<UploadCompleteResult> upload_finalize(const std::string& session) override;
    ClientResult<Unit> upload_cancel(const std::string& session) override;

    ClientResult<std::uint64_t> download_to_file(const std::string& cid,
                                                 const std::string& path,
                                                 std::optional<bool> local,
                                                 std::optional<bool> is_private,
                                                 std::optional<std::uint32_t> chunk_size,
                                                 const ProgressFn& on_progress) override;
    ClientResult<DownloadInitResult> download_init(const std::string& cid,
                                                   std::optional<bool> local,
                                                   std::optional<bool> is_private) override;
    ClientResult<DownloadChunkResult> download_chunk(const std::string& session,
                                                     std::optional<std::uint32_t> max_bytes) override;
    ClientResult<Unit> download_cancel(const std::string& session) override;
    ClientResult<ManifestInfo> download_manifest(const std::string& cid,
                                                 std::optional<bool> is_private) override;

    ClientResult<bool> exists(const std::string& cid) override;
    ClientResult<std::string> remove(const std::string& cid) override;
    ClientResult<std::uint64_t> fetch(const std::string& cid, std::optional<bool> is_private) override;
    ClientResult<FetchStatusResult> fetch_status(const std::string& cid, std::uint64_t download_id) override;
    ClientResult<Unit> fetch_cancel(const std::string& cid, std::uint64_t download_id) override;
    ClientResult<SpaceResult> space() override;
    ClientResult<ManifestsPage> manifests(const std::optional<std::string>& after,
                                          std::optional<std::uint16_t> limit) override;
    ClientResult<bool> get_advertise(const std::string& cid) override;
    ClientResult<Unit> set_advertise(const std::string& cid, bool advertise) override;

    ClientResult<std::string> name_publish(const std::string& label,
                                           const std::string& cid,
                                           std::optional<std::uint64_t> seqnum) override;
    ClientResult<Unit> name_stop_publishing(const std::string& label) override;
    ClientResult<std::vector<PublishedNameInfo>> name_list() override;
    ClientResult<Unit> name_refresh(const std::string& name_key,
                                    const std::string& record) override;
    ClientResult<std::optional<std::string>> name_resolve(const std::string& name_key) override;
    ClientResult<bool> name_is_key(const std::string& name_key) override;
    ClientResult<std::optional<std::string>> name_resolve_key(const std::string& peer_id,
                                                              const std::string& label) override;

private:
    // A subscription made on the handle a call runs on, for as long as it runs (a transfer's progress).
    using Listen = std::function<std::optional<::logos::sdk::Subscription>(const ::logos::sdk::Route&)>;

    template <class CoreResp, class PrepareFn>
    ::logos::sdk::Result<CoreResp> invoke_route(PrepareFn&& prepare_fn, std::uint64_t timeout_ms,
                                                const Listen& listen = {});

    ::logos::sdk::RouteSet route_set_;
    ::logos::sdk::RouteLease lease_;  // empty when the route set is (no Runtime Control)
    std::uint64_t timeout_ms_ = 30000u;
    std::atomic<bool> closed_{false};
};

}  // namespace storage_ui_backend

#endif  // LOGOS_STORAGE_UI_LOGOS_STORAGE_CLIENT_HPP
