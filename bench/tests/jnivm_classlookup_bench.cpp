// Measurement for T3.1b (libjnivm + core, MAN Two): JNI class lookup.
//
// FindClass is the hottest JNI call the game makes - every java/lang/String or
// java/lang/Object reference goes through it, and it answers with a map lookup
// on the class map of the VM.  A plain std::unordered_map<std::string, ...>
// answers a lookup that only has a `const char*` by building a temporary
// std::string, so every lookup allocated (and freed) a heap block.  The map now
// uses a transparent hash/comparator (jnivm/string_hash.h), so the lookup walks
// the characters directly.
//
// The benchmark measures the map lookup in isolation and the full FindClass
// path, because the full path has another allocation of its own (the local
// frame push of the returned object, with EnableJNIVMGC on) that this change
// does not touch.
//
// Build & run: bench/tests/run-jnivm-classlookup-bench.sh

#include <jnivm.h>
#include <jnivm/string_hash.h>
#include <jnivm/env.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};

void *countedAllocate(std::size_t size) {
    if (g_counting.load(std::memory_order_relaxed))
        g_allocations.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(size == 0 ? 1 : size);
}

}  // namespace

void *operator new(std::size_t size) {
    return countedAllocate(size);
}
void *operator new[](std::size_t size) {
    return countedAllocate(size);
}
void operator delete(void *ptr) noexcept {
    std::free(ptr);
}
void operator delete[](void *ptr) noexcept {
    std::free(ptr);
}
void operator delete(void *ptr, std::size_t) noexcept {
    std::free(ptr);
}
void operator delete[](void *ptr, std::size_t) noexcept {
    std::free(ptr);
}

// The class names Minecraft resolves over and over.
static const char *kClasses[] = {
    "com/mojang/minecraftpe/MainActivity",
    "java/lang/Object",
    "java/lang/String",
    "java/lang/Class",
    "android/os/SystemClock",
};
static const int kClassCount = (int) (sizeof(kClasses) / sizeof(*kClasses));

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T3.1b JNI class lookup bench\n");

    jnivm::VM vm;
    JNIEnv *env = vm.GetJNIEnv();

    // Warm up: create the classes and the map, and touch every path once.
    for (const char *name : kClasses)
        env->FindClass(name);
    for (const char *name : kClasses)
        env->FindClass(name);

    auto timeLoop = [&](const char *what, auto &&body, int iterations) {
        auto begin = std::chrono::steady_clock::now();
        for (int i = 0; i < iterations; i++)
            body();
        auto elapsed = std::chrono::steady_clock::now() - begin;
        double ns = (double) std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count() / iterations;
        printf("  %-34s %8.2f ns per call\n", what, ns);
        return ns;
    };
    auto countAllocations = [&](const char *what, auto &&body, int iterations) {
        g_allocations.store(0);
        g_counting.store(true, std::memory_order_relaxed);
        for (int i = 0; i < iterations; i++)
            body();
        g_counting.store(false, std::memory_order_relaxed);
        double per = (double) g_allocations.load() / (double) iterations;
        printf("  %-34s %6.3f allocations per call (%ld in %d calls)\n", what, per, g_allocations.load(),
               iterations);
        return per;
    };

    const int iterations = 2000000;

    // --- the map lookup in isolation -----------------------------------------
    // This is the lookup InternalFindClass performs; before the change a plain
    // std::unordered_map<std::string, ...> built a temporary std::string for
    // the const char* key here.
    timeLoop("map lookup only", [&vm] {
        for (int i = 0; i < kClassCount; i++)
            vm.classes.find(kClasses[i]);
    }, iterations);
    countAllocations("map lookup only", [&vm] {
        for (int i = 0; i < kClassCount; i++)
            vm.classes.find(kClasses[i]);
    }, iterations);

    // --- the full FindClass path --------------------------------------------
    timeLoop("FindClass", [&env] {
        for (int i = 0; i < kClassCount; i++)
            env->FindClass(kClasses[i]);
    }, iterations);
    countAllocations("FindClass", [&env] {
        for (int i = 0; i < kClassCount; i++)
            env->FindClass(kClasses[i]);
    }, iterations);

    // --- a class that does not exist: the "create it" path -------------------
    countAllocations("FindClass of a missing class", [env] {
        env->FindClass("com/mojang/minecraftpe/NoSuchClass");
    }, 10000);

    // --- A/B: the old map type against the transparent one ------------------
    // The same 1,000,000 lookups with a plain std::unordered_map<std::string>
    // (which builds a temporary std::string for the const char* key) and with
    // the transparent comparator jnivm uses now.
    auto ab = [&](const char *what, auto &&find) {
        auto begin = std::chrono::steady_clock::now();
        for (int i = 0; i < iterations; i++)
            for (int c = 0; c < kClassCount; c++)
                find(kClasses[c]);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        g_allocations.store(0);
        g_counting.store(true, std::memory_order_relaxed);
        for (int i = 0; i < 100000; i++)
            for (int c = 0; c < kClassCount; c++)
                find(kClasses[c]);
        g_counting.store(false, std::memory_order_relaxed);
        double ns = (double) std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count() /
                    ((double) iterations * kClassCount);
        printf("  %-34s %8.2f ns per lookup, %ld allocations in %d lookups\n", what, ns,
               g_allocations.load(), 100000 * kClassCount);
    };
    {
        std::unordered_map<std::string, int> plain;
        for (int i = 0; i < kClassCount; i++)
            plain.emplace(kClasses[i], i);
        ab("plain unordered_map find(char*)", [&](const char *name) {
            return plain.find(name) != plain.end();
        });
    }
    {
        jnivm::StringMap<int> transparent;
        for (int i = 0; i < kClassCount; i++)
            transparent.emplace(kClasses[i], i);
        ab("transparent find(char*)", [&](const char *name) {
            return transparent.find(name) != transparent.end();
        });
    }

    printf("(bench, not a test - every line is informational)\n");
    return 0;
}