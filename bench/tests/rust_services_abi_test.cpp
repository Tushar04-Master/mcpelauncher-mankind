// Verification for T3.3a (MAN Two): the Rust service layer's C ABI.
//
// The scaffold is only useful if the C++ side can actually call into the Rust
// static library through the cbindgen header, from the build directory CMake
// put it in.  This test drives the three functions the scaffold exports:
// the ABI version, the version string and the self check, and it checks that
// the header describes the functions the staticlib really implements.
//
// Build & run: bench/tests/run-rust-services-abi-test.sh

#include <mcpelauncher_services.h>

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
    printf("T3.3a Rust service layer C ABI tests\n");

    // --- the header describes a usable ABI ----------------------------------
    check(mcpelauncher_services::ABI_VERSION >= 1, "the header exposes an ABI version");

    // --- the self check ------------------------------------------------------
    // It is the function a test binary calls first: it exercises the crate, the
    // arithmetic it shares and the constant it hands back.
    auto status = mcpelauncher_services::mcpelauncher_services_self_check();
    check(status == mcpelauncher_services::ServiceStatus::Ok,
          "the self check reports Ok");

    // --- the ABI version matches the header ---------------------------------
    // A mismatch means the C++ side was compiled against a header that does not
    // describe the linked staticlib - exactly what the ABI version is for.
    std::uint32_t abi = mcpelauncher_services::mcpelauncher_services_abi_version();
    check(abi == mcpelauncher_services::ABI_VERSION,
          "the staticlib reports the ABI version of the header");

    // --- the version string -------------------------------------------------
    // Rust hands the version over as a `\0` terminated static string, so C can
    // log it without knowing its length.
    const char *version = mcpelauncher_services::mcpelauncher_services_version();
    check(version != nullptr && std::strlen(version) > 0, "the version string is not empty");
    check(std::strchr(version, '.') != nullptr, "the version string looks like a semver");
    printf("  (info) mcpelauncher-services %s, ABI %u\n", version ? version : "?",
           (unsigned) abi);

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}