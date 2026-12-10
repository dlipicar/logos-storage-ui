// tests/test_route_lease.cpp: `LogosStorageClient` on the SDK's lease (logos-sdk-cpp `RouteLease`; logos-sdk-common
// docs/ROUTE-LEASE.md), against a Runtime Control whose routes end (route_lease_mock.hpp). Proves:
// - R2, R4: a call ahead of the route's expiry renews first and runs on the new handle; after the route's end the
//   next call opens a new route. A call whose wait is longer than the handle has left renews first (R8).
// - R7: a call refused with NOT_AUTHORISED or NOT_READY runs once more on another handle; one answered
//   TRANSPORT_ERROR never does (an upload chunk is not sent twice).
// - A transfer's progress is heard on the handle the transfer runs on, also after a retry, and only while it runs.
// - A closed client closes its route and calls nothing.
#include "logos_storage_client.hpp"
#include "route_lease_mock.hpp"
#include "storage_module_client.hpp"

#include <atomic>
#include <iostream>
#include <thread>

namespace {

using namespace route_lease_mock;
using storage_ui_backend::LeaseSetup;
using storage_ui_backend::LogosStorageClient;

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        ++g_checks;                                                                      \
        if (!(cond)) {                                                                   \
            std::cerr << "FAIL [" << __FILE__ << ":" << __LINE__ << "]: " #cond << "\n"; \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)

constexpr std::string_view kVersion = "module_version";
constexpr std::string_view kChunk = "upload_chunk";
constexpr std::string_view kUpload = "upload_file";

LeaseSetup setupOn(Stage& st) { return LeaseSetup{[&st] { return st.route_set(); }, st.clock()}; }

Answer version() {
    ::storage::Module_version_response r;
    ::storage::Module_version_response_AR_Map_version v;
    v.version = "2.0.0";
    r.arm = v;
    return ok(r);
}

std::vector<std::size_t> ranOn(Stage& st, std::string_view method) { return st.rc.handles_with(method); }

void test_calls_follow_the_lease() {
    std::cout << "[lease] Calls renew ahead of the expiry, and open a new route after its end (R2, R4, R8)...\n";
    {
        Stage st(60'000);
        st.rc.set_respond([](std::string_view m, std::size_t) { return m == kVersion ? version() : fail(LOGOS_ERR_MODULE); });
        LogosStorageClient client(::logos::sdk::Services{}, 1000u, setupOn(st));
        CHECK(client.module_version().ok);
        CHECK(st.rc.establishes.load() == 1);
        st.rc.advance(56'000);  // 4 s left: due
        CHECK(client.module_version().ok);
        CHECK(st.rc.renews.load() == 1);
        CHECK(ranOn(st, kVersion) == (std::vector<std::size_t>{0, 1}));
        st.rc.advance(120'000);  // past the end, unused: a new route
        CHECK(client.module_version().ok);
        CHECK(st.rc.establishes.load() == 2);
        CHECK(ranOn(st, kVersion) == (std::vector<std::size_t>{0, 1, 2}));
    }
    {
        Stage st(600'000);  // due at 60 s left
        st.rc.set_respond([](std::string_view m, std::size_t) { return m == kVersion ? version() : fail(LOGOS_ERR_MODULE); });
        LogosStorageClient client(::logos::sdk::Services{}, 100'000u, setupOn(st));
        CHECK(client.module_version().ok);
        st.rc.advance(500'000);  // 100 s left: less than the call's 100 s and the wait's 2 s more
        CHECK(client.module_version().ok);
        CHECK(st.rc.renews.load() == 1);
        CHECK(ranOn(st, kVersion) == (std::vector<std::size_t>{0, 1}));
    }
}

void test_retry_only_what_never_ran() {
    std::cout << "[lease] Once more on another handle only when the call never reached the provider (R7)...\n";
    {
        Stage st(60'000);
        st.rc.set_respond([](std::string_view m, std::size_t h) {
            if (m != kVersion) return fail(LOGOS_ERR_MODULE);
            return h == 2 ? fail(LOGOS_ERR_NOT_READY) : version();
        });
        LogosStorageClient client(::logos::sdk::Services{}, 1000u, setupOn(st));
        CHECK(client.module_version().ok);
        st.rc.handle(0).code.store(LOGOS_ERR_NOT_AUTHORISED);  // refused at its preparation: once more, on 1
        CHECK(client.module_version().ok);
        st.rc.advance(56'000);  // renewed: 2 answers NOT_READY, then 3
        CHECK(client.module_version().ok);
        CHECK(ranOn(st, kVersion) == (std::vector<std::size_t>{0, 1, 2, 3}));
    }
    {
        Stage st(60'000);
        st.rc.set_respond([](std::string_view, std::size_t) { return fail(LOGOS_ERR_TRANSPORT); });
        LogosStorageClient client(::logos::sdk::Services{}, 1000u, setupOn(st));
        auto r = client.upload_chunk(std::string(32, 'a'), {1, 2, 3});
        CHECK(!r.ok);
        CHECK(st.rc.handle(0).count(kChunk) == 1);
        CHECK(ranOn(st, kChunk) == std::vector<std::size_t>{0});
    }
}

void test_progress_on_the_transfer_handle() {
    std::cout << "[lease] A transfer's progress is heard on the handle it runs on, while it runs...\n";
    Stage st(60'000);
    st.rc.set_respond([](std::string_view m, std::size_t h) {
        if (m == kVersion) return version();
        if (m == kUpload) return h == 1 ? fail(LOGOS_ERR_NOT_READY) : held();
        return fail(LOGOS_ERR_MODULE);
    });
    LogosStorageClient client(::logos::sdk::Services{}, 1000u, setupOn(st));
    CHECK(client.module_version().ok);  // handle 0
    st.rc.advance(56'000);              // the upload renews first: 1 refuses, the retry runs on 2

    std::atomic<int> heard{0};
    std::atomic<std::uint64_t> bytes{0};
    std::optional<storage_ui_backend::ClientResult<storage_ui_backend::UploadCompleteResult>> result;
    std::thread uploader([&] {
        result = client.upload_file("/data/a.bin", std::nullopt, std::nullopt,
                                    [&](std::uint64_t b, std::optional<std::uint64_t>) {
                                        bytes.store(b);
                                        heard.fetch_add(1);
                                    });
    });
    CHECK(eventually([&] { return st.rc.handle(2).holds(kUpload); }));
    CHECK(st.rc.handle(2).subscriptions() == 1);
    CHECK(st.rc.handle(1).subscriptions() == 0);  // the refused try's subscription went with it
    CHECK(st.rc.handle(0).subscriptions() == 0);
    ::storage::Upload_progress_event ev;
    ev.bytes = 5;
    ev.total = 10;
    st.rc.handle(2).deliver({}, ok(ev).bytes);
    CHECK(eventually([&] { return heard.load() == 1 && bytes.load() == 5; }));

    ::storage::Upload_file_response done;
    ::storage::Upload_file_response_AR_Map_cid_locator arm;
    arm.cid = "zb2rhexample";
    arm.locator = {1, 2, 3};
    done.arm = arm;
    CHECK(st.rc.handle(2).answer_held(kUpload, ok(done)));
    uploader.join();
    CHECK(result.has_value() && result->ok && result->value.cid == "zb2rhexample");
    CHECK(st.rc.handle(2).subscriptions() == 0);  // only while it runs
    CHECK(ranOn(st, kUpload) == (std::vector<std::size_t>{1, 2}));
}

void test_closed() {
    std::cout << "[lease] A closed client closes its route and calls nothing...\n";
    Stage st(60'000);
    st.rc.set_respond([](std::string_view m, std::size_t) { return m == kVersion ? version() : fail(LOGOS_ERR_MODULE); });
    LogosStorageClient client(::logos::sdk::Services{}, 1000u, setupOn(st));
    CHECK(client.module_version().ok);
    client.close();
    CHECK(st.rc.closes.load() == 1);
    CHECK(!client.module_version().ok);
    CHECK(st.rc.handle(0).count(kVersion) == 1);
    CHECK(st.rc.establishes.load() == 1);
}

}  // namespace

int main() {
    test_calls_follow_the_lease();
    test_retry_only_what_never_ran();
    test_progress_on_the_transfer_handle();
    test_closed();
    if (g_failures != 0) {
        std::cerr << "STORAGE_ROUTE_LEASE_TESTS_FAILED: " << g_failures << " of " << g_checks << " checks\n";
        return 1;
    }
    std::cout << "STORAGE_ROUTE_LEASE_TESTS_OK (" << g_checks << " checks passed)\n";
    return 0;
}
