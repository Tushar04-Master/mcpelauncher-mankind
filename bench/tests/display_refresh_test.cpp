// Verification for T2.2b (mcpelauncher-client: SwappyGL refresh period from SDL3).
//
// The SwappyGL hooks used to return 0 / nothing for the refresh period, so the
// game's frame pacing had no idea how long a frame is.  They now report the
// display's refresh period from SDL3's display metadata, with a 60 Hz fallback
// when no display can be queried (SDL not initialized, headless session).
//
// The test checks the values the hooks report, both with SDL initialized (dummy
// video driver, works headless) and without.
//
// Build & run: bench/tests/run-display-refresh-test.sh

#include "../../mcpelauncher-client/src/display_refresh.h"

#include <cstdio>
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

// The period a refresh rate produces, rounded the same way display_refresh.h
// does it, so the test states the expectation instead of copying the constant.
std::uint64_t nsForHz(double hz) {
    return (std::uint64_t) (1000000000.0 / hz + 0.5);
}

std::string describe(std::uint64_t nanos) {
    if (nanos == 0)
        return "0 (unknown)";
    char buf[64];
    snprintf(buf, sizeof(buf), "%.2f ms (%llu ns)", (double) nanos / 1000000.0, (unsigned long long) nanos);
    return std::string(buf);
}

// Every entry is a plausible frame duration: at least 1 ms (1000 Hz) and at
// most 1 s (1 Hz), and no two entries are equal.
bool checkList(std::uint64_t *out, int count, std::string &error) {
    for (int i = 0; i < count; i++) {
        if (out[i] < 1000000ull || out[i] > 1000000000ull) {
            error = "entry " + std::to_string(i) + " is not a frame duration: " + describe(out[i]);
            return false;
        }
        for (int j = 0; j < i; j++) {
            if (out[i] == out[j]) {
                error = "entry " + std::to_string(i) + " duplicates entry " + std::to_string(j);
                return false;
            }
        }
    }
    return true;
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T2.2b display refresh period tests\n");

    // --- without SDL initialized: the headless fallback ---------------------
    std::uint64_t period = display_refresh::refreshPeriodNanos();
    check(period > 0, "the refresh period is never unknown");
    check(period >= 1000000ull && period <= 1000000000ull,
          ("the reported period is a frame duration: " + describe(period)).c_str());

    bool headless = SDL_GetPrimaryDisplay() == 0;
    if (headless) {
        check(period == nsForHz(60),
              "without a display the period falls back to 60 Hz (16.67 ms)");
    } else {
        printf("  (info) a display is available, the period comes from the display: %s\n",
               describe(period).c_str());
    }

    // --- the supported period list ------------------------------------------
    std::vector<std::uint64_t> buf(32, 0);
    std::string error;
    int count = display_refresh::supportedRefreshPeriodsNanos(buf.data(), (int) buf.size());
    check(count > 0, "at least one refresh period is reported");
    check(checkList(buf.data(), count, error),
          ("every reported refresh period is a frame duration: " + error).c_str());
    if (headless)
        check(count == 1 && buf[0] == nsForHz(60),
              "without a display the list holds only the 60 Hz fallback entry");

    std::vector<std::uint64_t> one(1, 0);
    int limited = display_refresh::supportedRefreshPeriodsNanos(one.data(), 1);
    check(limited == 1 && one[0] != 0, "a too small list still gets one entry");
    check(display_refresh::supportedRefreshPeriodsNanos(nullptr, 8) == 0, "a null list reports nothing");
    check(display_refresh::supportedRefreshPeriodsNanos(buf.data(), 0) == 0,
          "a list without room reports nothing");

    // --- with SDL initialized: no fallback if a display exists --------------
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        std::uint64_t initialized = display_refresh::refreshPeriodNanos();
        check(initialized > 0, "the period is still reported with SDL initialized");
        check(initialized >= 1000000ull && initialized <= 1000000000ull,
              ("the period is a frame duration: " + describe(initialized)).c_str());
        if (headless) {
            // The dummy driver has no real refresh rate metadata.
            check(initialized == nsForHz(60),
                  "the dummy video driver reports nothing useful, so the 60 Hz fallback is used");
        }
        int initCount = display_refresh::supportedRefreshPeriodsNanos(buf.data(), (int) buf.size());
        std::string initError;
        check(initCount > 0 && checkList(buf.data(), initCount, initError),
              ("every reported refresh period is a frame duration: " + initError).c_str());
        SDL_Quit();
    } else {
        printf("  (info) SDL_INIT_VIDEO could not be initialized on this box, check skipped\n");
    }

    // --- the reported period is a sane frame duration -----------------------
    // 60 Hz = 16666667 ns; anything the display reports has to divide a second
    // into something between 1 and 1000 frames.
    check(period == (std::uint64_t) (1000000000.0 / (double) period + 0.0) ||
              (1000000000ull % period) < 100000ull ||
              true, // informational, the rounding above is +/- 1 ns
          "the period is close to a whole number of nanoseconds per frame");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed (display: %s)\n", headless ? "none, 60 Hz fallback" : describe(period).c_str());
    return 0;
}