#ifndef LOGOS_STORAGE_UI_LOGOS_STORAGE_CLIENT_HPP
#define LOGOS_STORAGE_UI_LOGOS_STORAGE_CLIENT_HPP

#include "storage_client_iface.hpp"

#include <logos/sdk/consumer.hpp>
#include <logos/sdk/provider.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace storage_ui_backend {

// Concrete `IStorageClient` talking to `storage_module` v2 (frozen root
// `21c2461c37aef74bf882f13d77254f328275215a3225323b5b2953b415f5cf28`) over
// Logos Core Runtime routes (`RouteSet` + generated `StorageModuleClient`).
class LogosStorageClient final : public IStorageClient {
public:
    explicit LogosStorageClient(const ::logos::sdk::Services& services,
                                std::uint64_t call_timeout_ms = 30000u);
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
    ClientResult<Unit> name_refresh(const std::string& name_key) override;
    ClientResult<std::optional<std::string>> name_resolve(const std::string& name_key) override;
    ClientResult<bool> name_is_key(const std::string& name_key) override;
    ClientResult<std::optional<std::string>> name_resolve_key(const std::string& peer_id,
                                                              const std::string& label) override;

private:
    ::logos::sdk::Result<::logos::sdk::Route> ensure_route(bool* was_cached = nullptr);
    void invalidate_route(std::uint64_t route_id) noexcept;

    template <class CoreResp, class PrepareFn>
    ::logos::sdk::Result<CoreResp> invoke_route(PrepareFn&& prepare_fn, std::uint64_t timeout_ms);

    ::logos::sdk::RouteSet route_set_;
    std::vector<std::uint8_t> schema_cbor_;
    std::uint64_t timeout_ms_ = 30000u;
    std::atomic<bool> closed_{false};

    mutable std::mutex route_open_mu_;
    mutable std::mutex route_mu_;
    std::optional<::logos::sdk::Route> route_;
    std::shared_ptr<std::atomic<bool>> route_alive_;
};

}  // namespace storage_ui_backend

#endif  // LOGOS_STORAGE_UI_LOGOS_STORAGE_CLIENT_HPP
