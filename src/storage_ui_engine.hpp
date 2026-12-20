#ifndef LOGOS_STORAGE_UI_ENGINE_HPP
#define LOGOS_STORAGE_UI_ENGINE_HPP

#include "storage_client_iface.hpp"
#include "storage_ui_backend.hpp"

#include <logos/view/cbor_list_source.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace storage_ui_backend {

struct EngineCallbacks {
    std::function<void(const ::storage_ui::View_state_changed_event&)> on_view_state_changed;
    std::function<void(const ::storage_ui::Error_event&)> on_error;
    logos::view::CborListSource<::storage_ui::Manifest_row>::RawPublishFn on_manifests_delta;
    logos::view::CborListSource<::storage_ui::Transfer_row>::RawPublishFn on_transfers_delta;
};

class StorageUiEngine {
public:
    StorageUiEngine(std::shared_ptr<IStorageClient> client,
                    EngineCallbacks callbacks = {},
                    std::string ui_version = "4.0.0");

    // View state & models
    ::storage_ui::Get_view_state_response get_view_state() const;
    ::storage_ui::Manifests_snapshot_response manifests_snapshot(
        const ::storage_ui::Manifests_snapshot_request& req) const;
    ::storage_ui::Transfers_snapshot_response transfers_snapshot(
        const ::storage_ui::Transfers_snapshot_request& req) const;

    // Node lifecycle & diagnostics
    ::storage_ui::Start_node_response start_node();
    ::storage_ui::Stop_node_response stop_node(const ::storage_ui::Stop_node_request& req);
    ::storage_ui::Refresh_status_response refresh_status();
    ::storage_ui::Get_debug_info_response get_debug_info();
    ::storage_ui::Set_log_level_response set_log_level(const ::storage_ui::Set_log_level_request& req);
    ::storage_ui::Connect_peer_response connect_peer(const ::storage_ui::Connect_peer_request& req);

    // Sandboxed chunked upload & download (Powerbox permissions: [])
    ::storage_ui::Upload_init_response upload_init(const ::storage_ui::Upload_init_request& req);
    ::storage_ui::Upload_chunk_response upload_chunk(const ::storage_ui::Upload_chunk_request& req);
    ::storage_ui::Upload_finalize_response upload_finalize(const ::storage_ui::Upload_finalize_request& req);
    ::storage_ui::Upload_cancel_response upload_cancel(const ::storage_ui::Upload_cancel_request& req);

    ::storage_ui::Download_init_response download_init(const ::storage_ui::Download_init_request& req);
    ::storage_ui::Download_chunk_response download_chunk(const ::storage_ui::Download_chunk_request& req);
    ::storage_ui::Download_finalize_response download_finalize(const ::storage_ui::Download_finalize_request& req);
    ::storage_ui::Download_cancel_response download_cancel(const ::storage_ui::Download_cancel_request& req);

    // Configured import_roots / export_roots file transfers (with scoped progress callback)
    ::storage_ui::Upload_file_response upload_file(const ::storage_ui::Upload_file_request& req,
                                                   const ProgressFn& on_scoped_progress);
    ::storage_ui::Download_to_file_response download_to_file(const ::storage_ui::Download_to_file_request& req,
                                                             const ProgressFn& on_scoped_progress);

    // Manifest & store operations
    ::storage_ui::Download_manifest_response download_manifest(const ::storage_ui::Download_manifest_request& req);
    ::storage_ui::Exists_response exists(const ::storage_ui::Exists_request& req);
    ::storage_ui::Remove_response remove(const ::storage_ui::Remove_request& req);
    ::storage_ui::Fetch_response fetch(const ::storage_ui::Fetch_request& req);
    ::storage_ui::Fetch_status_response fetch_status(const ::storage_ui::Fetch_status_request& req);
    ::storage_ui::Fetch_cancel_response fetch_cancel(const ::storage_ui::Fetch_cancel_request& req);
    ::storage_ui::Get_advertise_response get_advertise(const ::storage_ui::Get_advertise_request& req);
    ::storage_ui::Set_advertise_response set_advertise(const ::storage_ui::Set_advertise_request& req);

    // Storage Name Service (SNS)
    ::storage_ui::Name_publish_response name_publish(const ::storage_ui::Name_publish_request& req);
    ::storage_ui::Name_stop_publishing_response name_stop_publishing(
        const ::storage_ui::Name_stop_publishing_request& req);
    ::storage_ui::Name_list_response name_list();
    ::storage_ui::Name_refresh_response name_refresh(const ::storage_ui::Name_refresh_request& req);
    ::storage_ui::Name_resolve_response name_resolve(const ::storage_ui::Name_resolve_request& req);
    ::storage_ui::Name_is_key_response name_is_key(const ::storage_ui::Name_is_key_request& req);
    ::storage_ui::Name_resolve_key_response name_resolve_key(const ::storage_ui::Name_resolve_key_request& req);

private:
    struct DownloadSessionState {
        std::string cid;
        std::uint64_t total_bytes = 0;
        std::uint64_t received_bytes = 0;
        bool eof = false;
    };

    struct UploadSessionState {
        std::string filename;
        std::uint64_t sent_bytes = 0;
    };

    static ::storage_ui::Node_status parse_node_status(const std::string& s) noexcept;
    static ::storage_ui::Readiness parse_readiness(const std::string& s) noexcept;
    static std::string log_level_to_string(::storage_ui::Log_level lvl);
    static ::storage_ui::Failure make_failure(const ClientError& err);

    void record_error(const std::string& code, const std::string& detail);
    void emit_state_change(const ::storage_ui::View_state_changed_event& ev) const;
    void upsert_transfer(const ::storage_ui::Transfer_row& row);
    std::string next_transfer_id(const char* prefix);
    void refresh_manifests_and_space_best_effort();

    std::shared_ptr<IStorageClient> client_;
    EngineCallbacks callbacks_;

    mutable std::mutex mu_;
    ::storage_ui::Get_view_state_response state_;
    logos::view::CborListSource<::storage_ui::Manifest_row> manifests_;
    logos::view::CborListSource<::storage_ui::Transfer_row> transfers_;
    std::unordered_map<std::string, UploadSessionState> upload_sessions_;
    std::unordered_map<std::string, DownloadSessionState> download_sessions_;
    std::uint64_t transfer_seq_ = 0;
};

}  // namespace storage_ui_backend

#endif  // LOGOS_STORAGE_UI_ENGINE_HPP
