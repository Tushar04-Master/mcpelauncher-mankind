// Verification for T1.6c (mcpelauncher-client: adaptive sleep instead of a
// 1ns spin in the SDL3 audio path).
//
// The audio device used to wait for the SDL3 audio stream with
//
//     while (SDL_GetAudioStreamQueued(s) > maxBufferLen)
//         std::this_thread::sleep_for(std::chrono::nanoseconds(1));
//
// A 1ns sleep is shorter than the wakeup of the scheduler, so the thread
// woke up again and again as fast as it could - the wait was a hot loop.
//
// The wait now computes how long the device needs to drain the queue and
// sleeps for exactly that time.  The test checks that the drain time is
// computed correctly and that the wait really sleeps instead of spinning.
//
// Build & run: bench/tests/run-sdl3audio-wait-test.sh

#include "../../mcpelauncher-client/src/jni/sdl3audio_wait.h"

#include <chrono>
#include <cstdio>
#include <thread>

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

// A queue that drains like a real audio device: `bytesPerSecond` bytes per
// second are removed from the queue.
class DrainingQueue {
public:
    DrainingQueue(int queuedBytes, int bytesPerSecond)
        : queuedBytes(queuedBytes), bytesPerSecond(bytesPerSecond), start(std::chrono::steady_clock::now()) {}

    int size() {
        calls++;
        auto elapsed = std::chrono::steady_clock::now() - start;
        int64_t drained = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count() *
                          bytesPerSecond / 1000000;
        int64_t left = (int64_t) queuedBytes - drained;
        return (int) (left > 0 ? left : 0);
    }

    int calls = 0;

private:
    int queuedBytes;
    int bytesPerSecond;
    std::chrono::steady_clock::time_point start;
};

// A queue that never shrinks, used to check the backoff of a stuck device.
class StuckQueue {
public:
    explicit StuckQueue(int queuedBytes) : queuedBytes(queuedBytes) {}

    int size() {
        calls++;
        // The device recovers after a while, so that the test can finish.
        if (calls > 20)
            return 0;
        return queuedBytes;
    }

    int calls = 0;

private:
    int queuedBytes;
};

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T1.6c audio queue wait tests\n");

    // --- the drain time ------------------------------------------------------
    check(audio::audioQueueDrainTime(1000, 2000, 192000) == std::chrono::microseconds(0),
          "a queue below the limit does not need any time");
    check(audio::audioQueueDrainTime(2000, 2000, 192000) == std::chrono::microseconds(0),
          "a queue at the limit does not need any time");
    check(audio::audioQueueDrainTime(2000, 2000, 0) == std::chrono::microseconds(0),
          "an unknown speed does not need any time");
    // 192000 bytes/s = 192 bytes/ms, 19200 bytes above the limit -> 100 ms.
    check(audio::audioQueueDrainTime(39200, 20000, 192000) == std::chrono::microseconds(100000),
          "the drain time of the excess is computed from the sample rate");
    check(audio::audioQueueDrainTime(20000 + 9600, 20000, 192000) == std::chrono::microseconds(50000),
          "half of the excess takes half of the time");

    // --- a queue below the limit returns immediately -------------------------
    {
        DrainingQueue queue(1000, 192000);
        auto begin = std::chrono::steady_clock::now();
        audio::waitForAudioQueue([&]() { return queue.size(); }, 2000, 192000);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        check(elapsed < std::chrono::milliseconds(5), "a queue below the limit returns immediately");
        check(queue.calls == 1, "the queue is only read once when it is below the limit");
    }

    // --- the wait sleeps instead of spinning ---------------------------------
    {
        // 100 ms of audio above the limit.
        DrainingQueue queue(20000 + 19200, 192000);
        auto begin = std::chrono::steady_clock::now();
        audio::waitForAudioQueue([&]() { return queue.size(); }, 20000, 192000);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        double ms = std::chrono::duration<double, std::milli>(elapsed).count();
        check(ms >= 90.0, ("the wait lasted about as long as the drain (" +
                           std::to_string((int) ms) + " ms)")
                              .c_str());
        check(ms < 1000.0, "the wait does not take much longer than the drain");
        // A spin would read the queue thousands of times per millisecond.
        check(queue.calls < 100, ("the queue is not polled in a hot loop (" +
                                  std::to_string(queue.calls) + " reads)")
                                     .c_str());
    }

    // --- a stuck device backs off --------------------------------------------
    {
        StuckQueue queue(40000);
        auto begin = std::chrono::steady_clock::now();
        audio::waitForAudioQueue([&]() { return queue.size(); }, 20000, 192000);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        double ms = std::chrono::duration<double, std::milli>(elapsed).count();
        // The device never drains, the backoff grows to 5 ms, so the 20 reads
        // take at most a few milliseconds.
        check(queue.calls <= 21, "the stuck queue is read only a few times");
        check(ms < 500.0, ("a stuck device does not keep the thread busy (" +
                           std::to_string((int) ms) + " ms)")
                              .c_str());
    }

    // --- a device that drains slower than the nominal rate ------------------
    {
        // The device only delivers a quarter of the nominal speed, so the
        // estimated drain time is too short.  The wait has to notice that and
        // continue, but it must not read the queue in a hot loop.
        DrainingQueue queue(20000 + 1000, 48000);
        auto begin = std::chrono::steady_clock::now();
        audio::waitForAudioQueue([&]() { return queue.size(); }, 20000, 192000);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        double ms = std::chrono::duration<double, std::milli>(elapsed).count();
        // The real drain of 1000 bytes at 48000 bytes/s takes ~21 ms.
        check(ms >= 15.0, ("the wait lasted about as long as the real drain (" +
                           std::to_string((int) ms) + " ms)")
                              .c_str());
        check(ms < 1000.0, "the wait of a slow device does not take too long");
        check(queue.calls < 100, ("a slow device is not polled in a hot loop (" +
                                  std::to_string(queue.calls) + " reads)")
                                     .c_str());
    }

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
