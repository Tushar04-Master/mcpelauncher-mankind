// Verification for T1.6b (mcpelauncher-client: one poll() call for all fds).
//
// The looper used to call poll() once per registered file descriptor, which
// costs one syscall per descriptor per loop iteration.  The descriptors are
// now polled with a single poll() call.
//
// The test checks that the dispatching did not change:
//   * nothing ready -> ALOOPER_POLL_TIMEOUT,
//   * a ready descriptor with a callback -> the callback runs,
//   * a ready descriptor without a callback -> its ident is returned and
//     outFd/outEvents/outData are filled,
//   * the descriptors are dispatched in the order they were registered,
//   * a descriptor without a callback ends the dispatch, the callbacks of the
//     descriptors behind it are not called,
//   * the call never blocks.
//
// Build & run: bench/tests/run-looper-poll-test.sh

#include "../../mcpelauncher-client/src/looper_poll.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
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

std::vector<int> g_callbackOrder;

int recordingCallback(int fd, int events, void *data) {
    g_callbackOrder.push_back((int) (intptr_t) data);
    return 1;
}

// A pipe that is not ready for reading.
struct Pipe {
    int fds[2] = {-1, -1};

    Pipe() {
        if (pipe(fds) != 0) {
            perror("pipe");
        }
    }
    ~Pipe() {
        if (fds[0] >= 0)
            close(fds[0]);
        if (fds[1] >= 0)
            close(fds[1]);
    }

    void makeReady() {
        char c = 'x';
        if (write(fds[1], &c, 1) != 1)
            perror("write");
    }
};

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T1.6b looper poll tests\n");

    std::vector<LooperEvent> events;
    std::vector<pollfd> scratch;

    // --- nothing registered -------------------------------------------------
    int outFd = -1, outEvents = -1;
    void *outData = nullptr;
    int result = looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(result == ALOOPER_POLL_TIMEOUT, "no descriptors -> ALOOPER_POLL_TIMEOUT");

    // --- a descriptor that is not ready -------------------------------------
    Pipe idle;
    events.emplace_back(idle.fds[0], 7, ALOOPER_EVENT_INPUT, (void *) 1, nullptr);
    result = looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(result == ALOOPER_POLL_TIMEOUT, "a descriptor without data -> ALOOPER_POLL_TIMEOUT");
    check(outFd == -1 && outEvents == -1 && outData == nullptr,
          "nothing is reported when no descriptor is ready");

    // --- a ready descriptor with a callback ---------------------------------
    g_callbackOrder.clear();
    Pipe ready;
    ready.makeReady();
    events.clear();
    events.emplace_back(ready.fds[0], 11, ALOOPER_EVENT_INPUT, (void *) 42, recordingCallback);
    result = looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(result == ALOOPER_POLL_CALLBACK, "a ready descriptor with a callback -> ALOOPER_POLL_CALLBACK");
    check(g_callbackOrder.size() == 1 && g_callbackOrder[0] == 42, "the callback was called with its data");

    // --- a ready descriptor without a callback ------------------------------
    events.clear();
    events.emplace_back(ready.fds[0], 13, ALOOPER_EVENT_INPUT, (void *) 43, nullptr);
    result = looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(result == 13, "a ready descriptor without a callback -> its ident is returned");
    check(outFd == ready.fds[0], "outFd is the descriptor");
    check(outEvents != 0, "outEvents holds the poll events");
    check(outData == (void *) 43, "outData holds the data of the descriptor");

    // --- the order of the dispatching ---------------------------------------
    g_callbackOrder.clear();
    Pipe ready2;
    ready2.makeReady();
    events.clear();
    events.emplace_back(ready.fds[0], 21, ALOOPER_EVENT_INPUT, (void *) 1, recordingCallback);
    events.emplace_back(ready2.fds[0], 22, ALOOPER_EVENT_INPUT, (void *) 2, recordingCallback);
    events.emplace_back(ready.fds[0], 23, ALOOPER_EVENT_INPUT, (void *) 3, nullptr);
    result = looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(result == 23, "the first descriptor without a callback ends the dispatch");
    check(g_callbackOrder.size() == 2 && g_callbackOrder[0] == 1 && g_callbackOrder[1] == 2,
          "the callbacks ran in the order the descriptors were registered");
    check(outData == (void *) 3, "the data of the descriptor without a callback is reported");

    // --- a descriptor without a callback hides the ones behind it -----------
    g_callbackOrder.clear();
    events.clear();
    events.emplace_back(ready.fds[0], 31, ALOOPER_EVENT_INPUT, (void *) 4, nullptr);
    events.emplace_back(ready2.fds[0], 32, ALOOPER_EVENT_INPUT, (void *) 5, recordingCallback);
    result = looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(result == 31, "the descriptor without a callback is returned");
    check(g_callbackOrder.empty(), "the callback behind it was not called");

    // --- the call does not block --------------------------------------------
    events.clear();
    events.emplace_back(idle.fds[0], 41, ALOOPER_EVENT_INPUT, (void *) 6, recordingCallback);
    auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; i++)
        looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    check(elapsed < 1.0, "1000 polls of a descriptor without data do not block");

    // --- the scratch buffer is reused ---------------------------------------
    size_t capacity = scratch.capacity();
    looperPollAll(events, scratch, &outFd, &outEvents, &outData);
    check(scratch.capacity() == capacity, "the pollfd buffer is reused between the calls");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
