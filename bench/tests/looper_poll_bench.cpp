// Linux baseline bench (T0.7): the looper poll.
//
// Measures the change made in T1.6b: the looper used to call poll() once per
// registered file descriptor, so every iteration of the game loop cost one
// syscall per descriptor.  All descriptors are now polled with a single poll()
// call, and the ready ones are dispatched in registration order.
//
// The game loop polls with a timeout of 0, so the syscall count is the whole
// cost: one call for eight descriptors against eight calls.
//
// Build & run: bench/tests/run-looper-poll-bench.sh

#include "looper_poll.h"

#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T0.7 Linux baseline: the looper poll\n");

    const int kDescriptors = 8;
    const int kRounds = 200000;

    // Descriptors that never become ready, which is the common case in the
    // menu: the poll() calls return without waking anything.
    std::vector<int> fds;
    for (int i = 0; i < kDescriptors; i++) {
        int pipeEnds[2];
        if (pipe(pipeEnds) != 0)
            return 1;
        fcntl(pipeEnds[0], F_SETFL, O_NONBLOCK);
        fds.push_back(pipeEnds[0]);
        pipeEnds[1] = pipeEnds[1];
    }

    std::vector<LooperEvent> events;
    for (int fd : fds)
        events.emplace_back(fd, 1, ALOOPER_EVENT_INPUT, nullptr, nullptr);
    std::vector<pollfd> scratch;
    int outFd = -1, outEvents = -1;
    void *outData = nullptr;

    auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; i++)
        looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    auto single = std::chrono::steady_clock::now() - begin;

    begin = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; i++)
        for (auto &&event : events) {
            pollfd f;
            f.fd = event.fd;
            f.events = event.events;
            if (poll(&f, 1, 0) > 0) {
            }
        }
    auto perDescriptor = std::chrono::steady_clock::now() - begin;

    double nsSingle = (double) std::chrono::duration_cast<std::chrono::nanoseconds>(single).count() / kRounds;
    double nsPerDescriptor =
        (double) std::chrono::duration_cast<std::chrono::nanoseconds>(perDescriptor).count() / kRounds;
    printf("  one poll() for %d descriptors: %7.1f ns per loop iteration (1 syscall)\n", kDescriptors,
           nsSingle);
    printf("  poll() per descriptor (before): %7.1f ns per loop iteration (%d syscalls)\n", nsPerDescriptor,
           kDescriptors);
    printf("  -> %.1fx less time per loop iteration, %d fewer syscalls\n", nsPerDescriptor / nsSingle,
           kDescriptors - 1);
    printf("(bench, not a test - the numbers are informational)\n");
    return 0;
}