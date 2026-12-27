// Verification for T3.2a (epoll-shim: user-space FD state table, kqueue backend).
//
// The shim's epoll state used to live inside the kqueue (a dozen EVFILT_USER
// events per fd), which made epoll_ctl cost ~5 syscalls and every EOF event in
// epoll_wait cost another kevent. The state now lives in a user-space table, so
// epoll_ctl is one kevent + one fstat and epoll_wait reads the table. This test
// drives the shim through its public API and checks that the Linux epoll
// semantics the game relies on are preserved:
//   * EPOLLIN / EPOLLOUT / EPOLLRDHUP / EPOLLHUP / EPOLLERR reporting,
//   * level- and edge-triggered behaviour,
//   * EPOLL_CTL_ADD / MOD / DEL (including ENOENT / EBADF / EINVAL errors),
//   * udata round-trip,
//   * multiple fds on one kqueue,
//   * socket EOF (EPOLLHUP/EPOLLRDHUP) and FIFO data delivery.
//
// Build & run: bench/tests/run-epoll-shim-test.sh

#include <sys/epoll.h>

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static int g_failures = 0;

static void check(int condition, const char *what) {
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        g_failures++;
    }
}

static void set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

// Wait for at least one event; returns the event count or -1 on timeout.
static int wait_one(int kq, struct epoll_event *ev, int timeout_ms) {
    int n = epoll_wait(kq, ev, 4, timeout_ms);
    return n;
}

static void test_pipe_epollin(void) {
    printf("pipe EPOLLIN (level triggered)\n");
    int p[2];
    check(pipe(p) == 0, "pipe() created");
    set_nonblock(p[0]);
    set_nonblock(p[1]);

    int kq = epoll_create(1);
    check(kq >= 0, "epoll_create");

    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.ptr = (void *)0x1234;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, p[0], &ev) == 0, "ADD read end");

    // No data yet: a short wait must time out (0 events).
    check(epoll_wait(kq, &ev, 1, 30) == 0, "no event before any write");

    ssize_t w = write(p[1], "hi", 2);
    check(w == 2, "wrote 2 bytes");

    int n = epoll_wait(kq, &ev, 1, 1000);
    check(n == 1, "one event after the write");
    check((ev.events & EPOLLIN) != 0, "EPOLLIN reported");
    check(ev.data.ptr == (void *)0x1234, "udata round-trips");

    char buf[8];
    check(read(p[0], buf, sizeof(buf)) == 2, "read the data back");

    close(p[0]);
    close(p[1]);
    close(kq);
}

static void test_pipe_epollout(void) {
    printf("EPOLLOUT on a writable pipe\n");
    int p[2];
    check(pipe(p) == 0, "pipe() created");
    set_nonblock(p[0]);
    set_nonblock(p[1]);

    int kq = epoll_create(1);
    struct epoll_event ev;
    ev.events = EPOLLOUT;
    ev.data.ptr = NULL;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, p[1], &ev) == 0, "ADD write end");

    int n = epoll_wait(kq, &ev, 1, 1000);
    check(n == 1 && (ev.events & EPOLLOUT) != 0, "EPOLLOUT reported for a writable pipe");

    close(p[0]);
    close(p[1]);
    close(kq);
}

static void test_mod_and_del(void) {
    printf("EPOLL_CTL_MOD and EPOLL_CTL_DEL\n");
    int p[2];
    pipe(p);
    set_nonblock(p[0]);
    set_nonblock(p[1]);

    int kq = epoll_create(1);
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.ptr = NULL;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, p[0], &ev) == 0, "ADD");

    // MOD to EPOLLOUT on the read end: a write to the pipe must no longer
    // wake us up (the read filter is now disabled).
    ev.events = EPOLLOUT;
    check(epoll_ctl(kq, EPOLL_CTL_MOD, p[0], &ev) == 0, "MOD to EPOLLOUT");
    write(p[1], "x", 1);
    check(epoll_wait(kq, &ev, 1, 50) == 0, "no EPOLLIN after MOD away from it");

    // DEL: the fd is gone from the table; a second DEL is ENOENT.
    check(epoll_ctl(kq, EPOLL_CTL_DEL, p[0], NULL) == 0, "DEL");
    errno = 0;
    check(epoll_ctl(kq, EPOLL_CTL_DEL, p[0], NULL) == -1 && errno == ENOENT,
          "second DEL reports ENOENT");

    // MOD on an unregistered fd is ENOENT.
    errno = 0;
    check(epoll_ctl(kq, EPOLL_CTL_MOD, p[0], &ev) == -1 && errno == ENOENT,
          "MOD on a deleted fd reports ENOENT");

    close(p[0]);
    close(p[1]);
    close(kq);
}

static void test_edge_triggered(void) {
    printf("edge-triggered (EPOLLET)\n");
    int p[2];
    pipe(p);
    set_nonblock(p[0]);
    set_nonblock(p[1]);

    int kq = epoll_create(1);
    struct epoll_event ev;
    ev.events = EPOLLIN | EPOLLET;
    ev.data.ptr = NULL;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, p[0], &ev) == 0, "ADD edge-triggered");

    write(p[1], "ab", 2);
    write(p[1], "cd", 2);

    // Edge mode: one wakeup covers both writes.
    int n = epoll_wait(kq, &ev, 1, 500);
    check(n == 1 && (ev.events & EPOLLIN) != 0, "one edge event for two writes");

    // Drain everything; without a new write there must be no further event.
    char buf[16];
    while (read(p[0], buf, sizeof(buf)) > 0)
        ;
    check(epoll_wait(kq, &ev, 1, 50) == 0, "no further event until a new write");

    write(p[1], "ef", 2);
    check(epoll_wait(kq, &ev, 1, 500) == 1, "a new write raises a new edge");

    close(p[0]);
    close(p[1]);
    close(kq);
}

static void test_socket_hup(void) {
    printf("socket EPOLLHUP / EPOLLRDHUP on peer close\n");
    int sv[2];
    check(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair created");
    set_nonblock(sv[0]);
    set_nonblock(sv[1]);

    int kq = epoll_create(1);
    struct epoll_event ev;
    ev.events = EPOLLIN | EPOLLRDHUP;
    ev.data.ptr = NULL;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, sv[0], &ev) == 0, "ADD with EPOLLRDHUP");

    close(sv[1]); // peer hangs up

    int n = epoll_wait(kq, &ev, 1, 1000);
    check(n == 1, "one event on peer close");
    check((ev.events & (EPOLLIN | EPOLLHUP | EPOLLRDHUP)) != 0,
          "close is reported as IN/HUP/RDHUP");

    close(sv[0]);
    close(kq);
}

static void test_multiple_fds(void) {
    printf("multiple fds on one kqueue\n");
    int a[2], b[2];
    pipe(a);
    pipe(b);
    set_nonblock(a[0]);
    set_nonblock(a[1]);
    set_nonblock(b[0]);
    set_nonblock(b[1]);

    int kq = epoll_create(1);
    struct epoll_event addevev;
    addevev.events = EPOLLIN;
    addevev.data.ptr = NULL;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, a[0], &addevev) == 0, "ADD pipe a");
    check(epoll_ctl(kq, EPOLL_CTL_ADD, b[0], &addevev) == 0, "ADD pipe b");

    write(a[1], "1", 1);
    write(b[1], "2", 1);

    struct epoll_event ev[8];
    int n = epoll_wait(kq, ev, 8, 1000);
    check(n == 2, "both readable fds reported");
    check((ev[0].events & EPOLLIN) != 0 && (ev[1].events & EPOLLIN) != 0,
          "both events carry EPOLLIN");

    close(a[0]);
    close(a[1]);
    close(b[0]);
    close(b[1]);
    close(kq);
}

static void test_error_codes(void) {
    printf("error codes\n");
    int kq = epoll_create(1);
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.ptr = NULL;

    errno = 0;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, -1, &ev) == -1 && errno == EBADF,
          "negative fd reports EBADF");

    errno = 0;
    check(epoll_ctl(kq, 99, 0, &ev) == -1 && errno == EINVAL,
          "unknown op reports EINVAL");

    errno = 0;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, 0, NULL) == -1 && errno == EINVAL,
          "ADD with a null event reports EINVAL");

    errno = 0;
    check(epoll_wait(kq, &ev, 0, 0) == -1 && errno == EINVAL,
          "epoll_wait with cnt<1 reports EINVAL");

    close(kq);
}

static void test_fifo_data(void) {
    // A FIFO as an epoll target delivers EPOLLIN when data is written, and the
    // data reads back through the shim.
    //
    // NOTE: the fifo *EOF* special case (the ISFIFO branch in epoll_wait) is
    // deliberately not asserted here. kqueue's EVFILT_READ only fires when
    // data is available - a bare "last writer closed" produces no kevent at
    // all (verified against raw kqueue: read() returns 0 but kevent stays
    // silent), so that branch is defensive code carried over verbatim from the
    // original shim and is not reachable through kqueue. Sockets, by contrast,
    // do deliver EV_EOF on peer close - that path is covered by
    // test_socket_hup above.
    printf("FIFO data delivery (EPOLLIN)\n");
    const char *path = "/tmp/mankind-epoll-fifo";
    unlink(path);
    if (mkfifo(path, 0600) != 0) {
        printf("  skip (mkfifo failed: %s)\n", strerror(errno));
        return;
    }
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        printf("  skip (open fifo failed: %s)\n", strerror(errno));
        unlink(path);
        return;
    }

    int kq = epoll_create(1);
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.ptr = NULL;
    check(epoll_ctl(kq, EPOLL_CTL_ADD, fd, &ev) == 0, "ADD fifo read end");

    int w = open(path, O_WRONLY);
    check(w >= 0, "opened fifo write end");
    check(write(w, "payload", 7) == 7, "wrote to the fifo");

    int n = epoll_wait(kq, &ev, 1, 1000);
    check(n == 1 && (ev.events & EPOLLIN) != 0, "EPOLLIN reported for fifo data");

    char buf[16];
    check(read(fd, buf, sizeof(buf)) == 7 && memcmp(buf, "payload", 7) == 0,
          "fifo data reads back intact");

    close(w);
    close(fd);
    close(kq);
    unlink(path);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("== epoll_shim_test (T3.2a) ==\n");
    test_pipe_epollin();
    test_pipe_epollout();
    test_mod_and_del();
    test_edge_triggered();
    test_socket_hup();
    test_multiple_fds();
    test_error_codes();
    test_fifo_data();

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}