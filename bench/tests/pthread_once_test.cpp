// Verification for T1.5c (libc-shim: pthread_once without the yield() spin).
//
// The shim's pthread_once used to spin with std::this_thread::yield() while
// the initializer was running.  The test checks that
//   * the initializer runs exactly once, even with many concurrent callers,
//   * no wakeup is lost (all callers return),
//   * the waiting threads sleep instead of burning CPU - the process CPU time
//     has to stay far below the wall clock time while the initializer runs.
//
// Build & run: bench/tests/run-pthread-once-test.sh

#include <libc_shim.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

#include <map>

namespace {

int g_failures = 0;

// The initializer is passed as a plain function pointer, so it can not capture.
std::atomic<int> g_concurrent_runs{0};
std::atomic<int> g_simple_runs{0};

void slow_initializer() {
    g_concurrent_runs.fetch_add(1);
    // Keep the initializer running long enough for the other threads to end up
    // in the wait path.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

void check(bool condition, const char *what) {
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        g_failures++;
    }
}

double process_cpu_seconds() {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (double) ts.tv_sec + (double) ts.tv_nsec / 1e9;
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T1.5c pthread_once tests\n");

    std::map<std::string, void *> symbols;
    for (auto const &symbol : shim::get_shimmed_symbols())
        symbols[symbol.name] = symbol.value;

    auto it = symbols.find("pthread_once");
    if (it == symbols.end()) {
        printf("  FAIL pthread_once is not registered\n");
        return 1;
    }
    auto pthread_once = (int (*)(int *, void (*)())) it->second;

    // --- the initializer runs exactly once --------------------------------
    std::atomic<int> runs{0};
    int control = 0; // PTHREAD_ONCE_INIT
    pthread_once(&control, []() { g_simple_runs.fetch_add(1); });

    check(g_simple_runs.load() == 1, "the initializer runs once for a fresh control");
    pthread_once(&control, []() { g_simple_runs.fetch_add(1); });
    check(g_simple_runs.load() == 1, "the initializer is not repeated for a used control");

    // --- concurrent callers, no lost wakeup -------------------------------
    constexpr int kThreads = 8;
    std::atomic<int> completed{0};
    int slow_control = 0;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; i++) {
        threads.emplace_back([&]() {
            pthread_once(&slow_control, slow_initializer);
            completed.fetch_add(1);
        });
    }

    const double cpu_start = process_cpu_seconds();
    const auto wall_start = std::chrono::steady_clock::now();
    for (auto &thread : threads)
        thread.join();
    const double wall_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - wall_start).count();
    const double cpu_seconds = process_cpu_seconds() - cpu_start;

    check(g_concurrent_runs.load() == 1, "the initializer runs once with concurrent callers");
    check(completed.load() == kThreads, "every caller returned (no lost wakeup)");

    printf("  info wait phase: %.3fs wall, %.3fs cpu (%.1f%%)\n", wall_seconds, cpu_seconds,
           wall_seconds > 0 ? (cpu_seconds / wall_seconds) * 100.0 : 0.0);
    // The yield() spin made the waiting threads burn a full core each.
    check(cpu_seconds < wall_seconds * 0.5,
          "the waiting threads sleep instead of spinning (cpu time stays low)");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
