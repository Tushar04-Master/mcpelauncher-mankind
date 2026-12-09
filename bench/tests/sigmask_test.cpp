// Verification for T1.7a (libc-shim: pthread_sigmask + bionic sigset helpers).
//
// The test drives the shim through its public entry point
// (shim::get_shimmed_symbols), i.e. exactly the path the game uses to resolve
// its libc symbols, and mirrors the "last registration wins" behaviour of
// MinecraftUtils::getLibCSymbols.
//
// Build & run: bench/tests/run-sigmask-test.sh

#include <libc_shim.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include <pthread.h>
#include <signal.h>

namespace {

// bionic's sigset_t: 1024 bits in unsigned long words, signal N in bit N-1.
constexpr size_t kSigsetBits = 1024;
constexpr size_t kWordBits = sizeof(unsigned long) * 8;
constexpr size_t kSigsetSize = kSigsetBits / kWordBits * sizeof(unsigned long);
static_assert(kSigsetSize == 128, "bionic's sigset_t is expected to be 128 bytes");

// Signal numbers as used by bionic (asm-generic/signal.h).
constexpr int kSigInt = 2;
constexpr int kSigSegv = 11;
constexpr int kSigUsr1 = 10;

int g_failures = 0;

void check(bool condition, const char *what) {
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        g_failures++;
    }
}

using SigsetPtr = unsigned char *;

int (*fn_sigemptyset)(void *);
int (*fn_sigfillset)(void *);
int (*fn_sigaddset)(void *, int);
int (*fn_sigdelset)(void *, int);
int (*fn_sigismember)(const void *, int);
int (*fn_pthread_sigmask)(int, const void *, void *);
int (*fn_sigprocmask)(int, const void *, void *);

void load_symbols() {
    std::map<std::string, void *> symbols;
    // Same as MinecraftUtils::getLibCSymbols: later registrations overwrite.
    for (auto const &symbol : shim::get_shimmed_symbols())
        symbols[symbol.name] = symbol.value;

    auto get = [&](const char *name) -> void * {
        auto it = symbols.find(name);
        if (it == symbols.end()) {
            printf("  FAIL symbol %s is not registered\n", name);
            g_failures++;
            return nullptr;
        }
        return it->second;
    };

    fn_sigemptyset = (int (*)(void *)) get("sigemptyset");
    fn_sigfillset = (int (*)(void *)) get("sigfillset");
    fn_sigaddset = (int (*)(void *, int)) get("sigaddset");
    fn_sigdelset = (int (*)(void *, int)) get("sigdelset");
    fn_sigismember = (int (*)(const void *, int)) get("sigismember");
    fn_pthread_sigmask = (int (*)(int, const void *, void *)) get("pthread_sigmask");
    fn_sigprocmask = (int (*)(int, const void *, void *)) get("sigprocmask");
}

} // namespace

int main() {
    printf("T1.7a pthread_sigmask / bionic sigset tests\n");
    load_symbols();
    if (!fn_pthread_sigmask || !fn_sigemptyset || !fn_sigaddset || !fn_sigismember ||
        !fn_sigdelset || !fn_sigfillset || !fn_sigprocmask)
        return 1;

    // --- the sigset helpers operate on bionic's layout ---------------------
    unsigned char set[kSigsetSize];
    unsigned char oldset[kSigsetSize];

    check(fn_sigemptyset(set) == 0, "sigemptyset succeeds");
    check(fn_sigismember(set, kSigInt) == 0, "empty set does not contain SIGINT");

    check(fn_sigaddset(set, kSigInt) == 0, "sigaddset(SIGINT) succeeds");
    check(fn_sigismember(set, kSigInt) == 1, "set contains SIGINT after sigaddset");
    // signal N lives in bit N-1 of the first word
    check(((unsigned long *) set)[0] == (1ul << (kSigInt - 1)),
          "SIGINT is stored in bit (N-1) of the first word");

    check(fn_sigdelset(set, kSigInt) == 0, "sigdelset(SIGINT) succeeds");
    check(fn_sigismember(set, kSigInt) == 0, "set no longer contains SIGINT");

    check(fn_sigaddset(set, 0) == EINVAL, "sigaddset rejects signal 0");
    check(fn_sigaddset(set, -1) == EINVAL, "sigaddset rejects negative signals");
    check(fn_sigismember(set, 0) == -1, "sigismember rejects signal 0");

    check(fn_sigfillset(set) == 0, "sigfillset succeeds");
    bool all_set = true;
    for (size_t i = 0; i < kSigsetSize; i++)
        all_set = all_set && set[i] == 0xff;
    check(all_set, "sigfillset sets every bit");

    // --- pthread_sigmask blocks and restores the mask ----------------------
    ::sigset_t host_mask;
    ::pthread_sigmask(SIG_BLOCK, nullptr, &host_mask);
    const bool host_had_sigint = ::sigismember(&host_mask, SIGINT) == 1;

    check(fn_sigemptyset(set) == 0, "sigemptyset succeeds (2)");
    check(fn_sigaddset(set, kSigInt) == 0, "sigaddset(SIGINT) succeeds (2)");

    check(fn_pthread_sigmask(SIG_BLOCK, set, oldset) == 0, "pthread_sigmask(SIG_BLOCK) succeeds");
    ::sigset_t after;
    ::pthread_sigmask(SIG_BLOCK, nullptr, &after);
    check(::sigismember(&after, SIGINT) == 1, "SIGINT is blocked on the host");
    check(fn_sigismember(oldset, kSigInt) == (host_had_sigint ? 1 : 0),
          "the old mask is reported back in bionic format");

    // restore the previous mask
    check(fn_pthread_sigmask(SIG_SETMASK, oldset, nullptr) == 0, "pthread_sigmask(SIG_SETMASK) restores");
    ::sigset_t restored;
    ::pthread_sigmask(SIG_BLOCK, nullptr, &restored);
    check(::sigismember(&restored, SIGINT) == (host_had_sigint ? 1 : 0),
          "the original mask is restored");

    // --- a null set must not change the mask ------------------------------
    check(fn_pthread_sigmask(SIG_SETMASK, nullptr, nullptr) == 0,
          "pthread_sigmask with a null set succeeds");
    ::sigset_t after_null;
    ::pthread_sigmask(SIG_BLOCK, nullptr, &after_null);
    check(::sigismember(&after_null, SIGINT) == (host_had_sigint ? 1 : 0),
          "a null set leaves the mask unchanged");

    // --- synchronous fault signals are never blocked -----------------------
    check(fn_sigemptyset(set) == 0, "sigemptyset succeeds (3)");
    check(fn_sigaddset(set, kSigSegv) == 0, "sigaddset(SIGSEGV) succeeds");
    check(fn_sigaddset(set, kSigUsr1) == 0, "sigaddset(SIGUSR1) succeeds");
    check(fn_pthread_sigmask(SIG_BLOCK, set, nullptr) == 0, "pthread_sigmask(SIG_BLOCK) with SIGSEGV succeeds");
    ::sigset_t with_segv;
    ::pthread_sigmask(SIG_BLOCK, nullptr, &with_segv);
    check(::sigismember(&with_segv, SIGSEGV) == 0, "SIGSEGV is not blocked");
    check(::sigismember(&with_segv, SIGUSR1) == 1, "SIGUSR1 is blocked");
    // undo
    check(fn_pthread_sigmask(SIG_SETMASK, oldset, nullptr) == 0, "mask restored after the SIGSEGV test");

    // --- invalid arguments -------------------------------------------------
    check(fn_pthread_sigmask(42, set, nullptr) == EINVAL, "pthread_sigmask rejects an invalid how");
    check(fn_pthread_sigmask(SIG_BLOCK, set, nullptr) == 0, "pthread_sigmask(SIG_BLOCK) still works");
    check(fn_sigprocmask(SIG_BLOCK, set, nullptr) == 0, "sigprocmask(SIG_BLOCK) succeeds");
    check(fn_pthread_sigmask(SIG_SETMASK, oldset, nullptr) == 0, "mask restored at the end");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
