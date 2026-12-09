// Verification for T1.3a (libc-shim: zero-allocation path rewriting).
//
// The shim used to build a std::string for every path that went through the
// filesystem shims, even when no rewrite rule matched at all.  The rewrite
// now only allocates when a rule actually rewrites the path.
//
// The test
//   * checks that the rewriting itself did not change (prefix rules, the
//     relative path rule, the "already rewritten" guard, null/empty paths),
//   * checks that the fast path does not allocate at all, using a global
//     operator new counter,
//   * checks the whole path through the shim's symbol table (the "access"
//     symbol), which is the way the game resolves it.
//
// Build & run: bench/tests/run-iorewrite-test.sh

#include <libc_shim.h>

// The rewrite helper itself, it is a header only helper of the shim.  It is
// included by its path, adding the shim's src directory to the include path
// would shadow the C library's <errno.h> with the shim's own errno.h.
#include "../../libc-shim/src/iorewrite.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>

#include <unistd.h>

// ---------------------------------------------------------------------------
// Allocation counter
// ---------------------------------------------------------------------------

namespace {
std::atomic<long> g_allocations{0};
std::atomic<bool> g_counting{false};
} // namespace

void *operator new(size_t size) {
    if (g_counting.load(std::memory_order_relaxed))
        g_allocations.fetch_add(1, std::memory_order_relaxed);
    void *ptr = std::malloc(size ? size : 1);
    if (!ptr)
        throw std::bad_alloc();
    return ptr;
}

void *operator new[](size_t size) {
    return ::operator new(size);
}

void *operator new(size_t size, std::align_val_t align) {
    if (g_counting.load(std::memory_order_relaxed))
        g_allocations.fetch_add(1, std::memory_order_relaxed);
    size_t alignment = static_cast<size_t>(align);
    size_t rounded = ((size + alignment - 1) / alignment) * alignment;
    void *ptr = std::aligned_alloc(alignment, rounded ? rounded : alignment);
    if (!ptr)
        throw std::bad_alloc();
    return ptr;
}

void *operator new[](size_t size, std::align_val_t align) {
    return ::operator new(size, align);
}

void operator delete(void *ptr) noexcept {
    std::free(ptr);
}
void operator delete[](void *ptr) noexcept {
    std::free(ptr);
}
void operator delete(void *ptr, size_t) noexcept {
    std::free(ptr);
}
void operator delete[](void *ptr, size_t) noexcept {
    std::free(ptr);
}
void operator delete(void *ptr, std::align_val_t) noexcept {
    std::free(ptr);
}
void operator delete[](void *ptr, std::align_val_t) noexcept {
    std::free(ptr);
}
void operator delete(void *ptr, size_t, std::align_val_t) noexcept {
    std::free(ptr);
}
void operator delete[](void *ptr, size_t, std::align_val_t) noexcept {
    std::free(ptr);
}

// ---------------------------------------------------------------------------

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

bool rewritten_to(const char *path, const char *expected) {
    return strcmp(iorewrite0(path).c_str(), expected) == 0;
}

long count_allocations(const char *path, int iterations) {
    g_allocations.store(0);
    g_counting.store(true);
    for (int i = 0; i < iterations; i++) {
        auto result = iorewrite0(path);
        // Touch the result so that the compiler cannot optimize it away.
        if (result.c_str()[0] == '\0' && i == -1)
            printf("unreachable");
    }
    g_counting.store(false);
    return g_allocations.load();
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T1.3a zero-allocation path rewrite tests\n");

    // --- no rewrite rules at all ------------------------------------------
    shim::rewrite_filesystem_access.clear();
    check(rewritten_to("/data/data/com.mojang.minecraftpe/file.txt",
                       "/data/data/com.mojang.minecraftpe/file.txt"),
          "a path stays untouched without rewrite rules");
    check(rewritten_to(nullptr, ""), "a null path becomes an empty path");
    check(rewritten_to("", ""), "an empty path stays empty");

    // --- the fast path does not allocate ----------------------------------
    long allocations = count_allocations("/data/data/com.mojang.minecraftpe/file.txt", 1000);
    check(allocations == 0, ("the fast path does not allocate (1000 calls, " +
                                     std::to_string(allocations) + " allocations)")
                                   .c_str());

    // --- prefix rules ------------------------------------------------------
    shim::rewrite_filesystem_access = {
            {"/data/data/com.mojang.minecraftpe", "/tmp/real"},
            {".", "/tmp/assets/"},
    };
    check(rewritten_to("/data/data/com.mojang.minecraftpe/file.txt", "/tmp/real/file.txt"),
          "an absolute path is rewritten by the prefix rule");
    check(rewritten_to("relative/path", "/tmp/assets/relative/path"),
          "a relative path is rewritten by the \".\" rule");
    check(rewritten_to("/absolute/path", "/absolute/path"),
          "an absolute path is not rewritten by the \".\" rule");
    check(rewritten_to("/data/data/com.mojang.minecraftpe", "/tmp/real"),
          "a path that is exactly the prefix is rewritten");

    // --- the "already rewritten" guard -------------------------------------
    shim::rewrite_filesystem_access = {{"/data", "/data/real"}};
    check(rewritten_to("/data/file.txt", "/data/file.txt"),
          "a path is not rewritten when the target already starts with the prefix");

    // --- an empty prefix never matches -------------------------------------
    shim::rewrite_filesystem_access = {{"", "/tmp/real"}};
    check(rewritten_to("/data/file.txt", "/data/file.txt"),
          "an empty prefix does not rewrite anything");

    // --- the whole way through the shim ------------------------------------
    std::map<std::string, void *> symbols;
    for (auto const &symbol : shim::get_shimmed_symbols())
        symbols[symbol.name] = symbol.value;

    auto it = symbols.find("access");
    if (it == symbols.end()) {
        printf("  FAIL access is not registered\n");
        g_failures++;
    } else {
        auto fn_access = (int (*)(const char *, int)) it->second;

        const char *real_dir = "/tmp/mankind-iorewrite-real";
        const char *fake_dir = "/tmp/mankind-iorewrite-fake";
        std::string command = "mkdir -p " + std::string(real_dir) + " && touch " +
                              std::string(real_dir) + "/file.txt";
        if (system(command.c_str()) != 0)
            printf("  info could not create the test files\n");

        // A rule that does not match: the fast path, no allocation at all.
        shim::rewrite_filesystem_access = {{"/mankind-no-such-prefix", real_dir}};
        std::string existing = std::string(real_dir) + "/file.txt";
        std::string missing = std::string(real_dir) + "/missing.txt";
        // Warm up, the first call into the C library can allocate for its own
        // one time initialization.
        fn_access(existing.c_str(), F_OK);
        g_allocations.store(0);
        g_counting.store(true);
        int ret = fn_access(existing.c_str(), F_OK);
        g_counting.store(false);
        check(ret == 0, "the shim opens the path");
        check(g_allocations.load() == 0, ("the shim does not allocate for the rewrite (" +
                                                  std::to_string(g_allocations.load()) + " allocations)")
                                                 .c_str());

        // A rule that matches: the path is rewritten, the rewritten path has
        // to be built on the heap.
        shim::rewrite_filesystem_access = {{fake_dir, real_dir}};
        std::string fake_existing = std::string(fake_dir) + "/file.txt";
        std::string fake_missing = std::string(fake_dir) + "/missing.txt";
        check(fn_access(fake_existing.c_str(), F_OK) == 0, "the shim opens the rewritten path");
        check(fn_access(fake_missing.c_str(), F_OK) != 0, "a missing file is still reported as missing");
    }

    shim::rewrite_filesystem_access.clear();

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
