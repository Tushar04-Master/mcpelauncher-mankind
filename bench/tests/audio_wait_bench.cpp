// Linux baseline bench (T0.7): the SDL3 audio queue wait.
//
// Measures the change made in T1.6c: the FMOD audio device used to wait for the
// SDL3 audio stream with sleep_for(1ns), which is shorter than the scheduler's
// wakeup latency, so the thread woke up as fast as it could - a hot loop.  It
// now sleeps for exactly the time the device needs to drain the queue.
//
// Both variants wait on the same queue, which drains like a 48 kHz stereo device
// (100 ms of audio above the limit), so the wall time is comparable and the CPU
// time is the number that matters.
//
// Build & run: bench/tests/run-audio-wait-bench.sh

#include "../../mcpelauncher-client/src/jni/sdl3audio_wait.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <thread>

namespace {

double cpuSeconds() {
    timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (double) ts.tv_sec + (double) ts.tv_nsec / 1e9;
}

// The queue drains like a device at 192000 bytes/s (48 kHz stereo S16LE).
struct Queue {
    int queued;
    int maxBufferLen;
    int bytesPerSecond;
    std::chrono::steady_clock::time_point start;
    int size() {
        auto elapsed = std::chrono::steady_clock::now() - start;
        long long drained = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count() *
                            bytesPerSecond / 1000000;
        long long left = (long long) queued - drained;
        return (int) (left > 0 ? left : 0);
    }
};

// The wait before T1.6c: a 1ns sleep, which does not yield the CPU.
void spinWait(Queue &queue) {
    while (queue.size() > queue.maxBufferLen)
        std::this_thread::sleep_for(std::chrono::nanoseconds(1));
}

}  // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T0.7 Linux baseline: the SDL3 audio queue wait\n");

    const int maxBufferLen = 20000;              // the FMOD buffer size in bytes
    const int bytesPerSecond = 192000;           // 48 kHz * 2 channels * 2 bytes
    const int excess = 19200;                    // 100 ms of audio above the limit

    struct Result {
        double wallMs;
        double cpuMs;
    };

    // --- the old spin -------------------------------------------------------
    auto spin = [&] {
        Queue queue{maxBufferLen + excess, maxBufferLen, bytesPerSecond,
                    std::chrono::steady_clock::now()};
        double cpuBegin = cpuSeconds();
        auto begin = std::chrono::steady_clock::now();
        spinWait(queue);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        double cpu = cpuSeconds() - cpuBegin;
        return Result{std::chrono::duration<double, std::milli>(elapsed).count(), cpu * 1000};
    }();
    printf("  spin (T1.6c before):  wall %7.1f ms   cpu %7.1f ms   (%.0f%% of one core)\n", spin.wallMs,
           spin.cpuMs, spin.cpuMs / spin.wallMs * 100);

    // --- the adaptive wait --------------------------------------------------
    auto adaptive = [&] {
        Queue queue{maxBufferLen + excess, maxBufferLen, bytesPerSecond,
                    std::chrono::steady_clock::now()};
        double cpuBegin = cpuSeconds();
        auto begin = std::chrono::steady_clock::now();
        audio::waitForAudioQueue([&queue]() { return queue.size(); }, queue.maxBufferLen,
                                 queue.bytesPerSecond);
        auto elapsed = std::chrono::steady_clock::now() - begin;
        double cpu = cpuSeconds() - cpuBegin;
        return Result{std::chrono::duration<double, std::milli>(elapsed).count(), cpu * 1000};
    }();
    printf("  adaptive (T1.6c now): wall %7.1f ms   cpu %7.1f ms   (%.0f%% of one core)\n",
           adaptive.wallMs, adaptive.cpuMs, adaptive.cpuMs / adaptive.wallMs * 100);

    printf("  -> the wait costs %.0fx less CPU for the same wall time\n",
           spin.cpuMs / (adaptive.cpuMs > 0 ? adaptive.cpuMs : 0.001));
    printf("(bench, not a test - the numbers are informational)\n");
    return 0;
}