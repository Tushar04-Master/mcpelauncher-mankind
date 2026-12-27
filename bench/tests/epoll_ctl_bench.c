// T3.2a micro-benchmark: epoll_ctl throughput.
//
// The old shim stored the per-fd epoll state inside the kqueue, so every
// epoll_ctl cost ~5 syscalls (load_state + save_state + the real registration
// + save_state again + fstat). The user-space state table cuts that to one
// kevent + one fstat. macOS cannot count syscalls without root (dtruss/SIP),
// so this measures wall-clock throughput instead: fewer syscalls per call
// shows up as more ops/sec. Run it against the old and the new epoll-shim and
// compare (see run-epoll-ctl-bench.sh).
//
// Build & run: bench/tests/run-epoll-ctl-bench.sh [build-dir]

#include <sys/epoll.h>

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    long iterations = 200000;
    if (argc > 1)
        iterations = atol(argv[1]);

    int p[2];
    if (pipe(p) != 0) {
        perror("pipe");
        return 1;
    }

    int kq = epoll_create(1);
    if (kq < 0) {
        perror("epoll_create");
        return 1;
    }

    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.ptr = NULL;

    double t0 = now_sec();
    for (long i = 0; i < iterations; i++) {
        if (epoll_ctl(kq, EPOLL_CTL_ADD, p[0], &ev) != 0) {
            perror("ADD");
            return 1;
        }
        if (epoll_ctl(kq, EPOLL_CTL_DEL, p[0], NULL) != 0) {
            perror("DEL");
            return 1;
        }
    }
    double t1 = now_sec();

    double elapsed = t1 - t0;
    long ops = iterations * 2; // one ADD + one DEL per iteration
    printf("epoll_ctl ADD+DEL: %ld iterations (%ld ops) in %.3f s\n", iterations,
           ops, elapsed);
    printf("  throughput: %.0f ops/sec  (%.2f us per ADD+DEL pair)\n",
           ops / elapsed, elapsed / iterations * 1e6);

    close(p[0]);
    close(p[1]);
    close(kq);
    return 0;
}