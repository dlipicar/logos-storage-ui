#ifndef LOGOS_STORAGE_UI_CLIENT_IFACE_HPP
#define LOGOS_STORAGE_UI_CLIENT_IFACE_HPP

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace storage_ui_backend {

struct ClientError {
    std::string code;
    std::string detail;
};

template <class T>
struct ClientResult {
    bool ok = false;
    T value{};
    ClientError error{};

    static ClientResult success(T v) {
        ClientResult r;
        r.ok = true;
        r.value = std::move(v);
        return r;
    }

    static ClientResult failure(std::string code, std::string detail = {}) {
        ClientResult r;
        r.ok = false;
        r.error.code = std::move(code);
        r.error.detail = std::move(detail);
        return r;
    }
};

struct Unit {};

using ProgressFn = std::function<void(std::uint64_t bytes, std::optional<std::uint64_t> total)>;

struct StartResult {
    std::string readiness;  // "starting" | "ready" | "offline"
};

struct StopResult {
    std::uint32_t drained = 0;
    std::uint32_t cancelled = 0;
    bool discovery_stopped = true;
};

struct StatusResult {
    std::string node;       // "running" | "stopping" | "stopped"
    std::string readiness;  // "starting" | "ready" | "offline"
    std::uint32_t peers = 0;
};

struct LibraryVersionResult {
    std::string version;
    std::string revision;
};

struct SpaceResult {
    std::uint64_t total_blocks = 0;
    std::uint64_t quota_max_bytes = 0;
    std::uint64_t quota_used_bytes = 0;
    std::uint64_t quota_reserved_bytes = 0;
};

struct RoutingPeerInfo {
    std::string peer_id;
    std::vector<std::string> addrs;
    std::uint64_t last_seen_ms = 0;
};

struct DebugInfoResult {
    std::string peer_id;
    std::vector<std::string> addrs;
    std::string spr;
    std::vector<RoutingPeerInfo> routing_peers;
};

struct ManifestInfo {
    std::string cid;
    std::string tree_cid;
    std::uint64_t dataset_size = 0;
    std::uint32_t block_size = 0;
    std::optional<std::string> filename;
    std::optional<std::string> mimetype;
};

struct ManifestsPage {
    std::vector<ManifestInfo> manifests;
    std::optional<std::string> next;
};

struct LogTopicSpec {
    std::string topic;
    std::string level;
};

struct UploadCompleteResult {
    std::string cid;
    std::vector<std::uint8_t> locator;
};

struct DownloadInitResult {
    std::string session;
    std::uint64_t size = 0;
};

struct DownloadChunkResult {
    std::vector<std::uint8_t> data;
    bool eof = false;
};

struct FetchStatusResult {
    std::uint64_t blocks_done = 0;
    std::uint64_t blocks_total = 0;
    bool done = false;
};

struct PublishedNameInfo {
    std::string label;
    std::string cid;
    std::string name_key;
};

class IStorageClient {
public:
    virtual ~IStorageClient() = default;

    // Node lifecycle & diagnostics
    virtual ClientResult<StartResult> start() = 0;
    virtual ClientResult<StopResult> stop(std::optional<std::uint32_t> drain_ms) = 0;
    virtual ClientResult<StatusResult> status() = 0;
    virtual ClientResult<LibraryVersionResult> library_version() = 0;
    virtual ClientResult<std::string> module_version() = 0;
    virtual ClientResult<std::string> data_dir() = 0;
    virtual ClientResult<std::string> peer_id() = 0;
    virtual ClientResult<std::string> spr() = 0;
    virtual ClientResult<DebugInfoResult> debug() = 0;
    virtual ClientResult<Unit> set_log_level(const std::string& level,
                                             const std::vector<LogTopicSpec>& topics) = 0;
    virtual ClientResult<Unit> connect(const std::string& peer_id,
                                       const std::vector<std::string>& addrs) = 0;

    // Uploads
    virtual ClientResult<UploadCompleteResult> upload_file(const std::string& path,
                                                           std::optional<std::uint32_t> chunk_size,
                                                           std::optional<bool> advertise,
                                                           const ProgressFn& on_progress) = 0;
    virtual ClientResult<std::string> upload_init(const std::optional<std::string>& filename,
                                                  const std::optional<std::string>& mimetype,
                                                  std::optional<std::uint32_t> chunk_size,
                                                  std::optional<bool> advertise) = 0;
    virtual ClientResult<std::uint64_t> upload_chunk(const std::string& session,
                                                     const std::vector<std::uint8_t>& data) = 0;
    virtual ClientResult<UploadCompleteResult> upload_finalize(const std::string& session) = 0;
    virtual ClientResult<Unit> upload_cancel(const std::string& session) = 0;

    // Downloads
    virtual ClientResult<std::uint64_t> download_to_file(const std::string& cid,
                                                         const std::string& path,
                                                         std::optional<bool> local,
                                                         std::optional<bool> is_private,
                                                         std::optional<std::uint32_t> chunk_size,
                                                         const ProgressFn& on_progress) = 0;
    virtual ClientResult<DownloadInitResult> download_init(const std::string& cid,
                                                           std::optional<bool> local,
                                                           std::optional<bool> is_private) = 0;
    virtual ClientResult<DownloadChunkResult> download_chunk(const std::string& session,
                                                             std::optional<std::uint32_t> max_bytes) = 0;
    virtual ClientResult<Unit> download_cancel(const std::string& session) = 0;
    virtual ClientResult<ManifestInfo> download_manifest(const std::string& cid,
                                                         std::optional<bool> is_private) = 0;

    // Store & manifests
    virtual ClientResult<bool> exists(const std::string& cid) = 0;
    virtual ClientResult<std::string> remove(const std::string& cid) = 0;
    virtual ClientResult<std::uint64_t> fetch(const std::string& cid, std::optional<bool> is_private) = 0;
    virtual ClientResult<FetchStatusResult> fetch_status(const std::string& cid, std::uint64_t download_id) = 0;
    virtual ClientResult<Unit> fetch_cancel(const std::string& cid, std::uint64_t download_id) = 0;
    virtual ClientResult<SpaceResult> space() = 0;
    virtual ClientResult<ManifestsPage> manifests(const std::optional<std::string>& after,
                                                  std::optional<std::uint16_t> limit) = 0;
    virtual ClientResult<bool> get_advertise(const std::string& cid) = 0;
    virtual ClientResult<Unit> set_advertise(const std::string& cid, bool advertise) = 0;

    // Storage Name Service (SNS)
    virtual ClientResult<std::string> name_publish(const std::string& label,
                                                   const std::string& cid,
                                                   std::optional<std::uint64_t> seqnum) = 0;
    virtual ClientResult<Unit> name_stop_publishing(const std::string& label) = 0;
    virtual ClientResult<std::vector<PublishedNameInfo>> name_list() = 0;
    virtual ClientResult<Unit> name_refresh(const std::string& name_key,
                                            const std::string& record) = 0;
    virtual ClientResult<std::optional<std::string>> name_resolve(const std::string& name_key) = 0;
    virtual ClientResult<bool> name_is_key(const std::string& name_key) = 0;
    virtual ClientResult<std::optional<std::string>> name_resolve_key(const std::string& peer_id,
                                                                      const std::string& label) = 0;
};

}  // namespace storage_ui_backend

#endif  // LOGOS_STORAGE_UI_CLIENT_IFACE_HPP
