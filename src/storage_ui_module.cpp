// storage_ui_module.cpp — Qt-free C++20 Logos Core provider for `storage_ui_backend`.
//
// Runs inside `logos-module-host` under `placement: "sandbox"`, `permissions: []`.
// Exposes reactive view state, `CborListSource` manifests/transfers models, sandboxed
// chunked upload/download (`upload_init`/`upload_chunk`/`upload_finalize`,
// `download_init`/`download_chunk`/`download_finalize`), path-based file transfers with
// invocation-scoped progress (`publish_scoped`), store operations, and Storage Name
// Service (SNS) operations backed by `storage_module` v3.

#include "logos_storage_client.hpp"
#include "storage_ui_backend.hpp"
#include "storage_ui_engine.hpp"

#include <memory>
#include <span>
#include <string_view>

#ifndef STORAGE_UI_VERSION
#define STORAGE_UI_VERSION "4.0.0"
#endif

namespace {

using namespace ::logos::sdk;
using ::logos::module::StorageUiBackendBase;
using ::storage_ui_backend::EngineCallbacks;
using ::storage_ui_backend::LogosStorageClient;
using ::storage_ui_backend::StorageUiEngine;

class StorageUiBackendModule final : public StorageUiBackendBase {
public:
    explicit StorageUiBackendModule(const Services& svc)
        : client_(std::make_shared<LogosStorageClient>(svc)),
          engine_(client_, make_callbacks(svc), STORAGE_UI_VERSION) {}

    void destroy() noexcept override {
        if (client_) client_->close();
    }

    Result<::storage_ui::Get_view_state_response> get_view_state(
        Invocation&, const ::storage_ui::Get_view_state_request&) override {
        return engine_.get_view_state();
    }

    Result<::storage_ui::Manifests_snapshot_response> manifests_snapshot(
        Invocation&, const ::storage_ui::Manifests_snapshot_request& req) override {
        return engine_.manifests_snapshot(req);
    }

    Result<::storage_ui::Transfers_snapshot_response> transfers_snapshot(
        Invocation&, const ::storage_ui::Transfers_snapshot_request& req) override {
        return engine_.transfers_snapshot(req);
    }

    Result<::storage_ui::Start_node_response> start_node(
        Invocation&, const ::storage_ui::Start_node_request&) override {
        return engine_.start_node();
    }

    Result<::storage_ui::Stop_node_response> stop_node(
        Invocation&, const ::storage_ui::Stop_node_request& req) override {
        return engine_.stop_node(req);
    }

    Result<::storage_ui::Refresh_status_response> refresh_status(
        Invocation&, const ::storage_ui::Refresh_status_request&) override {
        return engine_.refresh_status();
    }

    Result<::storage_ui::Get_debug_info_response> get_debug_info(
        Invocation&, const ::storage_ui::Get_debug_info_request&) override {
        return engine_.get_debug_info();
    }

    Result<::storage_ui::Set_log_level_response> set_log_level(
        Invocation&, const ::storage_ui::Set_log_level_request& req) override {
        return engine_.set_log_level(req);
    }

    Result<::storage_ui::Connect_peer_response> connect_peer(
        Invocation&, const ::storage_ui::Connect_peer_request& req) override {
        return engine_.connect_peer(req);
    }

    Result<::storage_ui::Upload_init_response> upload_init(
        Invocation&, const ::storage_ui::Upload_init_request& req) override {
        return engine_.upload_init(req);
    }

    Result<::storage_ui::Upload_chunk_response> upload_chunk(
        Invocation&, const ::storage_ui::Upload_chunk_request& req) override {
        return engine_.upload_chunk(req);
    }

    Result<::storage_ui::Upload_finalize_response> upload_finalize(
        Invocation&, const ::storage_ui::Upload_finalize_request& req) override {
        return engine_.upload_finalize(req);
    }

    Result<::storage_ui::Upload_cancel_response> upload_cancel(
        Invocation&, const ::storage_ui::Upload_cancel_request& req) override {
        return engine_.upload_cancel(req);
    }

    Result<::storage_ui::Download_init_response> download_init(
        Invocation&, const ::storage_ui::Download_init_request& req) override {
        return engine_.download_init(req);
    }

    Result<::storage_ui::Download_chunk_response> download_chunk(
        Invocation&, const ::storage_ui::Download_chunk_request& req) override {
        return engine_.download_chunk(req);
    }

    Result<::storage_ui::Download_finalize_response> download_finalize(
        Invocation&, const ::storage_ui::Download_finalize_request& req) override {
        return engine_.download_finalize(req);
    }

    Result<::storage_ui::Download_cancel_response> download_cancel(
        Invocation&, const ::storage_ui::Download_cancel_request& req) override {
        return engine_.download_cancel(req);
    }

    Result<::storage_ui::Upload_file_response> upload_file(
        Invocation& inv, const ::storage_ui::Upload_file_request& req) override {
        return engine_.upload_file(req, [&inv](std::uint64_t bytes, std::optional<std::uint64_t> total) {
            ::storage_ui::Upload_progress_event ev;
            ev.bytes = bytes;
            ev.total = total;
            (void)inv.publish_scoped("storage_ui.upload_progress_event", ev);
        });
    }

    Result<::storage_ui::Download_to_file_response> download_to_file(
        Invocation& inv, const ::storage_ui::Download_to_file_request& req) override {
        return engine_.download_to_file(req, [&inv](std::uint64_t bytes, std::optional<std::uint64_t> total) {
            ::storage_ui::Download_progress_event ev;
            ev.bytes = bytes;
            ev.total = total;
            (void)inv.publish_scoped("storage_ui.download_progress_event", ev);
        });
    }

    Result<::storage_ui::Download_manifest_response> download_manifest(
        Invocation&, const ::storage_ui::Download_manifest_request& req) override {
        return engine_.download_manifest(req);
    }

    Result<::storage_ui::Exists_response> exists(
        Invocation&, const ::storage_ui::Exists_request& req) override {
        return engine_.exists(req);
    }

    Result<::storage_ui::Remove_response> remove(
        Invocation&, const ::storage_ui::Remove_request& req) override {
        return engine_.remove(req);
    }

    Result<::storage_ui::Fetch_response> fetch(
        Invocation&, const ::storage_ui::Fetch_request& req) override {
        return engine_.fetch(req);
    }

    Result<::storage_ui::Fetch_status_response> fetch_status(
        Invocation&, const ::storage_ui::Fetch_status_request& req) override {
        return engine_.fetch_status(req);
    }

    Result<::storage_ui::Fetch_cancel_response> fetch_cancel(
        Invocation&, const ::storage_ui::Fetch_cancel_request& req) override {
        return engine_.fetch_cancel(req);
    }

    Result<::storage_ui::Get_advertise_response> get_advertise(
        Invocation&, const ::storage_ui::Get_advertise_request& req) override {
        return engine_.get_advertise(req);
    }

    Result<::storage_ui::Set_advertise_response> set_advertise(
        Invocation&, const ::storage_ui::Set_advertise_request& req) override {
        return engine_.set_advertise(req);
    }

    Result<::storage_ui::Name_publish_response> name_publish(
        Invocation&, const ::storage_ui::Name_publish_request& req) override {
        return engine_.name_publish(req);
    }

    Result<::storage_ui::Name_stop_publishing_response> name_stop_publishing(
        Invocation&, const ::storage_ui::Name_stop_publishing_request& req) override {
        return engine_.name_stop_publishing(req);
    }

    Result<::storage_ui::Name_list_response> name_list(
        Invocation&, const ::storage_ui::Name_list_request&) override {
        return engine_.name_list();
    }

    Result<::storage_ui::Name_refresh_response> name_refresh(
        Invocation&, const ::storage_ui::Name_refresh_request& req) override {
        return engine_.name_refresh(req);
    }

    Result<::storage_ui::Name_resolve_response> name_resolve(
        Invocation&, const ::storage_ui::Name_resolve_request& req) override {
        return engine_.name_resolve(req);
    }

    Result<::storage_ui::Name_is_key_response> name_is_key(
        Invocation&, const ::storage_ui::Name_is_key_request& req) override {
        return engine_.name_is_key(req);
    }

    Result<::storage_ui::Name_resolve_key_response> name_resolve_key(
        Invocation&, const ::storage_ui::Name_resolve_key_request& req) override {
        return engine_.name_resolve_key(req);
    }

private:
    static EngineCallbacks make_callbacks(const Services& svc) {
        EngineCallbacks cb;
        cb.on_view_state_changed = [svc](const ::storage_ui::View_state_changed_event& ev) {
            (void)svc.publish("storage_ui.view_state_changed_event", ev);
        };
        cb.on_error = [svc](const ::storage_ui::Error_event& ev) {
            (void)svc.publish("storage_ui.error_event", ev);
        };
        cb.on_manifests_delta = [svc](std::string_view event_id, std::span<const std::uint8_t> bytes) {
            return svc.publish_encoded(event_id, bytes);
        };
        cb.on_transfers_delta = [svc](std::string_view event_id, std::span<const std::uint8_t> bytes) {
            return svc.publish_encoded(event_id, bytes);
        };
        return cb;
    }

    std::shared_ptr<LogosStorageClient> client_;
    StorageUiEngine engine_;
};

}  // namespace

namespace logos {
namespace module LOGOS_SDK_HIDDEN {

::logos::sdk::Result<std::unique_ptr<StorageUiBackendBase>> create_storage_ui_backend(
    const ::logos::sdk::ModuleInit& init) {
    return std::unique_ptr<StorageUiBackendBase>(std::make_unique<StorageUiBackendModule>(init.services));
}

}  // namespace module
}  // namespace logos
