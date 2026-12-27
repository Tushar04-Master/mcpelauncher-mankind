// Verification for T1.5b (libc-shim: macOS sync payload slab pool).
//
// On macOS the host pthread_mutex_t is 64 bytes and does not fit into
// bionic's 40 byte struct, so every mutex/cond/rwlock payload used to be a
// malloc/free pair per object. T1.5b recycles those payloads out of fixed
// size slab slots instead (64 B for mutex+cond, 208 B for the rwlock).
//
// The test drives the shim functions directly - the very functions the game
// resolves through add_pthread_shimmed_symbols - and checks that
//   * payloads are unique, sufficiently aligned and stable across lookups,
//   * the lazy static-initializer path allocates once under concurrency,
//   * normal/recursive/errorcheck mutexes, condition variables and rwlocks
//     keep their semantics on pooled payloads,
//   * slots are recycled (init/destroy churn does not grow the chunk count),
//   * every allocation is returned (the outstanding counter goes back to 0),
//   * concurrent churn from several threads neither crashes nor deadlocks,
//   * the pool survives fork() (the child resets it and keeps working).
//
// The pool statistics are macOS only; on other platforms the pool-specific
// assertions turn into no-ops and the semantics checks still run.
//
// Build & run: bench/tests/run-mutex-pool-test.sh

// Included by relative path on purpose: libc-shim's src/ directory holds an
// errno.h that must not shadow the system one, so src/ is not on the include
// search path (see run-mutex-pool-test.sh). Quoted includes inside
// pthreads.h resolve against its own directory.
#include "../../libc-shim/src/pthreads.h"
#include "../../libc-shim/src/errno.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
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

#ifdef __APPLE__
constexpr bool kPool = true;
#else
constexpr bool kPool = false;
#endif

size_t mutex_outstanding() { return shim::bionic::mutex_pool_stats().outstanding; }
size_t mutex_chunks() { return shim::bionic::mutex_pool_stats().chunks; }
size_t rwlock_outstanding() { return shim::bionic::rwlock_pool_stats().outstanding; }
size_t rwlock_chunks() { return shim::bionic::rwlock_pool_stats().chunks; }

// ---------------------------------------------------------------------------

void test_payload_uniqueness_and_alignment() {
    printf("payload uniqueness, alignment and stability\n");
    constexpr int kCount = 600; // below one 64 KiB chunk (1024 slots)
    std::vector<shim::pthread_mutex_t> mutexes(kCount);
    for (auto &m : mutexes)
        m = shim::pthread_mutex_t{};

    std::vector<void *> payloads;
    payloads.reserve(kCount);
    for (int i = 0; i < kCount; i++) {
        void *p = (void *)shim::bionic::to_host(&mutexes[i]);
        payloads.push_back(p);
        // The lookup must not allocate a second payload.
        if ((void *)shim::bionic::to_host(&mutexes[i]) != p) {
            printf("  FAIL to_host is not stable for mutex %d\n", i);
            g_failures++;
            break;
        }
    }

    std::vector<void *> sorted = payloads;
    std::sort(sorted.begin(), sorted.end());
    bool unique = true;
    bool aligned = true;
    for (int i = 0; i < kCount; i++) {
        if (i && sorted[i] == sorted[i - 1])
            unique = false;
        if ((reinterpret_cast<uintptr_t>(sorted[i]) % 16) != 0)
            aligned = false;
    }
    check(unique, "600 mutex payloads are all distinct");
    check(aligned, "all mutex payloads are 16-byte aligned");

    for (int i = 0; i < kCount; i++)
        shim::pthread_mutex_destroy(&mutexes[i]);
    if (kPool)
        check(mutex_outstanding() == 0, "mutex outstanding is back to 0 after destroy");
}

void test_lazy_static_initializer() {
    printf("lazy static initializer (to_host on a zeroed struct)\n");
    shim::pthread_mutex_t m{};
    void *p1 = (void *)shim::bionic::to_host(&m);
    void *p2 = (void *)shim::bionic::to_host(&m);
    check(p1 != nullptr && p1 == p2, "the static initializer allocates exactly one payload");
    check(shim::pthread_mutex_lock(&m) == 0, "the lazily initialized mutex locks");
    check(shim::pthread_mutex_unlock(&m) == 0, "the lazily initialized mutex unlocks");
    shim::pthread_mutex_destroy(&m);

    // Concurrent first use of the same zeroed mutex: exactly one payload.
    shim::pthread_mutex_t shared{};
    std::atomic<void *> observed{nullptr};
    std::atomic<int> mismatches{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; t++) {
        threads.emplace_back([&] {
            for (int i = 0; i < 1000; i++) {
                void *p = (void *)shim::bionic::to_host(&shared);
                void *prev = observed.load();
                if (prev != nullptr && prev != p)
                    mismatches.fetch_add(1);
                observed.compare_exchange_weak(prev, p);
            }
        });
    }
    for (auto &th : threads)
        th.join();
    check(mismatches.load() == 0, "8 threads racing on one zeroed mutex see a single payload");
    shim::pthread_mutex_destroy(&shared);
}

void test_mutex_semantics() {
    printf("mutex semantics on pooled payloads\n");
    // Normal: mutual exclusion.
    {
        shim::pthread_mutex_t m{};
        shim::pthread_mutex_init(&m, nullptr);
        std::atomic<int> counter{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; t++) {
            threads.emplace_back([&] {
                for (int i = 0; i < 5000; i++) {
                    shim::pthread_mutex_lock(&m);
                    counter.fetch_add(1);
                    shim::pthread_mutex_unlock(&m);
                }
            });
        }
        for (auto &th : threads)
            th.join();
        check(counter.load() == 8 * 5000, "a normal mutex serializes 8x5000 increments");
        shim::pthread_mutex_destroy(&m);
    }
    // Recursive: re-locking by the owner works.
    {
        shim::pthread_mutexattr_t attr{};
        shim::pthread_mutexattr_init(&attr);
        shim::pthread_mutexattr_settype(&attr, (int)shim::bionic::mutex_type::RECURSIVE);
        shim::pthread_mutex_t m{};
        shim::pthread_mutex_init(&m, &attr);
        int ok = shim::pthread_mutex_lock(&m) == 0 && shim::pthread_mutex_lock(&m) == 0
                && shim::pthread_mutex_unlock(&m) == 0 && shim::pthread_mutex_unlock(&m) == 0;
        check(ok != 0, "a recursive mutex can be locked twice by its owner");
        shim::pthread_mutex_destroy(&m);
    }
    // Errorcheck: double lock fails with EPERM.
    {
        shim::pthread_mutexattr_t attr{};
        shim::pthread_mutexattr_init(&attr);
        shim::pthread_mutexattr_settype(&attr, (int)shim::bionic::mutex_type::ERRORCHECK);
        shim::pthread_mutex_t m{};
        shim::pthread_mutex_init(&m, &attr);
        shim::pthread_mutex_lock(&m);
        int ret = shim::pthread_mutex_lock(&m);
        // glibc and bionic agree on EDEADLK; macOS' host returns it too and
        // the shim translates it into bionic's numbering (35).
        check(ret == shim::bionic::translate_errno_from_host(EDEADLK),
                "an errorcheck mutex rejects a recursive lock with EDEADLK");
        shim::pthread_mutex_unlock(&m);
        shim::pthread_mutex_destroy(&m);
    }
    // Trylock on a held mutex fails, then succeeds once it is free.
    {
        shim::pthread_mutex_t m{};
        shim::pthread_mutex_init(&m, nullptr);
        shim::pthread_mutex_lock(&m);
        check(shim::pthread_mutex_trylock(&m) == EBUSY, "trylock on a held mutex is EBUSY");
        shim::pthread_mutex_unlock(&m);
        check(shim::pthread_mutex_trylock(&m) == 0, "trylock on a free mutex succeeds");
        shim::pthread_mutex_unlock(&m);
        shim::pthread_mutex_destroy(&m);
    }
}

void test_cond_producer_consumer() {
    printf("condition variable producer/consumer\n");
    shim::pthread_mutex_t m{};
    shim::pthread_cond_t c{};
    shim::pthread_mutex_init(&m, nullptr);
    shim::pthread_cond_init(&c, nullptr);

    std::atomic<long> produced{0};
    std::atomic<long> consumed{0};
    std::atomic<bool> done{false};

    std::thread producer([&] {
        for (long i = 1; i <= 2000; i++) {
            shim::pthread_mutex_lock(&m);
            produced.store(i);
            shim::pthread_cond_signal(&c);
            shim::pthread_mutex_unlock(&m);
        }
        done.store(true);
        shim::pthread_cond_broadcast(&c);
    });

    long last = 0;
    for (;;) {
        shim::pthread_mutex_lock(&m);
        while (produced.load() == last && !done.load())
            shim::pthread_cond_wait(&c, &m);
        if (produced.load() != last) {
            last = produced.load();
            consumed.store(last);
        }
        shim::pthread_mutex_unlock(&m);
        if (done.load() && produced.load() == last)
            break;
    }
    producer.join();
    check(consumed.load() == 2000, "the consumer observes every produced value");

    shim::pthread_mutex_destroy(&m);
    shim::pthread_cond_destroy(&c);
    if (kPool) {
        check(mutex_outstanding() == 0, "mutex outstanding is 0 after the cond test");
        check(rwlock_outstanding() == 0, "no rwlock leaked by the cond test");
    }
}

void test_rwlock() {
    printf("rwlock readers/writer\n");
    // The rd/wr lock operations are not plain shim functions - the shim
    // registers them through the argument-rewrite helper (see
    // add_pthread_shimmed_symbols), so the test uses the very same
    // instantiated rewrites.
    using rwlock_ops = shim::detail::arg_rewrite_helper<int (::pthread_rwlock_t *)>;
    auto rdlock = rwlock_ops::rewrite<::pthread_rwlock_rdlock>;
    auto wrlock = rwlock_ops::rewrite<::pthread_rwlock_wrlock>;
    auto rwunlock = rwlock_ops::rewrite<::pthread_rwlock_unlock>;

    shim::pthread_rwlock_t rw{};
    shim::pthread_rwlock_init(&rw, nullptr);
    std::atomic<long> value{0};
    std::atomic<bool> stop{false};
    std::atomic<int> regressions{0};

    std::vector<std::thread> readers;
    for (int r = 0; r < 4; r++) {
        readers.emplace_back([&] {
            long seen = 0;
            while (!stop.load()) {
                rdlock(&rw);
                long v = value.load();
                if (v < seen)
                    regressions.fetch_add(1);
                seen = v;
                rwunlock(&rw);
            }
        });
    }
    std::thread writer([&] {
        for (long i = 1; i <= 5000; i++) {
            wrlock(&rw);
            value.store(i);
            rwunlock(&rw);
        }
        stop.store(true);
    });
    writer.join();
    for (auto &th : readers)
        th.join();
    check(regressions.load() == 0, "readers never observe a smaller value (writer exclusion)");
    check(value.load() == 5000, "the writer completed all 5000 updates");
    shim::pthread_rwlock_destroy(&rw);
    if (kPool)
        check(rwlock_outstanding() == 0, "rwlock outstanding is back to 0");
}

void test_recycling() {
    printf("slot recycling\n");
    if (!kPool) {
        printf("  skip (pool statistics are macOS only)\n");
        return;
    }
    size_t chunks_before = mutex_chunks();
    shim::pthread_mutex_t m{};
    for (int i = 0; i < 5000; i++) {
        shim::pthread_mutex_init(&m, nullptr);
        shim::pthread_mutex_lock(&m);
        shim::pthread_mutex_unlock(&m);
        shim::pthread_mutex_destroy(&m);
    }
    check(mutex_chunks() == chunks_before, "5000 init/destroy cycles allocate no new chunk");
    check(mutex_outstanding() == 0, "every recycled slot is returned");

    // The rwlock class recycles too.
    size_t rw_chunks_before = rwlock_chunks();
    shim::pthread_rwlock_t rw{};
    for (int i = 0; i < 2000; i++) {
        shim::pthread_rwlock_init(&rw, nullptr);
        shim::pthread_rwlock_destroy(&rw);
    }
    check(rwlock_chunks() == rw_chunks_before, "2000 rwlock init/destroy cycles allocate no new chunk");
    check(rwlock_outstanding() == 0, "every rwlock slot is returned");
}

void test_concurrent_churn() {
    printf("concurrent churn (8 threads x 3000 iterations)\n");
    if (!kPool) {
        printf("  skip (pool statistics are macOS only)\n");
        return;
    }
    size_t chunks_before = mutex_chunks();
    shim::pthread_mutex_t hot{};
    shim::pthread_mutex_init(&hot, nullptr);
    std::atomic<long> hot_count{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; t++) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 3000; i++) {
                // A private mutex, cond and rwlock, created and destroyed
                // every iteration - the payloads come from and go back to
                // the shared pool.
                shim::pthread_mutex_t m{};
                shim::pthread_cond_t c{};
                shim::pthread_rwlock_t rw{};
                shim::pthread_mutex_init(&m, nullptr);
                shim::pthread_cond_init(&c, nullptr);
                shim::pthread_rwlock_init(&rw, nullptr);
                shim::pthread_mutex_lock(&m);
                shim::pthread_mutex_unlock(&m);
                shim::pthread_cond_destroy(&c);
                shim::pthread_rwlock_destroy(&rw);

                if ((i & 15) == 0) {
                    shim::pthread_mutex_lock(&hot);
                    hot_count.fetch_add(1);
                    shim::pthread_mutex_unlock(&hot);
                }
                shim::pthread_mutex_destroy(&m);
            }
        });
    }
    for (auto &th : threads)
        th.join();
    shim::pthread_mutex_destroy(&hot);

    check(hot_count.load() == 8 * ((3000 + 15) / 16), "the shared hot mutex serialized every access");
    check(mutex_outstanding() == 0, "mutex outstanding is 0 after the churn");
    check(rwlock_outstanding() == 0, "rwlock outstanding is 0 after the churn");
    size_t grown = mutex_chunks() - chunks_before;
    char buf[128];
    snprintf(buf, sizeof(buf), "the churn needed at most a few new chunks (got %zu)", grown);
    check(grown <= 16, buf);
}

void test_fork() {
    printf("fork safety\n");
    shim::pthread_mutex_t held{};
    shim::pthread_mutex_init(&held, nullptr);
    shim::pthread_mutex_lock(&held); // held across the fork on purpose

    pid_t pid = fork();
    if (pid < 0) {
        check(false, "fork() succeeded");
        shim::pthread_mutex_unlock(&held);
        shim::pthread_mutex_destroy(&held);
        return;
    }
    if (pid == 0) {
        // Child: the inherited pool state must have been reset. Never touch
        // the mutex the parent holds; churn fresh objects instead. If the
        // reset is broken the spinlock or the freelist is corrupt and this
        // either crashes or hangs - the alarm turns a hang into a failure.
        alarm(10);
        for (int i = 0; i < 200; i++) {
            shim::pthread_mutex_t m{};
            shim::pthread_cond_t c{};
            shim::pthread_mutex_init(&m, nullptr);
            shim::pthread_cond_init(&c, nullptr);
            shim::pthread_mutex_lock(&m);
            shim::pthread_mutex_unlock(&m);
            shim::pthread_cond_destroy(&c);
            shim::pthread_mutex_destroy(&m);
        }
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    check(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the forked child kept working and exited 0");

    shim::pthread_mutex_unlock(&held);
    shim::pthread_mutex_destroy(&held);
}

} // namespace

int main() {
    printf("== mutex_pool_test (T1.5b) ==\n");
    test_payload_uniqueness_and_alignment();
    test_lazy_static_initializer();
    test_mutex_semantics();
    test_cond_producer_consumer();
    test_rwlock();
    test_recycling();
    test_concurrent_churn();
    test_fork();

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}