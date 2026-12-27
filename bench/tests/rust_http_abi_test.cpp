// Verification for T3.3b (MAN One): the mcpelauncher-http Rust C ABI.
//
// The crate is only useful if the C++ side can call into the Rust static
// library through the cbindgen header. This test drives the exported ABI from
// C++ the same way the launcher will: the version / abi / self-check, the
// network-free MSA device-auth URL builder (alloc + free round trip), and the
// HTTP request entry point's argument validation and transport-failure path.
// The real HTTP request/response path is covered by the crate's own cargo
// tests against a local mock server; here we only prove the boundary works.
//
// Build & run: bench/tests/run-rust-http-abi-test.sh

#include <mcpelauncher_http.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace {

int g_failures = 0;

void check(bool condition, const char *what) {
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        g_failures++;
    }
}

}  // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T3.3b mcpelauncher-http C ABI tests\n");

    // --- the header describes a usable ABI ----------------------------------
    check(mcpelauncher_http::ABI_VERSION >= 1, "the header exposes an ABI version");

    std::uint32_t abi = mcpelauncher_http::mcpelauncher_http_abi_version();
    check(abi == mcpelauncher_http::ABI_VERSION,
          "the staticlib reports the ABI version of the header");

    const char *version = mcpelauncher_http::mcpelauncher_http_version();
    check(version != nullptr && std::strlen(version) > 0, "the version string is not empty");
    printf("  (info) mcpelauncher-http %s, ABI %u\n", version ? version : "?", (unsigned) abi);

    // --- the self check ------------------------------------------------------
    auto status = mcpelauncher_http::mcpelauncher_http_self_check();
    check(status == mcpelauncher_http::ServiceStatus::Ok, "the self check reports Ok");

    // --- MSA device-auth URL: network-free, alloc + free round trip ----------
    {
        char *url = nullptr;
        auto st = mcpelauncher_http::mcpelauncher_msa_build_device_auth_url(
            "test-client", "Xboxlive.signin Xboxlive.open", &url);
        check(st == mcpelauncher_http::ServiceStatus::Ok, "device-auth URL build reports Ok");
        check(url != nullptr, "device-auth URL is non-null");
        if (url != nullptr) {
            std::string s(url);
            check(s.find("login.microsoftonline.com") != std::string::npos,
                  "the URL points at the Microsoft identity platform");
            check(s.find("client_id=test-client") != std::string::npos,
                  "the URL carries the client_id");
            check(s.find("response_type=device_code") != std::string::npos,
                  "the URL requests a device code");
            mcpelauncher_http::mcpelauncher_http_free_string(url);
        }
    }

    // --- argument validation on the request entry point ----------------------
    {
        int out_status = -1;
        char *out_body = reinterpret_cast<char *>(0x1);  // non-null sentinel
        auto st = mcpelauncher_http::mcpelauncher_http_request(
            nullptr, "http://example.test/", nullptr, nullptr, 0, &out_status, &out_body);
        check(st == mcpelauncher_http::ServiceStatus::InvalidArgument,
              "a null method is rejected as InvalidArgument");
    }

    // --- transport-failure path (nothing listening, no external network) -----
    {
        int out_status = 12345;
        char *out_body = nullptr;
        auto method = "GET";
        auto url = "http://127.0.0.1:1/nothing-here";  // port 1, nothing listens
        auto st = mcpelauncher_http::mcpelauncher_http_request(
            method, url, nullptr, nullptr, 0, &out_status, &out_body);
        check(st == mcpelauncher_http::ServiceStatus::Failed,
              "an unreachable host maps to Failed");
        check(out_status == 0, "no HTTP status is reported when the transport failed");
        check(out_body == nullptr, "no body is allocated when the transport failed");
        if (out_body != nullptr)
            mcpelauncher_http::mcpelauncher_http_free_string(out_body);
    }

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}