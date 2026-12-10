// Verification for T1.5a (libc-shim: in-place pthread_mutex_t on Linux).
//
// The shim used to keep every bionic mutex in a heap allocated payload and
// stored a pointer to it inside the bionic struct, which cost a malloc/free
// pair per mutex plus a pointer indirection on every lock/unlock.  On Linux
// the host mutex is 40 bytes and fits into bionic's 40 byte struct, so it is
// now stored in place.
//
// The test drives the shim through its public entry point
// (shim::get_shimmed_symbols), i.e. exactly the path the game uses to resolve
// its libc symbols, and checks that
//   * the host mutex really lives inside the bionic struct (the first word
//     becomes the host lock word while the mutex is held),
//   * bionic's static initializers (normal / recursive / errorcheck) keep
//     their semantics,
//   * dynamically initialized mutexes keep their semantics,
//   * mutexes that are not aligned for the host struct still work (they keep
//     using the heap payload),
//   * the mutex still works together with a condition variable.
//
// Build & run: bench/tests/run-pthread-mutex-test.sh

#include <libc_shim.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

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

// bionic's pthread_mutex_t (LP64): int32_t data[10]
struct BionicMutex {
    int32_t data[10];
};
static_assert(sizeof(BionicMutex) == 40, "bionic's pthread_mutex_t is expected to be 40 bytes");

// bionic's pthread_mutexattr_t: a 4 bit enum
struct BionicMutexAttr {
    uint32_t type : 4;
};
static_assert(sizeof(BionicMutexAttr) == 4, "bionic's pthread_mutexattr_t is expected to be 4 bytes");

// bionic's pthread_cond_t (LP64): int32_t data[12]
struct BionicCond {
    int32_t data[12];
};
static_assert(sizeof(BionicCond) == 48, "bionic's pthread_cond_t is expected to be 48 bytes");

// bionic encodes the kind of a statically initialized mutex in the upper bits
// of the first word of the struct.
constexpr int32_t kNormalInit = 0x0000;
constexpr int32_t kRecursiveInit = 0x4000;
constexpr int32_t kErrorcheckInit = 0x8000;

// The kind values of bionic's pthread_mutexattr_t.
constexpr int kTypeNormal = 0;
constexpr int kTypeRecursive = 1;
constexpr int kTypeErrorcheck = 2;

int (*fn_mutex_init)(void *, const void *);
int (*fn_mutex_destroy)(void *);
int (*fn_mutex_lock)(void *);
int (*fn_mutex_unlock)(void *);
int (*fn_mutex_trylock)(void *);
int (*fn_mutexattr_init)(void *);
int (*fn_mutexattr_settype)(void *, int);
int (*fn_cond_init)(void *, const void *);
int (*fn_cond_destroy)(void *);
int (*fn_cond_wait)(void *, void *);
int (*fn_cond_signal)(void *);

bool load_symbols() {
    std::map<std::string, void *> symbols;
    for (auto const &symbol : shim::get_shimmed_symbols())
        symbols[symbol.name] = symbol.value;

    struct Binding {
        const char *name;
        void **target;
    };
    const Binding bindings[] = {
            {"pthread_mutex_init", (void **) &fn_mutex_init},
            {"pthread_mutex_destroy", (void **) &fn_mutex_destroy},
            {"pthread_mutex_lock", (void **) &fn_mutex_lock},
            {"pthread_mutex_unlock", (void **) &fn_mutex_unlock},
            {"pthread_mutex_trylock", (void **) &fn_mutex_trylock},
            {"pthread_mutexattr_init", (void **) &fn_mutexattr_init},
            {"pthread_mutexattr_settype", (void **) &fn_mutexattr_settype},
            {"pthread_cond_init", (void **) &fn_cond_init},
            {"pthread_cond_destroy", (void **) &fn_cond_destroy},
            {"pthread_cond_wait", (void **) &fn_cond_wait},
            {"pthread_cond_signal", (void **) &fn_cond_signal},
    };

    for (auto const &binding : bindings) {
        auto it = symbols.find(binding.name);
        if (it == symbols.end()) {
            printf("  FAIL %s is not registered\n", binding.name);
            g_failures++;
            return false;
        }
        *binding.target = it->second;
    }
    return true;
}

// A mutex as it is used by the game: statically initialized and aligned well
// enough for the host struct.
alignas(8) BionicMutex g_static_normal = {{kNormalInit}};
alignas(8) BionicMutex g_static_recursive = {{kRecursiveInit}};
alignas(8) BionicMutex g_static_errorcheck = {{kErrorcheckInit}};

// The same, but at an address that is only 4 byte aligned - such a mutex can
// not hold the host struct in place and keeps using the heap payload.
alignas(16) char g_misaligned_storage[64];

BionicMutex *misaligned_mutex() {
    auto *mutex = reinterpret_cast<BionicMutex *>(g_misaligned_storage + 4);
    memset(mutex, 0, sizeof(*mutex));
    return mutex;
}

// --- helpers ---------------------------------------------------------------

int init_mutex(BionicMutex *mutex, int type) {
    BionicMutexAttr attr = {};
    fn_mutexattr_init(&attr);
    fn_mutexattr_settype(&attr, type);
    return fn_mutex_init(mutex, &attr);
}

// Locks the mutex from another thread and returns once it is held.
struct Holder {
    BionicMutex *mutex;
    std::atomic<bool> locked{false};
    std::atomic<bool> release{false};
    std::thread thread;

    void start() {
        thread = std::thread([this]() {
            fn_mutex_lock(mutex);
            locked.store(true);
            while (!release.load())
                std::this_thread::yield();
            fn_mutex_unlock(mutex);
        });
        while (!locked.load())
            std::this_thread::yield();
    }

    void stop() {
        release.store(true);
        thread.join();
    }
};

// --- tests -----------------------------------------------------------------

void test_static_normal() {
    printf("static PTHREAD_MUTEX_INITIALIZER\n");
    int ret = fn_mutex_lock(&g_static_normal);
    check(ret == 0, "the mutex can be locked");
    check(g_static_normal.data[0] != 0, "the host lock word lives in the bionic struct");
    ret = fn_mutex_unlock(&g_static_normal);
    check(ret == 0, "the mutex can be unlocked");
    check(g_static_normal.data[0] == 0, "the host lock word is cleared again");
    check(fn_mutex_destroy(&g_static_normal) == 0, "the mutex can be destroyed");
}

void test_static_recursive() {
    printf("static PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP\n");
    int ret = fn_mutex_lock(&g_static_recursive);
    check(ret == 0, "the mutex can be locked");
    check(g_static_recursive.data[0] != kRecursiveInit, "the static initializer was converted");
    ret = fn_mutex_lock(&g_static_recursive);
    check(ret == 0, "the mutex can be locked recursively");
    ret = fn_mutex_unlock(&g_static_recursive);
    check(ret == 0, "the recursive lock can be released");
    ret = fn_mutex_unlock(&g_static_recursive);
    check(ret == 0, "the mutex can be unlocked completely");
    check(fn_mutex_destroy(&g_static_recursive) == 0, "the mutex can be destroyed");
}

void test_static_errorcheck() {
    printf("static PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP\n");
    int ret = fn_mutex_lock(&g_static_errorcheck);
    check(ret == 0, "the mutex can be locked");
    check(g_static_errorcheck.data[0] != kErrorcheckInit, "the static initializer was converted");
    ret = fn_mutex_lock(&g_static_errorcheck);
    check(ret == EDEADLK, "locking it again reports EDEADLK");
    ret = fn_mutex_unlock(&g_static_errorcheck);
    check(ret == 0, "the mutex can be unlocked");
    check(fn_mutex_destroy(&g_static_errorcheck) == 0, "the mutex can be destroyed");
}

void test_dynamic_mutexes() {
    printf("dynamically initialized mutexes\n");
    alignas(8) BionicMutex normal = {};
    alignas(8) BionicMutex recursive = {};
    alignas(8) BionicMutex errorcheck = {};

    check(init_mutex(&normal, kTypeNormal) == 0, "a normal mutex can be initialized");
    check(init_mutex(&recursive, kTypeRecursive) == 0, "a recursive mutex can be initialized");
    check(init_mutex(&errorcheck, kTypeErrorcheck) == 0, "an errorcheck mutex can be initialized");

    check(fn_mutex_lock(&normal) == 0, "the normal mutex can be locked");
    check(normal.data[0] != 0, "the host lock word lives in the bionic struct");
    check(fn_mutex_unlock(&normal) == 0, "the normal mutex can be unlocked");

    check(fn_mutex_lock(&recursive) == 0, "the recursive mutex can be locked");
    check(fn_mutex_lock(&recursive) == 0, "the recursive mutex can be locked recursively");
    check(fn_mutex_unlock(&recursive) == 0, "the recursive lock can be released");
    check(fn_mutex_unlock(&recursive) == 0, "the recursive mutex can be unlocked completely");

    check(fn_mutex_lock(&errorcheck) == 0, "the errorcheck mutex can be locked");
    check(fn_mutex_lock(&errorcheck) == EDEADLK, "locking it again reports EDEADLK");
    check(fn_mutex_unlock(&errorcheck) == 0, "the errorcheck mutex can be unlocked");

    check(fn_mutex_destroy(&normal) == 0, "the normal mutex can be destroyed");
    check(fn_mutex_destroy(&recursive) == 0, "the recursive mutex can be destroyed");
    check(fn_mutex_destroy(&errorcheck) == 0, "the errorcheck mutex can be destroyed");
}

void test_trylock() {
    printf("pthread_mutex_trylock\n");
    alignas(8) BionicMutex mutex = {};
    check(init_mutex(&mutex, kTypeNormal) == 0, "the mutex can be initialized");

    Holder holder;
    holder.mutex = &mutex;
    holder.start();

    int ret = fn_mutex_trylock(&mutex);
    check(ret == EBUSY, "trylock reports EBUSY while the mutex is held");

    holder.stop();
    ret = fn_mutex_trylock(&mutex);
    check(ret == 0, "trylock succeeds once the mutex is free");
    check(fn_mutex_unlock(&mutex) == 0, "the mutex can be unlocked");

    check(fn_mutex_destroy(&mutex) == 0, "the mutex can be destroyed");
}

void test_contention() {
    printf("mutual exclusion under contention\n");
    alignas(8) BionicMutex mutex = {};
    check(init_mutex(&mutex, kTypeNormal) == 0, "the mutex can be initialized");

    constexpr int kThreads = 8;
    constexpr int kIterations = 20000;
    std::atomic<int> counter{0};
    std::atomic<int> inside{0};
    std::atomic<bool> overlapped{false};

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; i++) {
        threads.emplace_back([&]() {
            for (int j = 0; j < kIterations; j++) {
                fn_mutex_lock(&mutex);
                if (inside.fetch_add(1) != 0)
                    overlapped.store(true);
                counter.fetch_add(1);
                inside.fetch_sub(1);
                fn_mutex_unlock(&mutex);
            }
        });
    }
    for (auto &thread : threads)
        thread.join();

    check(counter.load() == kThreads * kIterations, "every increment happened");
    check(!overlapped.load(), "no two threads were inside the critical section");
    check(fn_mutex_destroy(&mutex) == 0, "the mutex can be destroyed");
}

void test_concurrent_first_use() {
    printf("concurrent first use of a static recursive mutex\n");
    alignas(8) BionicMutex mutex = {{kRecursiveInit}};
    std::atomic<int> locked{0};

    std::vector<std::thread> threads;
    for (int i = 0; i < 8; i++) {
        threads.emplace_back([&]() {
            if (fn_mutex_lock(&mutex) == 0) {
                locked.fetch_add(1);
                fn_mutex_unlock(&mutex);
            }
        });
    }
    for (auto &thread : threads)
        thread.join();

    check(locked.load() == 8, "every thread could lock the mutex");
    check(mutex.data[0] == 0, "the mutex was converted exactly once");
    check(fn_mutex_lock(&mutex) == 0, "the mutex is still recursive");
    check(fn_mutex_lock(&mutex) == 0, "the mutex can be locked recursively");
    check(fn_mutex_unlock(&mutex) == 0, "the recursive lock can be released");
    check(fn_mutex_unlock(&mutex) == 0, "the mutex can be unlocked completely");
    check(fn_mutex_destroy(&mutex) == 0, "the mutex can be destroyed");
}

void test_misaligned_mutex() {
    printf("mutex that is not aligned for the host struct\n");
    auto *mutex = misaligned_mutex();
    check((reinterpret_cast<uintptr_t>(mutex) % alignof(pthread_mutex_t)) != 0,
          "the mutex is only 4 byte aligned");
    check(init_mutex(mutex, kTypeNormal) == 0, "the mutex can be initialized");
    check(fn_mutex_lock(mutex) == 0, "the mutex can be locked");
    check(fn_mutex_unlock(mutex) == 0, "the mutex can be unlocked");
    check(fn_mutex_destroy(mutex) == 0, "the mutex can be destroyed");
}

void test_cond_wait() {
    printf("condition variable with an in place mutex\n");
    alignas(8) BionicMutex mutex = {};
    alignas(8) BionicCond cond = {};
    check(init_mutex(&mutex, kTypeNormal) == 0, "the mutex can be initialized");
    check(fn_cond_init(&cond, nullptr) == 0, "the condition variable can be initialized");

    std::atomic<bool> waiting{false};
    std::atomic<bool> done{false};
    std::thread waiter([&]() {
        fn_mutex_lock(&mutex);
        waiting.store(true);
        fn_cond_wait(&cond, &mutex);
        done.store(true);
        fn_mutex_unlock(&mutex);
    });

    while (!waiting.load())
        std::this_thread::yield();
    // Give the waiter some time to block on the condition variable.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    check(!done.load(), "the waiter is blocked in the condition variable");

    fn_mutex_lock(&mutex);
    fn_cond_signal(&cond);
    fn_mutex_unlock(&mutex);

    waiter.join();
    check(done.load(), "the waiter was woken up");
    check(fn_mutex_destroy(&mutex) == 0, "the mutex can be destroyed");
    check(fn_cond_destroy(&cond) == 0, "the condition variable can be destroyed");
}

// --- benchmark -------------------------------------------------------------

double benchmark_shim() {
    alignas(8) BionicMutex mutex = {};
    init_mutex(&mutex, kTypeNormal);

    constexpr int kThreads = 4;
    constexpr int kIterations = 200000;
    std::atomic<bool> start{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; i++) {
        threads.emplace_back([&]() {
            while (!start.load())
                std::this_thread::yield();
            for (int j = 0; j < kIterations; j++) {
                fn_mutex_lock(&mutex);
                fn_mutex_unlock(&mutex);
            }
        });
    }
    auto begin = std::chrono::steady_clock::now();
    start.store(true);
    for (auto &thread : threads)
        thread.join();
    auto end = std::chrono::steady_clock::now();
    fn_mutex_destroy(&mutex);
    return std::chrono::duration<double>(end - begin).count();
}

double benchmark_host() {
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_init(&mutex, nullptr);

    constexpr int kThreads = 4;
    constexpr int kIterations = 200000;
    std::atomic<bool> start{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; i++) {
        threads.emplace_back([&]() {
            while (!start.load())
                std::this_thread::yield();
            for (int j = 0; j < kIterations; j++) {
                pthread_mutex_lock(&mutex);
                pthread_mutex_unlock(&mutex);
            }
        });
    }
    auto begin = std::chrono::steady_clock::now();
    start.store(true);
    for (auto &thread : threads)
        thread.join();
    auto end = std::chrono::steady_clock::now();
    pthread_mutex_destroy(&mutex);
    return std::chrono::duration<double>(end - begin).count();
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T1.5a in-place pthread_mutex_t tests\n");

    if (!load_symbols())
        return 1;

    test_static_normal();
    test_static_recursive();
    test_static_errorcheck();
    test_dynamic_mutexes();
    test_trylock();
    test_contention();
    test_concurrent_first_use();
    test_misaligned_mutex();
    test_cond_wait();

    // Warm up, then measure the shim against the host mutex as a reference.
    benchmark_shim();
    double shim_seconds = benchmark_shim();
    double host_seconds = benchmark_host();
    constexpr int kThreads = 4;
    constexpr int kIterations = 200000;
    double operations = (double) kThreads * kIterations;
    printf("  info lock/unlock: shim %.1f ns/op, host %.1f ns/op\n",
           shim_seconds / operations * 1e9, host_seconds / operations * 1e9);

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
