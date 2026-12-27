// Verification for T2.2c (mcpelauncher-client: lock-free zero-mod eglSwapBuffers).
//
// eglSwapBuffers took swapBuffersCallbacksLock with try_lock on every single
// swap of every frame, even when no mod had registered a callback at all - the
// normal case.  The "at least one callback exists" flag now gates the lock: the
// zero-mod path only reads an atomic bool.
//
// The dispatch itself lives in fake_egl.h so that it can be tested without a
// window, an EGL display or the game.  The test drives the very template that
// eglSwapBuffers uses, with a mutex that counts its lock attempts.
//
// Build & run: bench/tests/run-swap-callbacks-test.sh

#include "../../mcpelauncher-client/src/fake_egl.h"

#include <atomic>
#include <cstdio>
#include <string>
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

// A std::mutex-like lock that counts how often it was used, so the test can
// prove that the zero-mod path does not even touch the lock.
class CountingMutex {
public:
    bool try_lock() {
        tryLockCalls++;
        if (locked)
            return false;
        locked = true;
        return true;
    }
    void unlock() {
        unlockCalls++;
        locked = false;
    }

    int tryLockCalls = 0;
    int unlockCalls = 0;

private:
    bool locked = false;
};

std::vector<int> g_called;

void swapCallback(void *user, EGLDisplay display, EGLSurface surface) {
    g_called.push_back((int) (intptr_t) user);
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T2.2c eglSwapBuffers callback dispatch tests\n");

    using fake_egl::dispatchSwapBuffersCallbacks;
    std::vector<FakeEGL::SwapBuffersCallback> callbacks;
    CountingMutex lock;
    std::atomic<bool> registered{false};

    // --- no mod registered a hook: the lock is not touched at all -----------
    g_called.clear();
    lock.tryLockCalls = 0;
    lock.unlockCalls = 0;
    bool dispatched = dispatchSwapBuffersCallbacks(callbacks, lock, registered, (EGLDisplay) 1,
                                                   (EGLSurface) 2);
    check(!dispatched, "nothing is dispatched when no callback is registered");
    check(g_called.empty(), "no callback is called when no callback is registered");
    check(lock.tryLockCalls == 0, "the lock is not even tried when no callback is registered");
    check(lock.unlockCalls == 0, "the lock is not unlocked when no callback is registered");

    // A stale vector with the flag cleared still dispatches nothing.
    callbacks.push_back(FakeEGL::SwapBuffersCallback{(void *) 1, swapCallback});
    dispatched = dispatchSwapBuffersCallbacks(callbacks, lock, registered, (EGLDisplay) 1,
                                            (EGLSurface) 2);
    check(!dispatched && g_called.empty() && lock.tryLockCalls == 0,
          "the flag alone decides: a stale vector is not read while the flag is clear");

    // --- registration: vector first, flag afterwards ------------------------
    // This is what FakeEGL::addSwapBuffersCallback does.
    callbacks.push_back(FakeEGL::SwapBuffersCallback{(void *) 2, swapCallback});
    registered.store(true, std::memory_order_release);

    g_called.clear();
    lock.tryLockCalls = 0;
    lock.unlockCalls = 0;
    dispatched = dispatchSwapBuffersCallbacks(callbacks, lock, registered, (EGLDisplay) 1,
                                            (EGLSurface) 2);
    check(dispatched, "something is dispatched once a callback is registered");
    check(g_called.size() == 2 && g_called[0] == 1 && g_called[1] == 2,
          "the registered callbacks are called in registration order");
    check(lock.tryLockCalls == 1 && lock.unlockCalls == 1,
          "the lock is taken exactly once and released");

    // --- the lock is held by another thread: skipped like before -------------
    lock.try_lock(); // pretend a registration is in progress
    lock.tryLockCalls = 0;
    g_called.clear();
    dispatched = dispatchSwapBuffersCallbacks(callbacks, lock, registered, (EGLDisplay) 1,
                                            (EGLSurface) 2);
    check(!dispatched, "nothing is dispatched while another thread holds the lock");
    check(g_called.empty(), "no callback runs while another thread holds the lock");
    check(lock.tryLockCalls == 1, "the lock is tried once while another thread holds it");
    lock.unlock();

    // --- after the lock is free again the callbacks run again ----------------
    g_called.clear();
    dispatched = dispatchSwapBuffersCallbacks(callbacks, lock, registered, (EGLDisplay) 1,
                                            (EGLSurface) 2);
    check(dispatched && g_called.size() == 2, "the callbacks run again after the lock is free");

    // --- the flag is never cleared: a later registration is always seen ------
    callbacks.push_back(FakeEGL::SwapBuffersCallback{(void *) 3, swapCallback});
    registered.store(true, std::memory_order_release);
    g_called.clear();
    dispatched = dispatchSwapBuffersCallbacks(callbacks, lock, registered, (EGLDisplay) 1,
                                            (EGLSurface) 2);
    check(dispatched && g_called.size() == 3 && g_called[2] == 3,
          "a callback registered later is dispatched as well");

    // --- the zero-mod path stays free for the whole run ----------------------
    lock.tryLockCalls = 0;
    lock.unlockCalls = 0;
    for (int i = 0; i < 1000; i++) {
        std::atomic<bool> none{false};
        dispatchSwapBuffersCallbacks(callbacks, lock, none, (EGLDisplay) 1, (EGLSurface) 2);
    }
    check(lock.tryLockCalls == 0 && lock.unlockCalls == 0,
          "1000 dispatches without a registered callback never touch the lock");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}