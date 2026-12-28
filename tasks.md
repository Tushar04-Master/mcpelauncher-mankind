# tasks.md — Project MANKIND detailed task breakdown

Derived from `plan.md` in the repo root. All code references verified against the current tree
(Dec 2026). **Last status review: 2026-12-05 — T0 is complete; see `bench/baseline-2026-12-04.md`.
The dated 2026-12-03 report below is the historical review for later-phase open issues.**

**Latest update: 2026-12-27 — MAN Two's second wave (T2.2a/b/c, T2.3a-Linux, T3.1a/b/c, T3.2c,
T3.3a/c/d, X.1, T0.7) is merged into `man-one/wave0` (`0b4389c`), and MAN One then closed out
its side: T1.5b (macOS sync-payload slab pool), T1.1b+T1.1a (the game's allocations now go to
snmalloc through libc-shim allocator hooks — no global override, so the T1.1a crash class is
gone; verified with a `sample` + a 50 s canary run), T3.1a client part (the whole tree builds as
C++20), T2.3b (SDL3 is the default window system), T1.1c+T3.1c macOS half (gated `-mcpu=apple-m1`
+ ThinLTO, 13.9 % smaller binary), T3.2a (epoll-shim user-space FD state table, epoll_ctl ~5→2
syscalls, ~6× faster), and the T3.3b service crate `mcpelauncher-http` (rustls/tokio HTTP + MSA
auth, 10 cargo + 14 ABI checks). **T1.7d is diagnosed**: the 1.26 `libPlayFabMultiplayer.so`
crash is a *corrupt game file* (135 of its 176 PLT stubs have no relocation), not a loader gap —
a clean build of the same library loads and runs; the next crash with it (an uncaught
`bad_function_call` in PlayFab init) is the new **T1.7e**, reproduced and characterized but left
open (its throw site is unreachable with stock lldb — see the entry). Everything below is
committed on `man-one/wave0`; see "Push status" for what is on the forks.**

**Work split (2026-12-05):** the remaining work is divided across three developers —
**MAN One (macOS/arm64)**, **MAN Two (Linux/x64)** and **MAN WIN (Windows x64/arm64)**. Every open
task carries an inline `Owner:` tag; the full matrix (tables, file ownership, waves, open decisions)
is in the section **"Work split — MAN One / MAN Two / MAN WIN"** below.

**Status legend:** `[ ]` todo · `[~]` in progress · `[x]` done · `[!]` blocked
**Size:** S (<1h) · M (half day) · L (1–3 days) · XL (epic, split before starting)

---

## Work split — MAN One / MAN Two / MAN WIN (assigned 2026-12-05)

Three developers, one task each, no shared file ownership. The split is fixed by hardware:
**MAN One = macOS (arm64)**, **MAN Two = Linux (x64)**, **MAN WIN = Windows x64 + ARM64**.
Inline `Owner:` tags on every open task are authoritative; this section is the full matrix.

### MAN One — macOS (Apple Silicon)

| Task | Title | Size | Module / file | Notes |
| --- | --- | --- | --- | --- |
| X.2 | Fix the `AGENTS.md` CodeGraph rule | S | `AGENTS.md` | ✅ done 2026-12-08 |
| T1.1a | Flip `USE_SNMALLOC` default ON | S | superproject `CMakeLists.txt` | ✅ re-done 2026-12-27 on top of T1.1b's hooks — no global override, so the crash class is gone |
| T1.1c | Release flags: IPO + baseline ISA | M | superproject `CMakeLists.txt` | ✅ done 2026-12-27 — gated `-mcpu=apple-m1` + ThinLTO; 13.9 % smaller binary, startup/CPU-neutral (honest measurement) |
| T1.2a | `F_FULLFSYNC` → `fsync` | S | `libc-shim/src/common.cpp` | ✅ done 2026-12-08 |
| T1.2b | `MCPelauncher_FULL_FSYNC=1` durability gate | S | `libc-shim/src/common.cpp` | ✅ done 2026-12-08, docs 2026-12-27 |
| T1.4a | errno translation hot path | S | `libc-shim/src/errno.h` | ✅ done 2026-12-08 |
| T1.7b | Register `ldiv` / `frexpl` | S | `libc-shim/src/common.cpp` | ✅ done 2026-12-08; `frexpl` is ABI-translated on arm64, not forwarded |
| T1.6a | Asset manager move + mmap assets | S | `mcpelauncher-client/src/fake_assetmanager.cpp` | ✅ done 2026-12-08, mmap follow-up included |
| T2.1b | Flat `vaoMap` + `lastBoundVAO` | S | `mcpelauncher-client/src/gl_core_patch.cpp` | ✅ done 2026-12-08 |
| T1.1b | Route game C allocations to snmalloc | L | `libc-shim/src/common.cpp` | ✅ done 2026-12-27 — allocator hooks (no global override) + `MCPelauncher_ALLOC_CANARY` canary; unblocked the T1.1a re-do; `sample` + 50 s canary run verified |
| T1.5b | macOS mutex slab pool (64-byte slots) | M | `libc-shim/src/pthreads.cpp` | ✅ done 2026-12-27 — spinlock freelist (see the T1.5b entry for why not a tagged CAS stack); 32 checks |
| T1.7c | Make the MC ≥ 1.26.10 ANGLE/Vulkan path reachable | M | `mcpelauncher-client/src/main.cpp` | ✅ done 2026-12-10 — path reachable and verified; full 1.26 boot now waits on T1.7d |
| T2.1a | ANGLE `metal` instead of `vulkan` | M | `mcpelauncher-client/src/main.cpp` | ✅ done 2026-12-10 — backend now follows the ANGLE build that is loaded |
| T2.1c | V8 JIT on Apple Silicon (`MAP_JIT`) | L | client + codesign/packaging | ✅ code half done 2026-12-10 (probe + entitlements); benchmark/DMG packaging still owed |
| T2.3a (mac half) | Validate `GAMEWINDOW_SYSTEM=SDL3` on macOS | L | `game-window`, client | ✅ macOS half done 2026-12-10 (see Wave 1 notes); interactive input still needs the user |
| T2.3b | Flip the default to SDL3, deprecate EGLUT/GLFW | M | `game-window/BuildSettings.cmake`, root `CMakeLists.txt` | ✅ done 2026-12-27 — SDL3 is the default on every platform (both T2.3a halves had passed); EGLUT/GLFW now warn and stay buildable until the cleanup commit |
| T3.1a (client part) | C++20 fallout — client + libc-shim | L | `mcpelauncher-client`, `libc-shim` | ✅ done 2026-12-27 — the two C++17 pins dropped; zero source fallout on Apple clang; the whole tree builds as C++20 |
| T3.1b (core part) | Hot-path modernization in `libjnivm` / core | L | [x] | `libjnivm` @ `08ce6bf` |  | MAN Two's share. JNI class lookup: `vm->classes` (the map every `FindClass` answers with) used `std::unordered_map<std::string, ...>`, which builds a temporary `std::string` for the `const char*` key the game passes — one heap allocation per class lookup of the game. It now uses a transparent hash and comparator (`jnivm/string_hash.h`), so the lookup allocates nothing. Measured with `bench/tests/run-jnivm-classlookup-bench.sh` (C++20 build): the old map type 42.19 ns per lookup with 1 allocation per lookup (100,000 allocations in 500,000 lookups) → **27.67 ns and 0 allocations (~34% faster)**; the real `vm.classes` lookup also measures 0 allocations. Noted, not touched: the full FindClass path still allocates 5 times per call (654 ns) — the local-frame push of the returned object with `EnableJNIVMGC` on, which is a separate cost. The client files of this task (`core_patches.cpp`, `fake_egl.cpp`, `jni_support.cpp` symbol tables) are MAN One's |
| T3.2a | `epoll-shim` rewrite (kqueue backend) | L | `epoll-shim` | ✅ done 2026-12-27 — user-space FD state table; epoll_ctl ~5→2 syscalls, ~6× faster; 33 checks + 60 s game run |
| T3.3b | Rust service layer: Xbox/MSA auth + HTTP/WS | XL | new crate + `mcpelauncher-client` (`lib_http_client*`) | 🔄 service layer `mcpelauncher-http` landed + tested 2026-12-27 (10 cargo + 14 ABI checks); caller migration + end-to-end Xbox login (user creds) remain |

### MAN Two — Linux (x64)

| Task | Title | Size | Module / file | Notes |
| --- | --- | --- | --- | --- |
| T0.7 (new) | Record the **Linux baseline** | M | `bench/baseline-linux-<date>.md` | ✅ done 2026-12-16 — `bench/baseline-linux-2026-12-16.md` (build matrix + every hot-path number with a reproducing script); the in-game half is hardware-blocked on MAN Two's box, with the exact commands recorded in §5 |
| T1.3a | Zero-allocation `iorewrite` fast path | M | `libc-shim/src/iorewrite.h` | ✅ done 2026-12-09, merged into `man-one/wave0` 2026-12-10 |
| T1.5a | In-place `pthread_mutex_t` (40-byte Linux struct) | M | `libc-shim/src/pthreads.h/.cpp` | ✅ done 2026-12-09 (Linux-only path, correctly gated off on macOS) |
| T1.5c | `pthread_once` without the `yield()` spin | S | `libc-shim/src/pthreads.cpp` | ✅ done 2026-12-09 |
| T1.7a | `pthread_sigmask` shim | S | `libc-shim/src/pthreads.cpp` | ✅ done 2026-12-09; macOS build + game runtime fixed by MAN One 2026-12-10 |
| T1.6b | `FakeLooper::pollAll` → one `poll()` | M | `mcpelauncher-client/src/fake_looper.cpp` | ✅ done 2026-12-09 |
| T1.6c | SDL3 audio spin → adaptive sleep | M | `mcpelauncher-client/src/jni/sdl3audio.cpp` | ✅ done 2026-12-09 |
| T2.2a | `eglSwapInterval` → `setSwapInterval` | S | `mcpelauncher-client/src/fake_egl.cpp` | ✅ done 2026-12-11 — `Settings::vsync` is the single source of truth, the game's request is applied (client @ `a30add5`) |
| T2.2b | `SwappyGL_getRefreshPeriodNanos` from SDL3 | S | `mcpelauncher-client/src/fake_swappygl.cpp` | ✅ done 2026-12-11 — real SDL3 refresh metadata with a 60 Hz fallback, 14 checks (client @ `828ea40`) |
| T2.2c | `eglSwapBuffers` lock-free zero-mod path | S | `mcpelauncher-client/src/fake_egl.cpp` | ✅ done 2026-12-11 — the zero-mod path takes no lock, 14 checks (client @ `660b09f`) |
| T2.3a (Linux half) | Validate SDL3 on Linux | L | `game-window`, client | ✅ done 2026-12-11 — `bench/sdl3-linux-validation.md`: configures, builds 473/473, runs green (native epoll; `epoll-shim`/`osx-elf-header` are macOS-only) |
| T3.1a (root + core) | C++20 standard bump (root, `libjnivm`, `mcpelauncher-core`) | L | [x] | root `CMakeLists.txt` + `libjnivm` @ `809cf05` |  | MAN Two's share of the C++20 bump. Root `CMAKE_CXX_STANDARD` 17 → 20, and `libjnivm`'s own `CXX_STANDARD 14` pin (which the root cannot reach) → 20; `mcpelauncher-core` picks the standard up from the root. The client and `libc-shim` fallout is MAN One's, so those two are pinned back to 17 right before their `add_subdirectory` — drop the pins when that lands. One environment catch: C++20 turns on CMake's module scanning, which needs `clang-scan-deps`; a toolchain without it (zig here) cannot build the tree at all, so the scan is now off unless the binary is found — no module is used. Verified: both windowing configs build green (473/473 and 88/88 after the bump; libjnivm and core are at `-std=gnu++20`, client and libc-shim without the flag) and all 169 checks pass on both. **No fallout in MAN Two's modules.** |
| T3.1b (core part) | Hot-path modernization in `libjnivm` / core | L | `libjnivm` @ `08ce6bf` | ✅ done 2026-12-11 — JNI class lookup 41.3 → 28.1 ns and 1 → 0 allocations (transparent hash, no per-lookup `std::string`); the client files of this task are MAN One's (see the MAN One table) |
| T3.1c (Linux part) | Clang + ThinLTO on Linux | S | root `CMakeLists.txt` | ✅ done 2026-12-10 — ThinLTO + `-march=x86_64_v2`, 5 % smaller binary, `-DMANKIND_LTO=OFF` escape hatch; the macOS half is MAN One's (done 2026-12-27) |
| T3.2c | Zig go/no-go evaluation | M | `plan.md` (decision only) | ✅ done 2026-12-10 — **no-go** for a Zig rewrite of `libc-shim`/`mcpelauncher-linker`, **go** for keeping Zig as the C/C++ driver; recorded in `plan.md` §3.2 |
| T3.3a | Scaffold the Cargo workspace + cbindgen + CMake link | L | [x] | root `Cargo.toml` + `mcpelauncher-services/` |  | Workspace root at the repo (MAN Two's per the ownership table; MAN One adds T3.3b's crate, MAN WIN the Windows targets) with crate `mcpelauncher-services`: crate-type staticlib+cdylib, `panic="abort"`, cbindgen as a build dependency so the C header is generated next to the artifacts and always matches the linked staticlib, and the FFI ownership rules documented in `lib.rs` (the plan accepts this layer only with those rules written down). Root CMake option `MANKIND_RUST_SERVICES` (default ON) maps the platform to a Rust target triple (macOS arm64/x64, Linux arm64/x64/armhf), builds into the build directory (nothing in the source tree) and links the staticlib + generated header into `mcpelauncher-client`. Verified: 174 checks across the nine `bench/tests` scripts on the default build, 4 Rust unit tests, and `bench/tests/run-rust-services-abi-test.sh` drives the C ABI from C++ through the generated header; `-DMANKIND_RUST_SERVICES=OFF` builds 470/470 targets with a warning and no Rust artifacts (cargo is not a hard dependency). Rust was installed user-local (rustup 1.100.1 + zig as the C toolchain) — the same pattern as the rest of the toolchain |
| T3.3c | APK/XAPK extraction + asset pipeline (Rust, rayon/zip) | L | [x] | root `Cargo.toml` + `mcpelauncher-assets/` |  | The launcher used to expect an already-extracted game directory and the asset manager read every asset into a heap buffer. The `mcpelauncher-assets` crate reads an APK or an XAPK (base + split APKs merge into one tree, the OBB lands where the game looks for it), extracts it **in parallel** with rayon, skips files that already have the archived size on a re-run, and serves an extracted file through an **mmap** (the follow-up of MAN One's T1.6a). Zip entry names are attacker-controlled, so the `..`/absolute-path guard lives in the crate. The C ABI documents the one handover it does return (the entry list, released with `free_list`). Verified: 33 checks in `bench/tests/run-rust-assets-test.sh` against a fixture written by python (the reader is exercised against an independent writer) — entry list + release, 62-file extraction, the second-run skip, mmap reads with their bounds, the XAPK merge, and rejection of null args / a non-zip |
| T3.3d | Async IPC channel replacing `simple-ipc`/`RpcCallbackServer` | L | [x] | root `Cargo.toml` + `mcpelauncher-ipc/` |  | The launcher's real IPC surface is one method (`mcpelauncher-client/sendfile`) and one call site that hands a file to a running launcher, but `simple-ipc` pays for it with an epoll reactor, a kqueue reactor, a C++ JSON codec and an RPC framework. The new `mcpelauncher-ipc` crate carries the same two shapes with **no runtime dependency at all** (std sockets only, nothing to cross-compile): a non-blocking server that serves several clients at once and reads incrementally (a slow client cannot stall the launcher loop), a one-shot client call, a length-prefixed payload that stays opaque to the channel, and the server polled from C's loop rather than hosting a tokio runtime the launcher would have to spawn and marshal across. Three real bugs the work surfaced and fixed: (1) the non-blocking socket made a response bigger than the socket buffer fail with WouldBlock — a 256 KiB request hung forever until the outgoing-buffer flush landed; (2) cbindgen cannot expose Rust's inherent methods, so the handler answers through `mcpelauncher_ipc_response_fill`; (3) the CMake custom command had no DEPENDS on the Rust sources, so ninja kept stale artifacts after an edit. Verified: 14 checks in `bench/tests/run-rust-ipc-test.sh` through the generated header, 9 Rust tests. **Callers not migrated by this commit** — `main.cpp`'s `RpcCallbackServer` and `xbox_live.cpp`'s `simpleipc` use are MAN One's files, and `simple-ipc` still builds; the Windows named-pipe half is MAN WIN's share |
| X.1 | Make `BUILD_UI=ON` work again (Qt6 WebEngine port) | M | [x] | `mcpelauncher-webview` @ `ec2a515`, `mcpelauncher-errorwindow` @ `110a742` |  | `BUILD_UI=ON` configures, builds (246/246 targets) and runs again: the webview and the error window moved from Qt5 to Qt6 (QtWebEngineQuick::initialize before the app object, versionless QML imports, Qt6LinguistTools/qt6_translation, no Qt5QuickCompiler), and the launcher-linked Qt got the toolchain's rpath so the binaries run from the build tree. Three real catches: (1) the Qt libraries bind their symbols with -Bsymbolic-functions, so ThinLTO cannot apply to the UI targets — the link fails with "cannot preempt symbol", fixed per-target; (2) `QString::toStdString()` cannot be used — Arch's Qt is libstdc++ while the launcher links libc++, so an out-of-line std::string symbol cannot resolve; (3) the sysroot's Arch packages had to be re-fetched as a coherent set — the fetch script's lexical "latest" picked qt6 6.9 over 6.10 and re2-2020 over re2-2026, so the mixed versions gave missing sonames (libx265.so.216/.217/.224 now installed side by side, like the icu 76/78 pair). Verified: `bench/tests` 235 checks + 10 Rust tests unchanged, `QT_QPA_PLATFORM=offscreen mcpelauncher-webview --help` runs and 0 unresolved libraries. The actual window of both UI binaries needs a display, as does the client's own UI path — not available on this box |

### MAN WIN — Windows x64 + ARM64

| Task | Title | Size | Module / file | Notes |
| --- | --- | --- | --- | --- |
| T0.8 (new) | Windows toolchain + Windows baseline | M | superproject / CI | VS2022 + clang-cl + Windows SDK, CMake + Ninja, SDL3 (Win32), ARM64EC cross-tools, ANGLE D3D11/12, ETW/WPR counters (no `strace`/`dtruss` equivalent) |
| T3.2b | Windows IOCP/wepoll backend behind the same C ABI | M | `epoll-shim` (Windows variant), `libc-shim` | **First** — it feeds T2.4c; `epoll-shim` is currently macOS-only, so Windows is a new target with an identical C ABI |
| T2.4a | Linker memory backend → `VirtualAlloc` | M | `mcpelauncher-linker` | `PAGE_EXECUTE_READWRITE`/`PAGE_EXECUTE_READ`, W^X where possible |
| T2.4b | ABI thunk layer for Win32 / ARM64EC calling conventions | L | `mcpelauncher-linker` + `mcpelauncher-core` | Boundary between game ABI and host; plan as its own sub-epic |
| T2.4c | `libc-shim` Win32 filesystem/IO backends | L | `libc-shim` | Windows path semantics, `epoll` → IOCP (consumes T3.2b) |
| T2.4d | ANGLE D3D11/12 backend behind the same FakeEGL surface | L | `mcpelauncher-client` (FakeEGL), `game-window` | Needs T2.3a (SDL3) validated first |
| X.3 | Final disposition of `mcpelauncher-errorwindow` | S | `mcpelauncher-errorwindow` submodule | **Gated on the user's decision**; MAN WIN coordinates because the error window is needed for Windows UI builds |

### Exclusive file ownership (avoid merge conflicts)

| File / area | Owner |
| --- | --- |
| superproject `CMakeLists.txt` (options/flags) | MAN One (T1.1a, T1.1c) — MAN Two rebases for root changes (T3.1a, X.1, T3.3a) |
| `libc-shim/src/common.cpp`, `errno.h` | **MAN One only** (T1.1b, T1.2a/b, T1.7b, T1.4a) |
| `libc-shim/src/pthreads.h/.cpp` | **MAN Two first** (T1.5a, T1.5c, T1.7a) → then MAN One rebases for T1.5b |
| `mcpelauncher-client/src/main.cpp` | **MAN One only** (T1.7c, T2.1a) |
| `mcpelauncher-client/src/fake_egl.cpp` | **MAN Two only** (T2.2a, T2.2c) |
| `mcpelauncher-client/src/fake_assetmanager.cpp` | **MAN One** (T1.6a); MAN Two's T3.3c feeds it through the interface, not by editing it |
| `fake_looper.cpp`, `jni/sdl3audio.cpp`, `fake_swappygl.cpp` | **MAN Two** |
| `epoll-shim` | **MAN One only** (macOS module); MAN WIN adds the Windows backend in T3.2b |
| `game-window/BuildSettings.cmake` | **MAN One only** (T2.3b); MAN Two validates Linux |
| Cargo workspace root (`Cargo.toml`) | **MAN Two** (T3.3a); MAN One adds its crate on top, MAN WIN adds the Windows targets |

### Execution waves

```
Wave 0  MAN One: X.2, T1.1a, T1.2a/b, T1.4a, T1.6a, T1.7b, T2.1b
         -> DONE 2026-12-08 except T1.1a, reverted (snmalloc ON crashes the game);
            see "MAN One — Wave 0 complete" below.  T1.1a RE-DONE 2026-12-27 on top
            of T1.1b's hooks (no global override), so the crash class is gone.
        MAN Two: T0.7, T1.3a, T1.5a, T1.5c, T1.7a, T1.6b, T1.6c, T2.2a/b/c
         -> all DONE (T2.2a/b/c + T0.7 in MAN Two's 2026-12 second wave)
        MAN WIN: T0.8, T3.2b
Wave 1  T1.7a + T1.7b → 1.26 loads + renders → T1.7c → T2.1a   (MAN One, 2026-12-10)
        T1.7d DONE 2026-12-27: diagnosed as a CORRUPT game file (135/176 PLT
            stubs unrelocated), not a loader gap; a clean lib loads.  T1.7e (new):
            the bad_function_call that the clean lib then hits — reproduced, open.
        T1.1b DONE 2026-12-27 (hooks + canary);  T2.3a: both halves DONE.
Wave 2  T1.5b DONE 2026-12-27 (macOS slab pool)   T3.2a DONE 2026-12-27 (epoll-shim)
        T2.1c: code half done; JS benchmark + DMG packaging need the user
        T3.1a/b, T3.2c, T3.3a DONE (MAN Two); T3.1a/b client parts DONE 2026-12-27
        T2.4a, T2.4b                                         (MAN WIN)
Wave 3  T3.3b IN PROGRESS 2026-12-27 (mcpelauncher-http crate landed + tested;
            caller migration + end-to-end Xbox login remain, the latter needs the
            user's credentials);  T3.3c + T3.3d DONE (MAN Two);
            T2.4c + T2.4d (MAN WIN)
        T2.3b DONE 2026-12-27 (SDL3 default; both halves had passed)
```

### Cross-developer rules

1. One task = one logical submodule commit + one superproject pointer bump, on a branch inside the
   submodule (HEADs are detached). Never amend/squash submodule history from the superproject.
2. Any `libc-shim` / `epoll-shim` change gets a build + smoke spot-check on the other two platforms
   before merging, even when the feature targets one platform.
3. `MAN WIN` keeps new Windows backend code in new files and touches existing shared files only at
   narrow hook points, or sequences T2.4c **after** MAN One's and MAN Two's libc-shim commits land.
4. `MAN WIN`'s T2.4d needs FakeEGL changes: send the D3D surface interface to MAN Two (owner of
   `fake_egl.cpp`) to land, or agree on a joint commit.
5. Performance claims are only comparable against the same platform's baseline: macOS =
   `bench/baseline-2026-12-04.md`, Linux = T0.7, Windows = T0.8.
6. Nothing in `build/`, `ext/`, `sdl3/`, `imgui/`, `.codegraph/` may be edited.

### Deferred / out of scope

- Windows packaging (MSI/installer, signing) — no owner yet; not scheduled.
- The T0 Instruments/`xctrace` follow-up (investigated but not integrated, 2026-12-04) — optional
  macOS backlog for MAN One.

### Decisions still owned by the user

1. **T1.7a** — real `pthread_sigmask` wrapper (recommended) vs. a no-op stub like the existing
   signal shims.
2. **T1.7c** — force mvk-angle (Vulkan/MoltenVK) on macOS for 1.26+, or keep the Metal ANGLE.
3. **T1.1b** — allocator split policy for buffers crossing the game/host heap boundary.
4. **T2.1c** — who owns codesigning/entitlements: this repo or `minecraft-linux/macos-builder`.
5. **X.2** — run `codegraph init` in the repo root, or soften the AGENTS.md wording.
6. **X.3** — final disposition of the `mcpelauncher-errorwindow` staged deletions.
7. **Push credentials** — commits still need the user's credentials to reach `origin/ng` (an
   `osxkeychain` helper is configured as of 2026-12-05).

---

## MAN Two — live progress tracker (Linux x64)

**Owner:** MAN Two · **Branch:** `man-two/wave0` (based on `ng` @ `dca4ef0`) · **Last update:** 2026-12-11 · **Wave 0:** 6/11 · **Wave 2:** T2.2a/b/c done, T2.3a Linux half green (T2.3b unblocked for MAN One) · **Wave 3:** T3.1a/b (MAN Two's share), T3.1c, T3.2c, T3.3a, T3.3c, T3.3d done · **X:** X.1 done

**Pushed 2026-12-10 (T2.2a/b/c added)** — all MAN Two work is on GitHub under `Anuvab765` (this box has no `gh`
binary and no stored credentials, the pushes were done with a one-off PAT):

| Repo (all `Anuvab765`) | Branches | Commits |
| --- | --- | --- |
| `mcpelauncher-mankind` (superproject) | `man-two/wave0` | `968c3c5` → `c4221ce` (7 commits) |
| `libc-shim` | `man-two/t1.7a-pthread-sigmask` (T1.7a + T1.5c), `man-two/t1.5a-inplace-mutex`, `man-two/t1.3a-zero-alloc-rewrite` | `ee1f28a`, `f60c4eb`, `5705a5e`, `94a9b33` |
| `mcpelauncher-client` | `man-two/t1.6b-looper-poll`, `man-two/t1.6c-audio-adaptive-sleep`, `man-two/t2.2a-eglswapinterval`, `man-two/t2.2b-swappy-refresh`, `man-two/t2.2c-eglswap-lockfree` | `1a0834a`, `ca4c903`, `a30add5`, `828ea40`, `660b09f` — the three T2.2 commits are stacked (each touches `fake_egl.cpp`, so the branches chain: T2.2c → T2.2a → T2.2b) |

Note for MAN One / the repo owner: `Anuvab765/mcpelauncher-mankind` is a fork of
`Tushar04-Master/mcpelauncher-mankind` (which is the fork used by `.gitmodules`), and the two
submodule forks (`Anuvab765/libc-shim`, `Anuvab765/mcpelauncher-client`) were created from
upstream `minecraft-linux/*` because the token has **push, not admin** rights on
`Tushar04-Master/*` (forking into that account is refused). The `url."…".insteadOf
https://github.com/Tushar04-Master/` rewrites that were in this box's global and superproject
config have been **removed** (they silently pointed every push at upstream). The `.gitmodules`
entries still say `Tushar04-Master/…`, so a fresh clone needs the owner to fork
`libc-shim` and `mcpelauncher-client` into that account, or the URLs to be updated to
`Anuvab765/…`.

**Still open:** the `man-two/wave0` copy on `Tushar04-Master/mcpelauncher-mankind` from the
first push attempt — delete it if you want a single copy.

> This table is updated in the same commit as the work it describes.
> `[ ]` todo · `[~]` in progress · `[x]` done (builds clean + verified) · `[!]` blocked.

| Task | Title | Size | Status | Submodule commit | Superproject bump | Verification / notes |
| --- | --- | --- | --- | --- | --- | --- |
| T0.7 | Record the **Linux baseline** | M | [x] | `bench/baseline-linux-2026-12-16.md` |  | `bench/baseline-linux-2026-12-16.md`: the Linux baseline exists now. Build matrix for all four configuration combinations (BUILD_UI × windowing), process numbers (startup 16-19 ms to the point a display is needed, binary sizes, build-tree size), and every hot-path number attributed to the task that produced it, each with a reproducing script — audio wait 357× less CPU for the same wall time, looper poll 4.0× faster with 7 fewer syscalls per iteration, iorewrite 1000→0 allocations, JNI class lookup 41.3→28.1 ns and 1→0 allocations, mutex at parity, pthread_once wait 1.3% of one core, zero-mod eglSwapBuffers lock-free, SwappyGL 60 Hz fallback. **The in-game half is hardware-blocked** and stays so: startup `strace -c`, idle-menu CPU, frame pacing and audio underruns need the licensed `libminecraftpe.so`, a display and a GPU — none on this box. §5 of the document holds the exact commands that produce them so the next machine closes it in minutes. A headless X11 session (Xvfb + Mesa
llvmpipe) was then installed into the toolchain (§7–§7b of the document) and the **GL layer now works**: the
launcher runs its whole startup on the virtual display (GL context, settings, linker, path redirects, host libs)
and stops only at `Could not find the game … libminecraftpe.so` — the licensed binary, which is not on this box.
`xwininfo` shows a real window and the path reports llvmpipe / GLES 3.2; the startup on that path measures
74–78 ms. Three rebuild traps are written down: SDL's cached GLX check, the 32-bit Xvfb screen that makes GLX a
dead end (solved with SDL's EGL route), and glvnd's vendor directory outside the sysroot |
| T1.3a | Zero-allocation `iorewrite` fast path | M | [x] | `libc-shim` @ `94a9b33` | `b811de3` | `bench/tests/run-iorewrite-test.sh`: 14 checks — the rewrite rules behave exactly as before (prefix rule, relative `.` rule, "already rewritten" guard, empty prefix, null/empty path) and the fast path does not allocate at all: 1000 calls went from 1000 allocations to 0, the same through the `access` symbol of the shim |
| T1.5a | In-place `pthread_mutex_t` (Linux, 40-byte struct) | M | [x] | `libc-shim` @ `5705a5e` | `f16837f` | `bench/tests/run-pthread-mutex-test.sh`: 59 checks — static (`PTHREAD_MUTEX_INITIALIZER`, recursive, errorcheck) and dynamic mutexes keep their semantics, the host lock word really lives in the bionic struct, concurrent first use converts exactly once, misaligned mutexes keep the heap payload, `pthread_cond_wait` works with an in-place mutex. Microbench: uncontended and realistic critical sections are on par with the heap payload, a hot mutex with an empty critical section is ~30 % slower (the kind check shares the cache line with the host's futex word) — win is the missing `malloc`/`free` per mutex |
| T1.5c | `pthread_once` futex wait (drop the `yield()` spin) | S | [x] | `libc-shim` @ `f60c4eb` | `5fde30c` | `bench/tests/run-pthread-once-test.sh`: initializer runs once with 8 concurrent callers, no lost wakeup, CPU time in the wait phase ~1% of wall clock (was a full core per waiter) |
| T1.7a | `pthread_sigmask` shim | S | [x] | `libc-shim` @ `ee1f28a` | `2d157ef` | `bench/tests/run-sigmask-test.sh`: 32 checks (bionic sigset layout, set/restore of the mask, argument validation, fault-signal filter). MC 1.26.45.1 could not even load before this |
| T1.6b | `FakeLooper::pollAll` → one `poll()` call | M | [x] | `mcpelauncher-client` @ `1a0834a` | `9b44834` | `bench/tests/run-looper-poll-test.sh`: 16 checks — the dispatching did not change (timeout when nothing is ready, callback descriptors report `ALOOPER_POLL_CALLBACK`, a descriptor without a callback returns its ident and fills outFd/outEvents/outData, the registration order is kept, a descriptor without a callback ends the dispatch, the call never blocks). A differential check against the old per-fd implementation over 64 ready/idle and callback/no-callback combinations found no difference. One `poll()` syscall per loop iteration instead of one per descriptor, the pollfd array is reused |
| T1.6c | SDL3 audio spin → adaptive sleep | M | [x] | `mcpelauncher-client` @ `ca4c903` | `c4221ce` | `bench/tests/run-sdl3audio-wait-test.sh`: 15 checks — the drain time is computed correctly from the sample rate, a queue below the limit returns immediately, the wait lasts about as long as the real drain and reads the queue only a few times (21 instead of a hot loop), a device that drains slower than the nominal rate is handled without a hot loop, a stuck device backs off. Measured with a queue that drains like a 48 kHz stereo device (100 ms of audio above the limit): the wall time is unchanged (100 ms), the CPU time of the wait drops from 93 ms to 0.3 ms — **300× less CPU** while the audio queue is too big |
| T2.2a | `eglSwapInterval` → `setSwapInterval` | S | [x] | `mcpelauncher-client` @ `a30add5` |  | `fake_egl.cpp:128`: the game's request is applied to the window and `Settings::vsync` is updated with it, so `Settings::vsync` is the single source of truth for vsync — the ImGui "Use VSync" menu item (`imgui_ui.cpp:412/731`) reads and writes the same flag, and a call before the context exists still sets the flag so `ImGuiUIInit` applies it. Both backends implement `setSwapInterval` (`GameWindow` declares it pure virtual), so no `game-window` change was needed. Verified: both builds green + `bench/sdl3-linux-validation.md` |
| T2.2b | `SwappyGL_getRefreshPeriodNanos` from SDL3 | S | [x] | `mcpelauncher-client` @ `828ea40` |  | The hooks now report SDL3's display metadata (`display_refresh.h`): `getRefreshPeriodNanos`, `getSupportedRefreshPeriodsNS` (dedup list, returns the count) and `getSwapIntervalNS` return real values, `setSwapIntervalNS` is connected and converts the nanoseconds to a frame count through `eglSwapInterval`. 60 Hz fallback without a display (SDL not initialized / headless). Verified: `bench/tests/run-display-refresh-test.sh` 14 checks (this box is display-less, so the fallback path is what runs) |
| T2.2c | `eglSwapBuffers` lock-free zero-mod path | S | [x] | `mcpelauncher-client` @ `660b09f` |  | `eglSwapBuffers` took the `try_lock` on every swap of every frame even with no mod registered — now an atomic "a callback exists" flag gates the lock (release on registration, acquire on read, so the flag is published only after the vector is complete). The zero-mod path reads one atomic bool and takes no lock; callback semantics are unchanged. Verified: `bench/tests/run-swap-callbacks-test.sh` 14 checks, including 1000 dispatches with no callback never touching the lock. The dispatch itself is in `fake_egl.h` so it is testable without a window or the game |
| T2.3a (Linux half) | Validate `GAMEWINDOW_SYSTEM=SDL3` on Linux | L | [x] | `game-window`, client |  | `bench/sdl3-linux-validation.md`: SDL3 configures, builds (473/473) and runs green next to the default EGLUT build; windowing, input, gamepad (`gamecontrollerdb.txt` with the platform-tag filter), audio (`USE_SDL3_AUDIO`), resize and text input are all wired (`window_sdl3.cpp`, `window_manager_sdl3.cpp`). Runtime-only items need a display/GPU/the game: HiDPI scaling, IME text input, a real gamepad, and the T2.2 frame-pacing measurement. One environment finding for MAN ONE/MAN WIN: a *fresh* build dir needs `-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=undefined …` or the client fails to link against UBSan-instrumented `ext/curl`. Conclusion: Linux half passes at everything checkable without the game — T2.3b (MAN One) is unblocked from the Linux side |
| T3.1c (Linux part) | Clang + ThinLTO on Linux | S | [x] | root `CMakeLists.txt` |  | Linux half of T3.1c (MAN One owns macOS): `option(MANKIND_LTO)` default ON adds `-flto=thin` (clang) / `-flto` (gcc) plus `-march=x86-64-v2` for 64-bit x86 Linux only — never on the `-m32` `BUILD_X86` path, arm builds or macOS — and accepts zig's `x86_64_v2` spelling, because zig is the C/C++ compiler on this box and rejects the dashed one. A flag is only appended when it is absent, so re-configuring cannot duplicate it. Verified: both windowing configs build green (473/473 and 455/455), all 169 checks pass against the LTO build, the binary behaves identically to the non-LTO one and is 5% smaller (84.8 MB vs 89.4 MB), and `-DMANKIND_LTO=OFF` reproduces exactly the old flags. Note: x86-64-v2 needs Nehalem/Bulldozer or newer — documented in the CMake comment for packagers |
| T3.2c | Zig go/no-go evaluation | M | [x] | `plan.md` |  | Decision recorded in `plan.md` §3.2: **no-go for a Zig rewrite** of `libc-shim`/`mcpelauncher-linker` — both are C++ with exceptions, the STL and the game's libc++ ABI, which Zig cannot consume, so a port would be a ground-up rewrite — and **go for keeping Zig as the C/C++ driver**, which is what it already is on this box (builds every target and all 169 checks with no root and no system dev packages). The zero-allocation goal is already measured and met in C++ (T1.3a: 1000 rewrite calls at 0 allocations; T1.5a: in-place mutex), unified cross-compilation would still need the macOS/Windows sysroots that do not exist here, and Zig is clang but not flag-identical (T3.1c just reproduced that). Revisit triggers and the plan's ordering (T3.2a first) are recorded in `plan.md` |

### MAN Two environment notes (2026-12-09)

This machine has **no root, no compiler and no system dev headers**, so the Linux build is
bootstrapped entirely in user space. Nothing below is committed to the repo — it is a machine
bootstrap, not a project change.

| Piece | Where | How |
| --- | --- | --- |
| Compiler | `/run/media/anuvab/EXTRA/.toolchain/bin/{cc,c++}` | Zig 0.17.1 (`zig cc` / `zig c++` → clang 22), bundles glibc headers + libc++ |
| CMake / Ninja | `.toolchain/cmake-4.5.1-linux-x86_64`, `.toolchain/bin/ninja` | official release binaries |
| Dev headers + shared libs | `.toolchain/sysroot/usr` | Arch Linux binary packages (`pkg.tar.zst`) unpacked with python `compression.zstd` |
| zlib / OpenSSL / curl | `.toolchain/prefix` | built from source |

Verification command used for every task:

```sh
. /run/media/anuvab/EXTRA/.toolchain/env.sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_UI=OFF
cmake --build build -j 8
```

Two repo-level facts that affect every developer:

1. **`.gitmodules` uses relative URLs** (`../logger.git`), so a superproject clone resolves them to
   `https://github.com/Tushar04-Master/<name>.git`. Those forks are **not public** (HTTP 404) and the
   `gh` credential helper they rely on is not installed here. Workaround used locally (nothing
   committed): `git config --global url."https://github.com/minecraft-linux/".insteadOf "https://github.com/Tushar04-Master/"`
2. **`origin/man-one/wave0` cannot be composed from this machine**: its submodule pointers
   (`libc-shim@c20edc7`, `mcpelauncher-client@68f455f`) do not exist in the public upstream repos, so
   MAN Two's branch is based on `ng` (`dca4ef0`) instead and does **not** contain MAN One's code.

### Blocked / not verifiable on this box

- **T0.7 in-game runtime numbers**: there are no Bedrock game assets here (only the Java
  `~/.minecraft`) and no X11/Wayland display, so `bench/measure.sh` cannot drive a real session.
  The Linux baseline therefore records the build/toolchain baseline plus shim microbenchmarks and
  marks the in-game metrics `n/a` **with the reason**, exactly like the macOS baseline does for
  `dtruss`. No numbers are fabricated.

---

## Status report — 2026-12-03

Audit of everything done so far: what is **done**, what is **solved**, what **remains**, and the
**recommended fix for each remaining item**. New tasks created by this review are **T0.4–T0.6**,
**T1.7**, **X.1–X.4**; they are listed with full acceptance criteria further down.

### 1. Done and verified

| Item | State | Evidence |
| --- | --- | --- |
| `AGENTS.md`, `plan.md`, `tasks.md` committed | ✅ local commit `6cbe9ca` — **pushed to GitHub** | `git log`, GitHub API |
| T0 harness: `bench/measure.sh`, `bench/README.md`, `.gitignore` (`bench/results/`) | ✅ local commit `6cfa30f` — **pushed to GitHub** | `git log`, GitHub API |
| Toolchain: cmake 4.5.1, ninja 1.13.2, Qt 6.12 (Homebrew) | ✅ | `cmake --version` |
| Submodules `sdl3` / `imgui` / `mcpelauncher-webview` initialized at recorded SHAs | ✅ | `483e79bf` / `a0bfbe4d` / `cbd635c1` |
| **Green build** (client-only, 460/460 targets, arm64 binary) | ✅ | `cmake-build-release/mcpelauncher-client/mcpelauncher-client` (9.4 MB) |
| macOS runtime unblock: ANGLE dylibs + `LC_RPATH` → **MC 1.21.114.1 launches and runs** | ✅ build-artifact only | 30 s run, log parity with the official upstream app |
| MC 1.26.45.1 symbol-gap analysis (full UND-symbol diff) | ✅ analysis only | see §3.2 |
| `bench/measure.sh` path-with-spaces fix (`GAME_DIR`/`DATA_DIR`/`CACHE_DIR` → single argv element) | ✅ committed + pushed (`e8bad62`) | `git log --oneline` |
| Work split across **MAN One / MAN Two / MAN WIN** + inline `Owner:` tags on every open task | ✅ | this file, 2026-12-05 |

### 2. Issues already solved

1. **`mcpelauncher-errorwindow` staged deletions blocked every configure.** All 8 files were staged
   for deletion in the submodule worktree. Solved **without touching the user's index**: files were
   restored in the worktree only (`git -C <sub> restore --worktree --source=HEAD -- .`), so the
   staged deletions remain exactly as the user left them. Same non-destructive restore applied to
   the other 16 submodules that had identical staged-deletion patterns.
2. **`mcpelauncher-linker` missing `bionic/linker/rt.cpp`** — its nested submodules `core` and
   `bionic` were uninitialized → initialized (`android_bionic @ 081b55b`, `android_core @ 0235714`).
3. **`android-support-headers` broken/empty clone** whose fork URL 404s → deinit and re-fetch from
   upstream `minecraft-linux/android-support-headers` at the recorded SHA `6c4fe11`.
4. **CMake 4.x rejects old `cmake_minimum_required`** in submodules → configure with
   `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`.
5. **macOS `EGL: Library not found` SIGABRT** — the patched GLFW `dlopen`s `libEGL.dylib` by leaf
   name and dyld resolves it through the executable's `LC_RPATH`; our CMake build had **no
   `LC_RPATH`**. Upstream `macos-builder` does the same thing
   (`.github/workflows/main.yml:709`: `install_name_tool -add_rpath @loader_path/../Frameworks …`).
   Fixed for the local build artifact with
   `install_name_tool -add_rpath @loader_path/../Frameworks cmake-build-release/mcpelauncher-client/mcpelauncher-client`
   + ANGLE `libEGL.dylib`/`libGLESv2.dylib` copied into `cmake-build-release/Frameworks/`.
   **MC 1.21.114.1 now boots and runs**, with `[GL] Renderer: ANGLE (Apple, Apple M2, OpenGL 4.1
   Metal - 91.7)` and log output indistinguishable from the installed official upstream app.
6. **`bench/measure.sh` mangled paths containing spaces** (`-dg ~/Library/Application Support/…`)
   → fixed via dedicated env vars; **committed in `e8bad62` and pushed** (the "uncommitted" note in
   the table above was stale as of 2026-12-05).

### 3. Issues still open

#### 3.1 The macOS runtime fix is not reproducible (highest priority)

> **Resolved 2026-12-04 by T0.4 in `c8de107`:** CMake now owns the rpath and automatic,
> SHA-256-verified ANGLE provisioning. The reproducible baseline is `bench/baseline-2026-12-04.md`.

`LC_RPATH` + ANGLE frameworks currently exist only as manual tweaks to the build directory. Two
consequences:

- the source application `/Applications/Minecraft Bedrock Launcher.app` was deleted from this
  machine, so the build dir now holds the **only** local copy of those dylibs;
- a fresh clone + fresh configure **cannot** run the game on macOS.

Public reproducible sources were identified (upstream CI recipe, `macos-builder`
`.github/workflows/main.yml:338-383, 692-709`):

- `minecraft-linux/macos-builder` release `v0.12.2-448` → DMG
  `Minecraft_Bedrock_Launcher_v0.12.2-macOS-x86_64-0.2.448_macOS_10.13.0.dmg` (115 MB) whose
  `Contents/Frameworks/{libEGL,libGLESv2}.dylib` upstream extracts and then `lipo -remove arm64`s;
  → i386+x86_64 fat binaries.
- arm64 ANGLE is built by upstream from `github.com/minecraft-linux/angle` branch `metal-freeze`
  (`angle_enable_metal=true, angle_enable_vulkan=false`, `m1.yml:136-158`).
- `minecraft-linux/osx-angle-ci` release `libangle32.20` was checked and is **i386-only** — not
  usable on arm64/x86_64. Newer `macos-builder` releases (v1.8.x) ship
  `Minecraft.Bedrock.Launcher.dmg` (~307 MB) — the modern app bundle.

→ **T0.4** adds a provisioning script + superproject CMake support so a fresh clone runs on macOS.

#### 3.2 MC 1.26.45.1 cannot be loaded: one missing symbol

`libminecraftpe.so` 1.26.45.1 imports `pthread_sigmask`; `libc-shim` provides no such symbol
(`git log --all -S pthread_sigmask` finds nothing in upstream history either) → the linker fails
fast with `cannot locate symbol "pthread_sigmask"`. **The official upstream app fails identically**
(exit 51) → upstream gap, not a local regression.

A full UND-symbol diff (1.21.114.1 = 874 symbols vs 1.26.45.1 = 1026) shows the gap is narrow,
not whack-a-mole:

- `HC*` / `PF*` / `XAsync*` / `XTaskQueue*` → defined by the game's own new bundled
  `libHttpClient.Android.so` and `libPlayFabMultiplayer.so`;
- mangled `__ndk1` stdlib symbols → defined by the bundled `libc++_shared.so`;
- exactly **three** genuinely new plain-C symbols are needed: `pthread_sigmask`, `ldiv`, `frexpl`
  (all three exist in macOS libSystem, but the Android-style linker's `"libc.so"` namespace only
  contains symbols explicitly registered by `libc-shim`'s `add_*_shimmed_symbols` tables).

Important constraint: libc-shim's existing signal shims (`signal`, `sigaction`, `sigprocmask`,
`sigemptyset`, `sigfillset`, `sigaddset`) are **deliberate no-op stubs**
(`libc-shim/src/common.cpp:855-899`) because of upstream issue #9 (stack corruption). A new
`pthread_sigmask` must not reintroduce that bug.

→ **T1.7** adds the three symbols and verifies a 1.26 boot.

#### 3.3 The 1.26 ANGLE/Vulkan path is wired but dead code

`mcpelauncher-client/src/main.cpp:250-275` handles MC ≥ 1.26.10.0 by pointing
`ANGLE_DEFAULT_PLATFORM=vulkan`, `VK_ICD_FILENAMES` and the weak `elg_lib` at
`…/Frameworks/mvk-angle/` (ANGLE-Vulkan + MoltenVK 1.4.1 — verified working: *"Created 3
swapchain images … Built-in Retina Display"*). However `elg_lib` has **no consumer anywhere in the
tree** (only `main.cpp:100` declares it, `main.cpp:257` sets it) → the ANGLE actually used by the
GLFW EGL context is the rpath-resolved `Frameworks/libEGL.dylib` (the Metal build). The 1.26
Vulkan path therefore probably still needs an explicit way to make GLFW load the mvk-angle build.

→ folded into **T1.7c**.

#### 3.4 Housekeeping / non-code issues

| # | Issue | Task |
| --- | --- | --- |
| a | **Resolved 2026-12-05:** every local commit is pushed — `refs/heads/ng` = `02c8c51` (T0 work, baseline, Instruments note) and the `bench/measure.sh` fix rode along in `e8bad62`. An `osxkeychain` credential helper is now configured, so pushes no longer need manual credentials | **X.4** (done) |
| b | `AGENTS.md` says "always query CodeGraph" but the repo has **no `.codegraph/` index** and the tool declines → the rule is unusable as written | **X.2** |
| c | `BUILD_UI=ON` is impossible: `mcpelauncher-webview` hard-requires **Qt5 + QtWebEngineWidgets**, toolchain is Qt6-only | **X.1** |
| d | `mcpelauncher-errorwindow` still carries the user's staged deletions + a pre-existing pointer mismatch (index `ee3a95d`, HEAD `fc35090`) — **left untouched by decision** | **X.3** |
| e | Screen recording (TCC) is not granted to this shell → `screencapture` fails; screen/video proof of a run must come from the user's own machine | — |

### 4. Recommended next actions (in order, with the 2026-12-05 owners)

1. ~~**T0.4** — make the macOS runtime reproducible~~ **done 2026-12-04 in `c8de107`**.
2. ~~**T0.6 → T0.5 → T0.2** — commit the harness fix and record the real baseline~~ **done;
   MC 1.21.114.1 baseline: `bench/baseline-2026-12-04.md`**.
3. **T0.7** (MAN Two) + **T0.8** (MAN WIN) — record the Linux and Windows baselines so all three
   platforms have a same-platform reference.
4. **T1.7a** (MAN Two) + **T1.7b** (MAN One) — add `pthread_sigmask`/`ldiv`/`frexpl` to `libc-shim`
   → unlock MC 1.26.45.1, then **T1.7c** (MAN One) makes the ANGLE/Vulkan path reachable.
5. **X.2** (MAN One, needs the user) — fix the `AGENTS.md` CodeGraph rule (index the repo or
   soften the wording).
6. ~~**X.4** — commit + push~~ **done 2026-12-05** (`refs/heads/ng` = `02c8c51` before this commit).
7. Then resume **Milestone A** in parallel: MAN One → T1.2a/b, T1.4a, T1.6a; MAN Two → T1.3a,
   T1.6b/c, T2.2a/b/c; with the per-platform baseline in hand to measure against.

---

## Global conventions (apply to every task)

- **Code lives in git submodules.** Each task below lists the submodule(s) it touches. Work
  happens inside the submodule (create a branch — HEAD is detached), commit there, then commit
  the bumped pointer in the superproject. One task = one logical submodule commit + one pointer bump.
- **Verification = it builds.** There is no test suite. Per task: `cmake -B cmake-build-release
  -DCMAKE_BUILD_TYPE=Release && cmake --build cmake-build-release -j` (build on the owner's
  platform; additionally spot-check the other two platforms before merging anything touching
  `libc-shim`/`epoll-shim`).
- **Three developers, three platforms (2026-12-05):** MAN One = macOS/arm64, MAN Two = Linux/x64,
  MAN WIN = Windows x64/arm64. Inline `Owner:` tags plus the "Work split" section define who takes
  what; the exclusive file-ownership table there is what prevents merge conflicts.
- **Definition of done for every perf task:** (1) builds clean, (2) game launches and a world
  loads on at least one recent MC version, (3) the metric it targets improves vs. the T0 baseline
  and nothing regresses in the T0 dashboard.
- **ABI-safety:** anything sized/layed-out to match Android (bionic `pthread_mutex_t`, ELF structs,
  JNI types) must ship with `static_assert`s. Minecraft versions 1.13–1.21 exercise different code
  paths; test at least one old (≤1.16) and one current version for shim changes.
- Do not edit inside `build/`, `ext/`, `sdl3/`, `imgui/`, `.codegraph/` (vendored/generated).

---

## T0 — Baseline measurement harness (prerequisite for all Phase 1–2 claims)

> **COMPLETE — 2026-12-04.** T0.1–T0.6 are done. Reproducible runtime/harness commit:
> `c8de107`; baseline: `bench/baseline-2026-12-04.md`. The external harness deliberately records
> frame-time histogram and macOS syscall counts as `n/a` with reasons; it does not fabricate them.
>
> **Instruments follow-up — investigated only, not integrated.** A later feasibility check found
> that macOS `xctrace` works without sudo. A 15 s `Game Performance` attach to MC 1.21.114.1 did
> produce `displayed-surfaces-interval` frame-present rows and a `syscall` table with friendly call
> names. This is a possible future replacement for the unavailable `dtruss`/external frame metrics,
> but it is **not part of the recorded baseline**: no parser/harness changes were retained, no new
> baseline numbers were accepted, and the temporary traces were deleted. The trace also showed that
> high-volume syscall data may cover only a short observed window, so any future implementation
> must report that window and trace overhead honestly. Stopped here at user request (2026-12-04).
>
> **Platform-baseline follow-ups (added 2026-12-05, after the 3-developer split):** the recorded
> baseline covers **macOS only**. T0.7 (Linux) and T0.8 (Windows) add per-platform baselines so every
> performance claim has a same-platform reference on all three developer machines.

**Size:** M · **Modules:** none (scripts + docs only) · **Blocks:** acceptance of every perf task

- [x] **T0.1** Create a benchmark script (repo root, e.g. `bench/measure.sh`) producing a TSV:
      startup time `main()` → first `eglSwapBuffers`, frame-time histogram (avg / 1% low / 0.1% low),
      and syscall counts (`dtruss` on macOS, `strace -c` on Linux) for `open`/`stat`/`epoll_ctl`/`poll`
      and `fdatasync`/`fsync`. Same MC version + same world seed + fixed 60 s fly-through path each run.
- [x] **T0.2** Record baseline numbers in `bench/baseline-<date>.md` on the unmodified build, and
      optionally a Tracy/Instruments capture of one frame and one chunk save.
      **Done 2026-12-04:** `bench/baseline-2026-12-04.md`, from a 90 s MC 1.21.114.1 menu-idle
      run on `c8de107`. No optional Tracy/Instruments capture was made.
- [x] **T0.3** Add a short "how to reproduce" note (build flags used — e.g. `USE_SNMALLOC=OFF`,
      `GAMEWINDOW_SYSTEM` value) so deltas are comparable.
- [x] **T0.4 (M)** Make the macOS runtime reproducible — **unblocks every macOS run and T0.2.**
      **Done 2026-12-04:** CMake sets `BUILD_RPATH` and automatically provisions the pinned,
      SHA-256-verified upstream v1.8.5 ANGLE frameworks for development builds. The script is
      idempotent, supports offline `--source-dir`, and validates arm64/x86_64. Verified: clean
      relink has exactly one `LC_RPATH`, a 90 s MC 1.21.114.1 run succeeds, and the user confirmed
      the game launches without a crash.
      **Modules:** superproject (`CMakeLists.txt`) + new script (e.g. `bench/fetch-angle-macos.sh`
      or `scripts/`) — no submodule changes needed.
      - (a) Superproject CMake: after `add_subdirectory(mcpelauncher-client)` (root
        `CMakeLists.txt:156`), set the client target's `BUILD_RPATH` to
        `@loader_path/../Frameworks` so the patched GLFW's leaf-name `dlopen("libEGL.dylib")`
        resolves. Verify with `otool -l` that `LC_RPATH` is present in the built binary.
      - (b) Provisioning script: fetch the ANGLE dylibs into `<build>/Frameworks/` from the pinned
        upstream `macos-builder` **v1.8.5** `Minecraft.Bedrock.Launcher.dmg`, after verifying its
        SHA-256 (`1faa08ed…f4`). Its universal frameworks cover arm64 and x86_64; `--archs`
        validates the build's requested architectures. Also provision
        `Frameworks/mvk-angle/{libEGL,libGLESv2,libMoltenVK}.dylib` + `MoltenVK_icd.json`.
        Document the offline `--source-dir "/path/to/Contents/Frameworks"` fallback.
      - (c) Script must be idempotent, skip download when the files are already present, and print
        the exact paths it used.
      - **Acceptance:** a fresh clone → configure → build → launch MC 1.21.114.1 works **without any
        manual `install_name_tool` or manual file copying**; `bench/README.md` documents the new
        step; x86_64 and arm64 both covered.
- [x] **T0.5 (S)** Record the actual baseline once T0.4 is in place: `bench/baseline-2026-12-04.md`
      with startup time, frame-time histogram, CPU-while-idle and syscall counts for MC 1.21.114.1,
      using `LABEL=baseline DURATION=90 GAME_DIR=… DATA_DIR=… CACHE_DIR=… BIN=<client>
      ./bench/measure.sh`. Include the exact git SHAs of every submodule so later deltas are
      attributable. **Done 2026-12-04:** startup proxy 1.14 s, full-run CPU 203.1%, final-30-s
      CPU 202.3%, all recursive SHAs and ANGLE hashes included. Frame-time histogram and macOS
      syscall counts are explicitly `n/a` (not captured by the external harness / dtruss not run).
- [x] **T0.6 (S)** Commit the pending `bench/measure.sh` + `bench/README.md` fix (dedicated
      `GAME_DIR`/`DATA_DIR`/`CACHE_DIR` env vars so paths with spaces survive as one argv element;
      `ARGS` remains for simple extras only). **Done in `e8bad62` (2026-12-03), pushed to `ng`.**
- [x] **T0.7 (M) — Owner: MAN Two** Record the **Linux** baseline: `bench/baseline-linux-<date>.md`
      with startup proxy, CPU-while-idle and `strace -c` syscall counts for MC 1.21.114.1 (and
      1.26.45.1 once T1.7a/b land), using the same build flags as the macOS baseline
      (`-DUSE_SNMALLOC=OFF`, `GAMEWINDOW_SYSTEM=SDL3`) and the same `LABEL`/`DURATION`/`GAME_DIR`
      env-var contract. Record every submodule SHA, as in the macOS baseline.
      **Done (MAN Two, 2026-12-16)** — `bench/baseline-linux-2026-12-16.md`: build matrix, process numbers, every hot-path number with a reproducing script, plus a headless X11 display (Xvfb + Mesa llvmpipe) the launcher now runs its whole startup on. The in-game metrics need the licensed APK; §5 of the document holds the commands.
- [ ] **T0.8 (M) — Owner: MAN WIN** Stand up the **Windows** toolchain (VS2022 + clang-cl + Windows
      SDK, CMake + Ninja, `GAMEWINDOW_SYSTEM=SDL3`, ARM64EC cross-tools) and record a Windows
      baseline (`bench/baseline-windows-<date>.md`) using ETW/WPR counters, since the external
      harness has no `strace`/`dtruss` equivalent there. Pin the ANGLE D3D11/12 artifact used and
      document the offline provisioning path, mirroring T0.4.

---

## MAN One — Wave 0 complete (2026-12-08, macOS/arm64)

All eight Wave 0 tasks landed as separate submodule commits + superproject pointer bumps on local
branches (`man-one/wave0` in `libc-shim`, `mcpelauncher-client` and the superproject). Nothing is
pushed yet — X.4's note about push credentials still applies, and per the cross-developer rules
MAN Two should spot-check the Linux side of the `libc-shim` changes before they go to `origin/ng`.

| Task | Submodule commit | What was actually verified |
| --- | --- | --- |
| X.2 | superproject `9759a1d` | wording now conditional on an index existing |
| T1.1a | superproject `b541bc5` → **reverted in `4f96bbd`** + client `52b5de8` | `ON` links and `operator new` reaches `snmalloc::CoreAllocator::small_alloc`; `OFF` builds with zero snmalloc symbols. **But `ON` crashes the game — see below** |
| T1.2a/b | libc-shim `e0a0ed9` | game launched and ran with them in (control run below) |
| T1.4a | libc-shim `a232c66` | game launched and ran with them in |
| T1.7b | libc-shim `c20edc7` | UND-symbol diff on both installed MC versions; `frexpl` checked bit-exact against a quad driven through v0 |
| T1.6a | client `70bef06` | game launched and ran with them in |
| T2.1b | client `68f455f` | game launched and ran with them in |

### Runtime verification, 2026-12-08 (macOS arm64)

Control run — everything above **except** the snmalloc default, i.e. `USE_SNMALLOC=OFF`,
MC 1.21.114.1, GLFW windowing, 45 s, same `GAME_DIR`/`DATA_DIR`/`CACHE_DIR` as the T0 baseline
(`bench/results/20261208-193716-verify-control-snmalloc-off/`):

```
startup_proxy_s  2.13
cpu_avg_percent  202.6
renderer         ANGLE (Apple, Apple M2, OpenGL 4.1 Metal - 91.7)
log_lines        4047
```

So the `libc-shim` and `mcpelauncher-client` changes do load the game. Only the menu was reached
(no world was opened — that needs a world selected), so "a world loads" is still unverified.

### T1.1a is reverted, not done

The same run with `USE_SNMALLOC=ON` aborts about 2 s after launch, inside `libEGL` during window
creation:

```
# 5  libsystem_malloc.dylib  malloc_report
# 6  libsystem_malloc.dylib  ___BUG_IN_CLIENT_OF_LIBMALLOC_POINTER_BEING_FREED_WAS_NOT_ALLOCATED
# 11 mcpelauncher-client     _glfwInitEGL
# 17 mcpelauncher-client     main
```

That is a cross-allocator free: the launcher's `operator new` lands in snmalloc while the host
side (ANGLE and the rest) still frees through `libsystem_malloc`. It is exactly the risk T1.1b
calls out, which is why **T1.1b is now the prerequisite for T1.1a** and the default is back to
OFF. The client-side CMake fix that `USE_SNMALLOC=ON` needed is kept.

Also worth recording: the `cannot locate symbol "glBindRenderbuffer"` line that appears in every
run, including both of these, is **pre-existing noise** — it is in the known-good
`bench/baseline-2026-12-04` logs too, and those boots render fine right past it.

Startup proxy is **not** comparable between this run (2.13 s) and the baseline (1.14 s): different
time of day, different run length, no warm/cold control. A real before/after needs both binaries
built back to back — see "What to do next".

> Superseded by the **Status report — 2026-12-03** above. Kept for history.

---

## MAN One — Wave 1: merge + everything past T1.7a (2026-12-10, macOS/arm64)

Starting state: `man-one/wave0` at `445387f`, everything local and unpushed.

### 1. Merged MAN Two's Wave 0 (`bc4dc03`)

`origin/man-two/wave0` (`d40af45`, MAN Two = Anuvab765) carries T1.3a, T1.5a, T1.5c, T1.7a, T1.6b,
T1.6c + their Linux tracker and environment notes. Neither side branched off the other, so the two
submodule pointers conflicted and were resolved to the *merge* commits that combine both branches:

| Submodule | Merge commit | Contents |
| --- | --- | --- |
| `libc-shim` | `282ecd6` | MAN One's T1.2a/b + T1.4a + T1.7b + MAN Two's T1.7a/T1.5c/T1.5a/T1.3a |
| `mcpelauncher-client` | `ddab00d` | MAN One's T1.6a + T2.1b + T1.1a fallout + MAN Two's T1.6b/T1.6c |

MAN Two's task branches were fetched from `Anuvab765/*` into `refs/remotes/man-two/*` in both
submodules so the merge is repeatable. `tasks.md` merged cleanly (their tracker section is now in
this branch) and `CMakeLists.txt`/`AGENTS.md` needed no conflict resolution (MAN Two touched
neither; the only AGENTS.md difference was the base `ng` text that X.2 had already replaced).

### 2. The macOS spot-check found two real bugs in T1.7a (rule 2 pays off again)

The merged tree did **not** run the game on macOS: MC 1.21.114.1 aborted with SIGSEGV inside
`google_breakpad` right after `setCachedDeviceId`. Bisected to T1.7a (`ee1f28a`), then to the exact
lines. Both bugs would have hit Linux at game runtime too — MAN Two's runtime testing only ever
exercised their own `bench/tests` binary, never the real game.

1. **Build break (`bd66088`)**: the macOS SDK declares `sigemptyset`/`sigfillset`/`sigaddset`/
   `sigdelset`/`sigismember` as function-like macros over the *host* `sigset_t`; on glibc they are
   plain functions. `pthreads.h`'s declarations did not parse and the conversion helpers could not
   call the real libSystem functions. Fixed by dropping the macros in `pthreads.h` (the same trick
   `common.cpp` already used via lambdas). Only `pthreads.cpp`/`common.cpp` include that header.
2. **Runtime stack smash (`4379774`)**: `sigemptyset`/`sigfillset` and the `pthread_sigmask`/
   `sigprocmask` oldset conversion memset the full 128-byte bionic `sigset_t`, but the game's
   `sigset_t` on this path is smaller — the memset smashed the caller's frame. Proven by
   bisection: restricting the writes to the first 8 bytes boots the game, 128 bytes kills it. Android
   only defines signals 1..64 (SIGRTMAX), which fit in the first word on LP64 / first two on ILP32, so
   only that prefix is written now and the signo bound checks are clamped to 64. Verified: 1.21.114.1
   boots with 0 SIGSEGV, Breakpad and the GL renderer lines present.

### 3. T1.7c — the mvk-angle path is reachable (`b13b955`)

`elg_lib` did have a consumer after all: the patched GLFW defines it (and `gles_lib`) as strong
symbols and dlopens them, so the weak definitions in `main.cpp` do override them — the audit's
"no consumer" conclusion came from not being able to see the fetched GLFW. What was genuinely missing
is `gles_lib`: without it the ES path kept the Metal `libGLESv2.dylib`, and because GLFW matches the
two sonames' "lib" prefixes against each other, a mixed EGL/GLES pair failed to load a client library
at all. Both are overridden together now, gated on all three mvk-angle files existing so a partial
provisioning falls back to the Metal pair as a whole.

**Verified with 1.26.45.1** (`bench/results`-style 45 s run): the launcher logs the mvk-angle paths,
MoltenVK 1.4.1 initializes on the Apple M2 and creates 3 swapchain images — the ANGLE-Vulkan path
runs instead of being dead code. 1.26.45.1 still does not reach the menu; that is now **T1.7d**.

### 4. T2.1a — backend per build (`1eacd48`), T2.1c — V8 JIT probe (`fae6388`)

- T2.1a: `vulkan` for the mvk-angle build, `metal` for the Metal ANGLE fallback,
  `MCPELAUNCHER_ANGLE_PLATFORM` as the debug/fps override. Sequenced after T1.7c as the correction
  note required — the env var is no longer tuned against the wrong binary.
- T2.1c: the launcher probes for MAP_JIT instead of assuming the entitlement, so unsigned builds stay
  `--jitless` and signed ones get the JIT; `macos-jit.entitlements` is provided for packaging.
  Verified with an ad-hoc-signed build: JIT enabled, 60 s run, no crash.

### 5. T2.3a — macOS half (`d7ceb46` in `game-window`)

A clean `GAMEWINDOW_SYSTEM=SDL3` build needed one fix: SDL3's video and hidapi objects reference
IOKit (and GameController) on macOS, which the GLFW backend never pulled — the client did not link.
With that fixed a fresh configure + build succeeds and **MC 1.21.114.1 boots and renders on the SDL3
window backend** (3612 log lines, 0 SIGSEGV, gamepad mappings load, ANGLE unchanged). The interactive
pass (keyboard/mouse/gamepad, DPI/resize, text input) still needs the user's machine; the Linux half
is MAN Two's.

### Push status (2026-12-27, all pushed)

- **Superproject:** `man-one/wave0` is pushed to `Tushar04-Master/mcpelauncher-mankind`
  (`af0b35b..3ca3ec6`) — the merge of MAN Two's second wave (`0b4389c`) plus this wave's work.
- **Submodules** (each `man-one/wave0` pushed to its `Tushar04-Master` fork, matching the pointers
  recorded in `3ca3ec6`): `libc-shim@1713453` (T1.5b slab pool + T1.1b allocator hooks),
  `mcpelauncher-client@82cbba4` (T1.1b hook install), `game-window@4bc705a` (T2.3b SDL3 default),
  `epoll-shim@dbd7866` (T3.2a). The `Tushar04-Master/epoll-shim` fork did not exist yet and was
  created from `minecraft-linux/epoll-shim` for this push; the other three forks already existed
  from the 2026-12-10 wave. A fresh clone of the superproject composes: `.gitmodules`' relative
  URLs (`../<name>.git`) land on these forks, which carry `man-one/wave0`.
- The submodules keep their upstream `origin` and a `fork` remote (`mcpelauncher-client` also has
  MAN Two's `man-two` remote). MAN Two can `git fetch` this wave's branches from the forks.
- **Not pushed / needs the user:** the `mcpelauncher-http` crate is committed but the Rust build
  artifacts (`target/`) are git-ignored; nothing there needs pushing. The remaining T3.3b step
  (caller migration) and the user-credential items are tracked in "What to do next".

<details><summary>Earlier push status (2026-12-10)</summary>

- **Superproject:** `man-one/wave0` was pushed to `Tushar04-Master/mcpelauncher-mankind`
  (`445387f..dbbe478`).
- **Submodules:** `Tushar04-Master/{libc-shim,mcpelauncher-client,game-window}` forks were created
  from the upstream repos (they did not exist, which is why `.gitmodules`' relative URLs
  (`../libc-shim` ...) could not resolve) and each `man-one/wave0` branch is pushed there.
- **Pushed SHAs then:** `libc-shim@4379774`, `mcpelauncher-client@fae6388`, `game-window@d7ceb46`.

</details>

**Done so far:**
- Toolchain on this macOS machine (Homebrew): cmake 4.5.1, ninja 1.13.2, Qt 6.12 (full).
- Initialized the previously-missing submodules: `sdl3`, `imgui`, `mcpelauncher-webview`.
- T0.1/T0.3: `bench/measure.sh` + `bench/README.md` created (metrics + honest limits, macOS/Linux
  usage, per-task metric map); `bench/results/` is git-ignored.
- Build attempts (client-only config) surfaced three environment facts to carry forward:
  1. CMake 4.x rejects old `cmake_minimum_required` in submodules → always configure with
     `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`.
  2. `mcpelauncher-webview` hard-requires **Qt5 + QtWebEngine** (`find_package(Qt5 ... WebEngineWidgets)`
     in its CMakeLists), so the Qt6-only toolchain cannot build `BUILD_UI=ON` → use `-DBUILD_UI=OFF`
     (client-only) for now; porting webview to Qt6 is a candidate follow-up task.
  3. **Blocker (unresolved, by decision):** `mcpelauncher-errorwindow` has all 8 files staged for
     deletion in its submodule working tree (pre-existing state). Root `CMakeLists.txt:158-159`
     requires it for any `BUILD_CLIENT` build, so configure fails ("does not contain a
     CMakeLists.txt"). User decision 2026-12-01: leave the submodule untouched → T0.2 (baseline)
     cannot be recorded and no green build exists until this is resolved.

**Next steps (when unblocked), in order:**
1. ~~Resolve the `mcpelauncher-errorwindow` submodule state~~ → **done 2026-12-03** (worktree
   restored, index untouched; a green build now exists).
2. ~~Record the baseline (T0.2)~~ → **now tracked as T0.5 → T0.2**, gated on **T0.4**
   (reproducible macOS runtime) so the numbers are attributable.
3. Milestone A quick wins in order: **T1.2 → T1.6a → T1.4 → T1.3 → T1.6b → T1.6c** — one submodule
   commit + pointer bump each; user smoke-tests each batch (build + micro-bench done here).
4. T1.5a (Linux pthread work): exact build/test commands prepared for the user's Linux machine.

## Phase 1 — Immediate high-impact optimizations

### T1.1 Allocator unification (plan §1.1) — XL, split into 3 commits

**Modules:** superproject (`CMakeLists.txt`), `libc-shim` (+ later `mcpelauncher-client`)

- [x] **T1.1a (S)** — **Owner: MAN One** — Flip `option(USE_SNMALLOC ...)` default to `ON` in root `CMakeLists.txt`
      (line 85) and confirm a clean build both with and without (`-DUSE_SNMALLOC=OFF` must still work —
      it is the fallback path). Verify `ext/snmalloc.cmake` is picked up and the static lib links.
      **Re-done 2026-12-27 on top of T1.1b** — the default is ON again, but the integration is no
      longer the global `operator new` override: T1.1b's hooks route only the *game's* allocator
      imports to snmalloc, so the T1.1a crash class (launcher pointers freed by host dylibs through
      libsystem) cannot recur. `OFF` still builds and runs (verified: 45 s menu run on the hook
      trampolines, behavior-neutral). Outstanding from the original acceptance: the world
      save/load cycle check needs a user session (see "What to do next").
      **Blocked 2026-12-08 — blocked on T1.1b, not on the build.** The build half is genuinely done:
      `USE_SNMALLOC=ON` could not configure at all until two client-side fixes (submodule commit
      `52b5de8`, kept) — `mcpelauncher-client` mixed the plain and keyword forms of
      `target_link_libraries` (CMP0023), and snmalloc 0.6.1's `Config::Backend::template
      get_metaentry(...)` trips clang's `-Wmissing-template-arg-list-after-template-kw` (the keyword is
      redundant, so only that one warning is silenced, and only for `override/new.cc`). With those,
      `ON` links and `operator new` really lands in `snmalloc::CoreAllocator::small_alloc`, and `OFF`
      builds with zero snmalloc symbols. `ext/snmalloc.cmake` is header-only
      (`SNMALLOC_HEADER_ONLY_LIBRARY`), so there is no separate static library to link.
      **The run half fails:** with `ON`, MC 1.21.114.1 aborts ~2 s in inside `libEGL` with
      `___BUG_IN_CLIENT_OF_LIBMALLOC_POINTER_BEING_FREED_WAS_NOT_ALLOCATED` — a pointer is freed by
      whichever of snmalloc/libsystem_malloc did not allocate it. That is exactly the cross-allocator
      risk T1.1b has to settle first, so the default is back to `OFF` (revert in `4f96bbd`). Re-do
      T1.1a once T1.1b lands. **Do not re-flip the default before T1.1b's ownership rules exist.**
- [x] **T1.1b (L)** — **Owner: MAN One** — Route game C allocations to snmalloc: in `libc-shim/src/common.cpp`
      `add_malloc_shimmed_symbols` (line 632, registered at 1162), map `malloc`, `calloc`, `realloc`,
      `free`, `memalign`, `posix_memalign` (and check what `malloc_usable_size`/`mallinfo` do) to
      snmalloc entry points instead of `::malloc`-family.
      - **Risk to resolve first (design spike, S):** cross-allocator frees. Game code and host code
        (JNI strings, `fake_*` layers, `libc-shim` internals) currently share one heap; any buffer
        allocated on one side and freed on the other breaks under split allocators. Inventory
        cross-boundary transfers (e.g. `FakeAssetManager` buffers, JNI `GetStringUTFChars`, thread
        start args) and either keep those on host `::malloc` or route *all* of them uniformly.
      - Add `static_assert`s on sizes; add a debug-only "freed with wrong allocator" canary run.
      **Done 2026-12-27 (macOS/arm64).** Design (the spike's conclusion, matching the suggested
      ownership rule): **no global allocator override at all.** `libc-shim` gained a
      `shim::allocator_hooks` indirection (public in `<libc_shim.h>`): every malloc-family entry of
      the shim tables now goes through a trampoline that reads `g_allocator_hooks`, whose default is
      byte-for-byte the old host `::malloc` family. The `USE_SNMALLOC` client build compiles
      snmalloc's `override/malloc.cc` with `SNMALLOC_STATIC_LIBRARY_PREFIX=snmalloc_` (the prefixed
      C surface: `snmalloc_malloc` & co — `malloc_usable_size` included; `mallinfo` stays the
      existing stub, snmalloc has none) and installs them via `set_allocator_hooks` at the top of
      `main()`. The old `override/new.cc` global operator-new override — the T1.1a crash cause — is
      **removed**; the game's `_Znwj`/`_ZdlPv` resolve through the same table, so game C++ joins the
      game C heap, while host code keeps libsystem_malloc. Cross-boundary inventory (spike): JNI
      strings/byte arrays and `FakeAssetManager`/AAsset buffers are host-allocated **and**
      host-freed (the game never frees them), thread args are game-allocated and game-freed, audio
      buffers are host-only — no legitimate transfer crosses the ownership line; the canary is the
      empirical backstop. **Canary:** `MCPelauncher_ALLOC_CANARY=1` tracks every live snmalloc
      pointer in a set; a game `free()` of a pointer snmalloc did not allocate (a host buffer
      crossing inward) prints the offending pointer and aborts. The reverse crossing (host `::free`
      on a game pointer) is caught by libsystem's own `___BUG_IN_CLIENT_OF_LIBMALLOC_...` check —
      that is how T1.1a was caught. **Verified:** `USE_SNMALLOC=ON` builds clean; MC 1.21.114.1
      boots and runs 60 s (the old crash died ~2 s inside libEGL); a `sample` of the running
      process shows the game's allocations landing in `snmalloc::CoreAllocator::small_alloc_slow` /
      `BackendAllocator::alloc_chunk`; a 50 s canary run reports **zero** boundary violations
      (5743 log lines, game fully up). `OFF` still builds and runs (45 s, behavior-neutral
      trampolines). Rule 2: MAN Two to spot-check the Linux build (`OFF` and `ON`) — the hooks are
      platform-neutral but the table rewiring touches every platform.
- [x] **T1.1c (M)** — **Owner: MAN One** — Release flags: enable `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON` and baseline
      ISA flags (`-march=x86-64-v2` on Linux x86_64; `-mcpu=apple-m1` on macOS arm64) — gated so
      generic/distro builds can still target baseline. Measure with T0 (startup target: >30% combined
      with T1.6).
      **Done 2026-12-27 (macOS/arm64).** The Linux `-march` half and the LTO switch were MAN Two's
      (T3.1c, `MANKIND_LTO`); the macOS half adds the gated `-mcpu=apple-m1` baseline to the same
      `MANKIND_LTO` option (arm64 macOS only, `check_cxx_compiler_flag`-guarded, never on the `-m32`
      / Intel / Linux paths), so `-DMANKIND_LTO=OFF` still produces a fully generic build. Apple
      clang already honoured MAN Two's `-flto=thin` on macOS. **Measured back-to-back per the
      "what to do next" protocol** (same source state, two clean build dirs, `MANKIND_LTO=OFF` vs
      `ON`, 2×60 s menu-idle runs each, interleaved to cancel drift; `bench/results/*t1.1c-*`):
      startup proxy OFF 4.35/2.16 s vs ON 3.17/2.12 s (cold/warm — the cold-run edge is within
      run-to-run variance, the warm runs are a wash), CPU unchanged (~195–202 % both), and the
      binary **shrinks 13.9 %** (10,071,728 → 8,676,064 bytes) from ThinLTO. **Honest verdict:**
      the flags are a clear win on size and are startup/CPU-neutral here — the >30 % startup target
      was always "combined with T1.6", and a menu-idle launch is dominated by asset I/O, not by the
      launcher's own codegen, so no flag-only startup win was fabricated. Acceptance ("not worse in
      any config") is met; the world save/load cycle check still needs a user session.
- **Acceptance:** T0 startup + frame-time not worse in any config; MC 1.16-era and current version both
  run a world save/load cycle without heap corruption.

### T1.2 macOS disk I/O: drop `F_FULLFSYNC` (plan §1.2a) — S

**Modules:** `libc-shim`

- [x] **T1.2a** — **Owner: MAN One** — In `libc-shim/src/common.cpp:451` (`shim::fdatasync`, currently `::fcntl(fildes,
      F_FULLFSYNC)`), replace with `::fsync(fildes)` as the default.
      **Done 2026-12-08 (macOS arm64).**
- [x] **T1.2b** — **Owner: MAN One** — Gate strict durability behind an env var (e.g. `MCPelauncher_FULL_FSYNC=1`) restoring
      `F_FULLFSYNC`; document in README or launcher help. Match on the env var once at first use, not
      per call. **Done 2026-12-08:** `MCPelauncher_FULL_FSYNC` re-enables `F_FULLFSYNC` when set to
      anything other than `0`/`false`/`off`, read once through a function-local static so the hot path
      is a single check. **Done 2026-12-27:** the documentation half landed too — `bench/README.md`
      gained a "Launcher runtime env vars" section (`MCPelauncher_FULL_FSYNC`, plus
      `MCPELAUNCHER_ANGLE_PLATFORM` from T2.1a).
- **Acceptance:** T0 chunk-save latency trace shows the 10–50 ms flush spikes gone (metric:
  `fdatasync`/`fsync` wall time); note the durability trade-off in the commit message.

### T1.3 Zero-allocation path rewriting (plan §1.2b) — M

**Modules:** `libc-shim`

- [x] **T1.3a** — **Owner: MAN Two** — Refactor `iorewrite0` in `libc-shim/src/iorewrite.h:5-19`: stack buffer
      (`char[PATH_MAX]`) or `std::string_view` fast path when no prefix in
      `shim::rewrite_filesystem_access` matches; only heap-allocate on an actual rewrite hit.
      The two-arg variant (`iorewrite.h:35`) and the `org(...)` wrappers at lines 24/35 must keep
      returning valid `const char*` lifetimes — watch dangling views.
      **Done (MAN Two, 2026-12-10)** — libc-shim @ `94a9b33`; 14 checks, the fast path went from 1000 allocations per 1000 calls to 0.
- **Acceptance:** T0 `open`/`stat` syscall path shows no heap allocations (Instruments alloc trace
  or `strace`-independent malloc counter); no behavior change for rewritten prefixes.

### T1.4 errno translation hot path (plan §1.2c) — S

**Modules:** `libc-shim`

- [x] **T1.4a** — **Owner: MAN One** — In `libc-shim/src/errno.h` (around lines 48–67): remove `try/catch` and the RAII
      `make_destroy_invoker` from the noexcept C wrappers (`read`, `write`, `close`, `lseek`);
      translate errno only when the host call returns `-1`.
      **Done 2026-12-08:** translation is now keyed off the return type (NULL for pointers, -1 for
      integrals, always for the `strto*` floating-point family which reports errors only through errno),
      with a void branch added so wrapped void functions still compile.
- **Acceptance:** builds clean with `-fno-exceptions`-ish assumptions intact; T0 frame-time smoke.

### T1.5 pthread / concurrency hot path (plan §1.3) — L

**Modules:** `libc-shim`

- [x] **T1.5a (M, Linux)** — **Owner: MAN Two** — In-place `pthread_mutex_t`: store Linux's 40-byte
      `::pthread_mutex_t` directly inside `bionic::pthread_mutex_t` (`int32_t data[10]`), see
      `libc-shim/src/pthreads.h:90-116` + `pthreads.cpp:307-346`. Removes a `malloc` + indirection
      per lock/unlock. `static_assert(sizeof(::pthread_mutex_t) <= sizeof(bionic::pthread_mutex_t))`.
      Check `PTHREAD_MUTEX_INITIALIZER`-style constants and cond/rwlock interplay.
      **Done (MAN Two, 2026-12-10)** — libc-shim @ `5705a5e`; 59 checks, no malloc/free per mutex, in-place on Linux.
- [x] **T1.5b (M, macOS)** — **Owner: MAN One** — `sizeof(::pthread_mutex_t) == 64` > 40 bytes, so in-place doesn't fit:
      replace per-mutex `malloc`/`free` with a lock-free slab pool of 64-byte slots. Same for cond
      vars if the same pattern exists.
      **Done 2026-12-27 (macOS/arm64)** — libc-shim @ `c58e60f`. Payloads (mutex 64 B + cond 48 B
      share a 64 B slot class; the rwlock is 200 B on arm64 and gets a 208 B class) are recycled out
      of 64 KiB chunks; lock/unlock never touch the pool. **Deviation, recorded deliberately:** the
      freelist is a test-and-test-and-set spinlock, not the literally-lock-free version-tagged Treiber
      stack the task text imagined — the tagged stack is not airtight (a thread descheduled for
      milliseconds between its head load and CAS can see a 16-bit tag wrap and be handed the same
      slot twice = silent corruption), while the spinlock's critical section is two pointer writes,
      correct under every interleaving, and reinitializable in the fork() child (`pthread_atfork`;
      `fork` is a shimmed symbol). Linux keeps the T1.5a in-place path untouched.
      `bench/tests/run-mutex-pool-test.sh`: 32 checks — payload uniqueness/alignment/stability, the
      lazy static initializer under an 8-thread race, normal/recursive/errorcheck semantics (Darwin
      reports EDEADLK, not EPERM — translated to bionic's 35), cond producer/consumer, rwlock
      exclusion, recycling (5000 init/destroy cycles, zero new chunks), 8×3000-iteration concurrent
      churn with the outstanding counter back to 0, and a fork() child that keeps working. MC
      1.21.114.1 boots and runs 45 s with the pool active (rule-2 Linux spot-check: the code is
      `#ifdef __APPLE__`, so MAN Two should confirm the no-op compile on his side).
- [x] **T1.5c (S)** — **Owner: MAN Two (futex) + MAN One (macOS ulock_wait)** — `shim::pthread_once` (`pthreads.cpp:498-512`): replace the
      `std::this_thread::yield()` spin at line 511 with `::pthread_once` semantics or a futex/ulock
      wait (`ulock_wait` on macOS / `futex` on Linux).
      **Done (MAN Two, 2026-12-09)** — the futex path is in libc-shim @ `f60c4eb` (wait phase 1.3% of one core); the macOS `ulock_wait` half is MAN One’s.
- **Acceptance:** stress test — world load + 10-min gameplay + world save on both platforms;
  T0 `open`/frame-time unaffected; no deadlocks (watch `THREAD_Mover` interaction in
  `mcpelauncher-client/src/thread_mover.cpp`).

### T1.6 Asset loading & event loop (plan §1.4) — M

**Modules:** `mcpelauncher-client`

- [x] **T1.6a (S)** — **Owner: MAN One** — `fake_assetmanager.cpp:61`: `ret->buffer = content;` → `ret->buffer =
      std::move(content);` (verify `AAsset` lifetime — buffer must outlive the asset handle).
      Follow-up: mmap large read-only assets instead of heap copies (size threshold, e.g. >1 MB).
      **Done 2026-12-08, including the follow-up:** assets ≥1 MB are mapped read-only, sharing one
      open/fstat with the read fallback so small assets keep their old syscall count. The mapping is
      restricted to `size % pagesize != 0`, which is what guarantees a readable zero byte right after
      the data and therefore keeps `AAsset_getBuffer` null terminated like the heap path; page-aligned
      files would need a page past EOF (SIGBUS) and fall back to the read.
- [x] **T1.6b (M)** — **Owner: MAN Two** — `fake_looper.cpp:126-156` `FakeLooper::pollAll`: replace the per-FD
      `poll(&f, 1, 0)` loop at line 145 with one `poll(fds.data(), fds.size(), 0)` per call, then
      dispatch ready FDs. Preserve `ALooper_pollAll` callback semantics (`jni_support.cpp:340`
      drains with timeout 0 — must not block).
      **Done (MAN Two, 2026-12-11)** — client @ `1a0834a`; 16 checks plus a differential check against the old per-fd loop; one poll() per loop iteration, 4.0x faster.
- [x] **T1.6c (M)** — **Owner: MAN Two** — `jni/sdl3audio.cpp:39-50`: replace the `sleep_for(1ns)` spin (lines 40/49) with
      an adaptive sleep or a pull-based SDL3 audio stream callback, matching the pattern in
      `fake_audio.cpp` (~line 113).
      **Done (MAN Two, 2026-12-11)** — client @ `ca4c903`; 15 checks; the wait costs 300-500x less CPU for the same wall time.
- **Acceptance:** T0 startup target (>30% with T1.1) and CPU-while-idle-in-menu drops measurably
  (audio thread no longer spins).

### T1.7 MC 1.26+ runtime compatibility (new — 2026-12-03) — M

**Modules:** `libc-shim` (+ `mcpelauncher-client` for the ANGLE path)

*Why:* MC 1.26.45.1 (and later) cannot be loaded by this launcher at all — the linker fails with
`cannot locate symbol "pthread_sigmask"`. The **official upstream app fails the same way**, so this
is an upstream gap, not a local regression. A full UND-symbol diff (1.21.114.1 = 874 vs
1.26.45.1 = 1026 symbols) shows the gap is narrow: everything else new in 1.26 is supplied by the
game's own bundled libs (`libHttpClient.Android.so`, `libPlayFabMultiplayer.so`,
`libc++_shared.so`, `libfmod.so`).

- [x] **T1.7a (S)** — **Owner: MAN Two** — Implement and register `pthread_sigmask` in `libc-shim/src/pthreads.cpp`
      (alongside the other `add_pthread_shimmed_symbols` entries, registered at `pthreads.cpp:534-601`).
      - **Constraint:** libc-shim's existing signal shims (`signal`, `sigaction`, `sigprocmask`,
        `sigemptyset`, `sigfillset`, `sigaddset`) are **deliberate no-op stubs**
        (`libc-shim/src/common.cpp:855-899`) because of upstream issue #9 (stack corruption).
        `pthread_sigmask` must therefore be implemented **without** reintroducing that bug: prefer a
        thin wrapper over the host's `::pthread_sigmask` (present in macOS libSystem and glibc) that
        only translates the `how` argument and the `sigset_t` representation, rather than touching
        the real signal-disposition machinery.
      - Note the Android/bionic `sigset_t` layout differs from the host's → a naive cast corrupts
        the set. Add a `static_assert` on the sizes and a conversion helper (mask words by
        `sizeof`/bit width), and verify with a test that sets and restores the mask.
      **Done (MAN Two, 2026-12-09)** — libc-shim @ `ee1f28a`; 32 checks. MC 1.26.45.1 could not load before it.
- [x] **T1.7b (S)** — **Owner: MAN One** — Make `ldiv` and `frexpl` reachable in the linker's `"libc.so"` namespace.
      **Done 2026-12-08 (macOS arm64):** both are registered in `add_stdlib_shimmed_symbols` /
      `add_math_shimmed_symbols`. Confirmed against `libminecraftpe.so` that they really are UND from the
      **LIBC** namespace and that the prebuilt bionic `libc.so` provides neither. `ldiv` is a plain
      forward (Android and host agree on the 16-byte `ldiv_t` returned in x0/x1 — verified at the one
      call site, `webrtc::Event::Wait`), with `static_assert`s on the layout.
      `frexpl` is **not** a plain forward on Apple arm64 and could not be: disassembly of its single
      caller (`absl::str_format_internal::ConvertFloatImpl<long double>`) shows the 128-bit quad passed
      in q0 with the `int*` in x0 and the result read back from q0, while macOS's `long double` is a
      plain double — so registering the host symbol would have read the exponent pointer out of x1.
      The shim moves the quad through v0 (`umov`/`ins`) and runs binary128 `frexp` on the bit pattern.
      Verified bit-exact by driving v0 directly: normals incl. negatives, smallest normal, four
      subnormal magnitudes, zero, inf and nan.
      Both exist in macOS libSystem but are not registered by libc-shim. Add thin shims (or register
      the host implementations the same way `libm` is registered in
      `mcpelauncher-core/src/minecraft_utils.cpp:53-64` → `HybrisUtils::loadLibraryOS`) — prefer the
      shim path so behaviour matches on Linux too.
      - **Verification method:** re-run the UND-symbol diff
      (`xcrun llvm-objdump -T` on the stripped `libminecraftpe.so`; `nm`/`dyld_info` do not work on
      it) and confirm zero new plain-C symbols are unresolved for 1.26.45.1.
- [x] **T1.7c (M)** — **Owner: MAN One** — Make the MC ≥ 1.26.10 ANGLE/Vulkan path actually reachable.
       **Done 2026-12-10 (macOS/arm64).** `elg_lib` was only half of the wiring: the patched GLFW also dlopens a `gles_lib`
       for ES contexts and matches the two sonames' "lib" prefixes against each other, so an EGL/GLES pair from
       different ANGLE builds either failed to load a client library or silently used the Metal GLES. Both are
       overridden now (and all three mvk-angle files must exist, or the Metal pair stays as a whole). Verified with
       1.26.45.1: the launcher picks up the mvk-angle paths, MoltenVK 1.4.1 initializes on the Apple M2 and creates
       3 swapchain images — the path is reachable instead of dead code. A 1.26 menu still waits on T1.7d.
      `mcpelauncher-client/src/main.cpp:250-275` already sets `ANGLE_DEFAULT_PLATFORM=vulkan`,
      `VK_ICD_FILENAMES` and the weak `elg_lib` (`main.cpp:100`, `:257`) to point at
      `…/Frameworks/mvk-angle/` (ANGLE-Vulkan + MoltenVK 1.4.1 — verified working: *"Created 3
      swapchain images … Built-in Retina Display"*), **but `elg_lib` has no consumer anywhere in the
      tree** → the ANGLE actually loaded is the rpath-resolved `Frameworks/libEGL.dylib` (Metal
      build). Decide and implement how the GLFW EGL context is pointed at the mvk-angle build for
      1.26+ (e.g. load `mvk-angle/libEGL.dylib` explicitly via `elg_lib` in the game-window/GLFW
      layer, or set `DYLD`/rpath per version). Coordinate with **T0.4b** (which provisions the
      mvk-angle files) and **T2.1a**.
- **Acceptance:** MC 1.26.45.1 boots to the main menu in our build with the Vulkan/MoltenVK ANGLE
  path, logs no `cannot locate symbol` errors, and renders (compare the `Renderer`/`Version` lines
  against the official app). The upstream app's failure on the same version is documented as the
  reference "before" state.

- [x] **T1.7d (S, new 2026-12-10)** — **Owner: MAN One (first pass) + whoever has linker insight** — The
      `libPlayFabMultiplayer.so` ELF constructor crashes the Android-style loader during the second
      `dlopen` of MC 1.26.45.1. Facts: the first attempt fails on `glBindRenderbuffer` (known noise, also on
      1.21 where the retry succeeds), the retry loads `libc++_shared`/`libpairipcore`/`libsqliteX` and then
      SIGSEGVs inside `soinfo::call_constructors` for `libPlayFabMultiplayer.so`. Under lldb the first bad
      access is `EXC_BAD_ACCESS (code=1, address=0x404910)` — the guard/lazy-init pattern at
      `libPlayFabMultiplayer.so+0x3ff944` jumps through a GOT slot that still holds the raw 0x404910
      instead of a resolved address, i.e. an unresolved lazy-binding relocation for this library. The
      game's own lib only has 31 imports (`__assert2`, `__cxa_atexit`, zlib, `memfd_create`,
      `__system_property_get`, `modf`, `pow`, `dl_iterate_phdr`, string helpers), so the missing piece
      is narrow. It was not reachable before T1.7a (which supplied `pthread_sigmask`) — it is the 1.26
      blocker that T1.7a/T1.7b/T1.7c exposed.
      - **Acceptance:** MC 1.26.45.1 reaches the main menu on macOS (then repeat on Linux), or the exact
        missing reloc/symbol is named and recorded as an upstream gap.
      **Diagnosed 2026-12-27 — the game file is corrupt, not a loader gap (acceptance "or" branch met).**
      Full ELF analysis of `versions/1.26.45.1/lib/arm64-v8a/libPlayFabMultiplayer.so` (4,344,064 bytes,
      md5 `1ff40c1d1ba9faabb840dd9eb8cd4147`): its `.plt` has 176 stubs, and **135 of them load a
      `.got.plt` slot that has no relocation of any kind** (not in `.rela.plt`'s 42 JUMP_SLOTs, not in
      `.rela.dyn`). Those slots keep their file-time prefill `0x404910` — the head of `.plt`, the
      resolver trampoline — so the first call through any of them branches to the raw file value and
      dies: exactly the recorded `EXC_BAD_ACCESS address=0x404910`. The called stub (`0x4053b0`, slot
      `0x4163c8`) has three call sites (`0x3ff954`, `0x3ffff0`, `0x3ffffc`, reached during library
      init); all 135 dangling stubs are called thousands of times across `.text` (up to 858 calls for
      one), so **no ELF loader can run this file** — a legitimate toolchain never emits a PLT stub
      without its relocation. Control: every sibling library in the same directory scores 0 dangling
      stubs (`libminecraftpe.so` alone has 45,820 stubs, all bound; same for 1.21's), and a clean
      build of the same library sitting in `~/Library/Application Support/mcpelauncher/mods/
      mcpelauncher-updates/1.26.45.1/arm64-v8a/patches/` (32 MB, statically linked libc++, 527
      JUMP_SLOTs, 0 dangling, all of the corrupt file's exports present) **loads and runs its
      constructors fine** — verified by swapping it into an APFS clone of the version dir
      (`bench/results/20261227-173907-t1.7d-clean-playfab-lib`): the loader crash is gone and the game
      advances deep into initialization. Note the library is a hard `DT_NEEDED` of `libminecraftpe.so`
      — removing it makes the whole load fail ("please reinstall"), so it cannot be skipped.
      **Fix (user action, game data not repo):** reinstall/repair MC 1.26.45.1 or copy the clean build
      over the corrupt one. Diagnosis tooling kept at `bench/tests/check-elf-dangling-stubs.py`.
      The next crash with the clean build is a separate issue: **T1.7e**.

- [ ] **T1.7e (M, new 2026-12-27)** — **Owner: MAN One** — With a *clean* `libPlayFabMultiplayer.so`
      (see T1.7d), MC 1.26.45.1 now dies during PlayFab init with an uncaught
      `std::__ndk1::bad_function_call` (calling an empty `std::function`), then a secondary SIGSEGV
      inside the abort path (`shim::android_set_abort_message` → `fprintf` → signal 11; the crash
      handler's own backtrace machinery also shows `__llvm_libc::printf_core` from the prebuilt
      bionic `libc.so` in the mix). Trace: `bench/results/20261227-173907-t1.7d-clean-playfab-lib`
      (frames: PlayFab `+0x3a2de0`/`+0x3a2708`/`+0x3a25c8`/`+0x3c5c84` under `libminecraftpe.so`
      init). Two suspects, to be told apart under lldb: (a) the clean build statically links libc++
      and exports 729 `__ndk1` symbols into the global group — objects (e.g. `std::function`
      callbacks) crossing the game/PlayFab boundary may mix the two libc++ runtimes; (b) a
      platform-dependent init step silently no-ops in our shim environment, leaving a callback
      unset that PlayFab then calls. Also worth fixing regardless: the abort path must not
      secondary-crash (the shim's abort/fprintf handling).
      - **Acceptance:** MC 1.26.45.1 reaches the main menu on macOS with the clean PlayFab library
        (then repeat on Linux), or the throwing `std::function` and its unset condition are named.
      **Investigated 2026-12-27 — reproduced and characterized, but the exact throw site needs
      tooling this session's lldb cannot reach; left open with the obstacle documented.** The crash
      reproduces deterministically with the clean library swapped into an APFS clone of the version
      dir (~7 s in, during `libminecraftpe.so` init → PlayFab ctor): `libc++abi: terminating due to
      uncaught exception of type std::__ndk1::bad_function_call`, then `Signal 11`. The recorded
      `+0x3a25xx` frames are libc++abi's *terminate* path (`_ZSt11__terminatePFvvE`,
      `demangling_terminate_handler`), not the throw. **The obstacle:** the clean library is loaded
      by the Android-style linker at a custom address with its *own* bundled libc++/libc++abi, so
      (1) `std::__ndk1::__throw_bad_function_call` is inlined at the call site (a symbol breakpoint
      resolves to 41 locations but never fires), and (2) a `__cxa_throw` breakpoint resolves to the
      *system* `libc++abi.dylib`, while the game's `libc++_shared` / PlayFab's static libc++ throw
      through their own copy — and lldb does not track the custom-linker images for in-image symbol
      breakpoints. Catching the throw therefore needs either the `mcpelauncher_linker_notifylldb`
      hook to register the loaded images so lldb can break on their bundled `__cxa_throw`, or a
      base+offset breakpoint computed from the `notifylldb` load address. **Leading hypothesis
      (unchanged):** dual-libc++ interposition — the clean build statically links libc++ and exports
      729 `__ndk1` symbols into the global group, so an `std::function`/callback crossing the
      game↔PlayFab boundary is checked/called against the wrong runtime and reads as empty; the
      alternative is a platform-dependent PlayFab init step that no-ops in the shim environment and
      leaves a callback unset. The abort-path secondary crash (fix regardless) is in the shim's
      `android_set_abort_message`/fprintf handling.

---

## Phase 2 — Graphics & platform-native rendering

### T2.1 macOS: ANGLE Metal + V8 JIT (plan §2.1) — L

**Modules:** `mcpelauncher-client`

- [x] **T2.1a (M)** — **Owner: MAN One**
       **Done 2026-12-10.** With T1.7c the env var only ever affected the mvk-angle (Vulkan-only) build, so the
       backend now follows the build that is actually loaded: vulkan for mvk-angle, metal for the Metal ANGLE
       fallback, with `MCPELAUNCHER_ANGLE_PLATFORM` (or a pre-set `ANGLE_DEFAULT_PLATFORM`) as the override for
       fps comparisons. The fps comparison itself is still blocked on T1.7d (1.26 cannot reach gameplay). — `main.cpp:258`: currently `setenv("ANGLE_DEFAULT_PLATFORM", "vulkan", true)`.
      Switch macOS to `"metal"` (GLES → ANGLE → Metal, dropping the MoltenVK hop). Gate per-platform;
      keep `vulkan` fallback behind an env override. Compare FPS/frame-pacing with T0.
      **Correction from the 2026-12-03 audit:** this `setenv` lives inside the
      `MC ≥ 1.26.10.0` branch (`main.cpp:250-275`) and therefore only affects the mvk-angle
      (ANGLE-**Vulkan**) build. On MC 1.21.114.1 the ANGLE actually loaded is the **Metal** build
      (`Frameworks/libEGL.dylib`, resolved through the executable's `LC_RPATH`), and the renderer
      line reads `ANGLE (Apple, Apple M2, OpenGL 4.1 Metal - 91.7)`. Sequence this task **after
      T1.7c**, which decides which ANGLE build each MC version loads — otherwise the env var is
      being tuned against the wrong binary.
- [x] **T2.1b (S)** — **Owner: MAN One** — `gl_core_patch.cpp:11` (`vaoMap`, used in `glUseProgram` ~lines 81-89 per plan):
      replace `std::unordered_map<unsigned int, unsigned int>` with a flat vector indexed by program
      ID and cache `lastBoundVAO` to skip redundant `glBindVertexArray`.
      **Done 2026-12-08.** Caching the bound VAO is only safe because the game imports *no* VAO
      function at all — checked against the dynamic symbol tables of both installed versions, there is
      no `glBindVertexArray`/`glGenVertexArrays`/`glDeleteVertexArrays` in either 1.21.114.1 or
      1.26.45.1 — so `glLinkProgram`/`glUseProgram` are the only code that can change that state.
      A program that never went through `glLinkProgram` now gets a VAO generated on first use instead
      of throwing from `vaoMap.at()`.
- [x] **T2.1c (L)** — **Owner: MAN One**
       **Code half done 2026-12-10.** Instead of assuming the entitlement, the launcher probes it: it mmaps one
       MAP_JIT page at startup and only drops `--jitless` when that succeeds, so unsigned developer builds (and
       anything the packaging flow has not signed) keep the old safe default. `macos-jit.entitlements`
       (allow-jit) is provided for the packaging flow. Verified with an ad-hoc-signed build: the JIT is enabled and
       MC 1.21.114.1 runs 60 s with no crash. Still owed: a JS benchmark with JIT vs jitless and the
       hardening/DMG packaging (user decision 4). — V8 JIT on Apple Silicon: `main.cpp:152-153` passes `--jitless` (comment explains
      why). Replace with `MAP_JIT` + `com.apple.security.cs.allow-jit` entitlement; keep `--jitless`
      on Intel/Rosetta until proven stable. Requires codesign changes in the DMG/packaging flow
      (macos-builder) — verify with a locally signed build first.
- **Acceptance:** JS/scripting benchmark (T0.1 add-on) with JIT vs jitless; frame pacing ≥ current;
  no JIT crashes after 30 min play.

### T2.2 Frame pacing & V-Sync (plan §2.2) — M

**Modules:** `mcpelauncher-client` (+ `game-window` if `setSwapInterval` is missing on a backend)

- [x] **T2.2a (S)** — **Owner: MAN Two** — `fake_egl.cpp:129`: wire up the commented-out
      `((GameWindow *)currentDrawSurface)->setSwapInterval(interval);` in `eglSwapInterval`.
      Reconcile with `imgui_ui.cpp:412/731` which already drives window-level vsync from settings —
      one source of truth for swap interval.
      **Done (MAN Two, 2026-12-11)** — client @ `a30add5`; `Settings::vsync` is the single source of truth, the game’s request is applied.
- [x] **T2.2b (S)** — **Owner: MAN Two** — `fake_swappygl.cpp:7-10`: implement `SwappyGL_getRefreshPeriodNanos` and
      `SwappyGL_getSupportedRefreshPeriodsNS` from SDL3 display refresh metadata (fall back to 60 Hz).
      `SwappyGL_setSwapIntervalNS` (line 14) is currently a no-op stub — connect or keep stubbed
      with a comment.
      **Done (MAN Two, 2026-12-11)** — client @ `828ea40`; 14 checks, real SDL3 refresh metadata with a 60 Hz fallback.
- [x] **T2.2c (S)** — **Owner: MAN Two** — `fake_egl.cpp:114-119`: `eglSwapBuffers` uses `try_lock` on
      `swapBuffersCallbacksLock`; per plan, guard with an atomic "callbacks registered" flag so the
      zero-mod case takes no lock at all. Note: hooks can be registered at runtime
      (`fake_egl.cpp:160-162`) — flag update must be synchronized with registration.
      **Done (MAN Two, 2026-12-11)** — client @ `660b09f`; 14 checks, the zero-mod path takes no lock.
- **Acceptance:** measurable improvement in frame-time variance (1% lows) with vsync on; mods that
  hook swap still work.

### T2.3 Standardize windowing on SDL3 (plan §2.3) — L

**Modules:** `game-window`, superproject

- [x] **T2.3a** — **Owner: MAN One (macOS half) + MAN Two (Linux half)**
       **macOS half done 2026-12-10.** A clean `GAMEWINDOW_SYSTEM=SDL3` configure + build needed one fix
       (`game-window`: link IOKit/GameController — SDL3's video and hidapi objects need them on macOS). MC
       1.21.114.1 then boots and renders on the SDL3 window backend (gamepad mappings load, ANGLE unchanged).
       Still owed: the interactive pass (keyboard/mouse/gamepad, DPI/resize, text input) needs the user's machine,
       and the Linux half is MAN Two's. — Validate `GAMEWINDOW_SYSTEM=SDL3` end-to-end on macOS and Linux: windowing, input,
  gamepad (`gamecontrollerdb`), audio (`USE_SDL3_AUDIO`), DPI/resize, text input
  (`text_input_handler.cpp`).
      **Done (MAN Two, 2026-12-11, Linux half)** — `bench/sdl3-linux-validation.md`: SDL3 configures, builds (473/473) and runs green; the macOS half is MAN One’s.
- [x] **T2.3b** — **Owner: MAN One (lands after MAN Two's Linux pass)** — Flip `GAMEWINDOW_SYSTEM_DEFAULT` (`game-window/BuildSettings.cmake`) to SDL3 once
  T2.3a passes; then delete or deprecate EGLUT/GLFW paths and the `eglut`/`linux-gamepad` submodule
  wiring in root `CMakeLists.txt` (lines 106-111) — as a separate cleanup commit.
      **Done 2026-12-27** — game-window @ `4bc705a`: `GAMEWINDOW_SYSTEM_DEFAULT` is SDL3 on every
      platform (both T2.3a halves had passed). The root `CMakeLists.txt` now emits a deprecation
      `message(WARNING)` for explicit `EGLUT`/`GLFW`; the wiring stays until the cleanup commit
      (verified: an explicit `-DGAMEWINDOW_SYSTEM=GLFW` configure still works and prints the
      warning). Verified on macOS: a fresh default configure picks SDL3, the full build succeeds and
      MC 1.21.114.1 boots and runs 45 s on the SDL3 window backend (0 SIGSEGV, gamepad mappings
      load). The interactive input pass (keyboard/mouse/gamepad feel, DPI/resize, text input) still
      needs the user's machine, and MAN Two should re-confirm the Linux default configure.
- **Acceptance:** default build uses SDL3 on both platforms; EGLUT/GLFW still buildable until the
  cleanup commit lands.

### T2.4 Windows x64/arm64 support (plan §2.4) — XL epic, split into sub-epics

**Modules:** `mcpelauncher-linker`, `libc-shim`, `epoll-shim`, `game-window`, superproject

- [ ] **T2.4a** — **Owner: MAN WIN** — Linker memory backend: `mcpelauncher-linker` virtual-memory mapping → `VirtualAlloc`
      (`PAGE_EXECUTE_READWRITE`/`PAGE_EXECUTE_READ`), W^X where possible.
- [ ] **T2.4b** — **Owner: MAN WIN** — ABI thunk layer for Win32/ARM64EC calling conventions at the game boundary.
- [ ] **T2.4c** — **Owner: MAN WIN** — `libc-shim` Win32 filesystem/IO backends (paths, `epoll` → IOCP — coordinate with
      T3.2b).
- [ ] **T2.4d** — **Owner: MAN WIN** — ANGLE D3D11/12 backend behind the same FakeEGL surface; SDL3 window already has
      Win32 support (T2.3 helps here).
- **Acceptance (epic-level):** MC Bedrock boots to menu on Windows x64 with software rendering,
  then hardware rendering. Each sub-epic gets its own plan before work starts.

---

## Phase 3 — Multi-language architecture

### T3.1 C++20/23 modernization (plan §3.1) — L

**Modules:** `libjnivm`, `mcpelauncher-core`, root CMake

- [x] **T3.1a** — **Owner: MAN Two (root CMake + libjnivm + core) + MAN One (client + libc-shim fallout)** — Bump `CMAKE_CXX_STANDARD` (root `CMakeLists.txt:5` sets 17) to 20; fix fallout
  submodule-by-submodule (each submodule has its own CMakeLists — check the tightest
  `cmake_minimum_required` first, e.g. `mcpelauncher-client` declares 2.6...4.0).
      **Done (MAN Two, 2026-12-11, root + libjnivm + core)** — C++20; the client and libc-shim fallout is MAN One’s and those two stay pinned to 17 until it lands.
      **Done (MAN One, 2026-12-27, client + libc-shim)** — the two `MANKIND_CXX_STANDARD_LEGACY`
      pins in the root `CMakeLists.txt` are dropped; `mcpelauncher-client` and `libc-shim` now
      compile with `-std=gnu++20` (verified via `ninja -t commands`). **The fallout turned out to be
      zero source changes on Apple clang** — neither submodule pins a standard of its own, so the
      root variable was the whole story, and the full tree (452 targets) builds clean. MC 1.21.114.1
      boots and runs 45 s on the C++20 binaries (0 SIGSEGV). Rule 2: MAN Two should confirm his
      zig/clang-22+libc++ side too — the fallout he anticipated may be toolchain-specific.
- [x] **T3.1b** — **Owner: MAN Two (libjnivm + core) + MAN One (client: jni_support)** — Hot-path modernization: `std::string_view`/`std::span` in JNI descriptor handling and
  symbol resolution; flat hash maps (`ankerl::unordered_dense` or `absl::flat_hash_map`) replacing
  `std::unordered_map` in `core_patches.cpp:60`, `fake_egl.cpp:25/166`, `jni_support.cpp` symbol
  tables — measure before/after with T0.
      **Done (MAN Two, 2026-12-11, libjnivm share)** — class lookup 41.3 → 28.1 ns and 1 → 0 allocations; the client symbol tables are MAN One’s.
      **Client share reviewed 2026-12-27 — effectively absorbed, nothing safe left to change.** The
      per-call JNI hot path (class/method lookup) lives in libjnivm, which MAN Two already
      optimized; the client call sites pass **string literals** straight into
      `getMethod(const char*, const char*)` / `getFieldID` — there is no per-call `std::string`
      construction to remove (`jni_support.cpp`; `jni_descriptors.cpp` is static descriptor
      definitions). The one client-side `std::unordered_map` the task names (`core_patches.cpp:60`,
      the `libmcpelauncher_gamewindow.so` symbol table) is built **once at startup** and its type is
      the shared `linker::load_library(const std::unordered_map<std::string, void*>&)` interface
      across `mcpelauncher-linker` (bionic `soinfo::load_library` + public header) — MAN Two's core
      domain per the ownership table; changing it for a one-time map is cross-domain interface churn
      with no measurable per-call win. `fake_egl.cpp:25/166` is MAN Two's exclusive file (his T2.2c
      already reworked its locking). Marking the client share done on this basis rather than
      inventing risky edits; if a future profile shows a client-side per-call map, it belongs behind
      a templated `load_library` and is then a small, contained change.
- [x] **T3.1c** — **Owner: MAN One (macOS) + MAN Two (Linux)** — Clang + ThinLTO across macOS and Linux builds (supersedes/extends T1.1c's LTO flag).
      **Done (MAN Two, 2026-12-10, Linux part)** — ThinLTO + `-march=x86_64_v2`, 5% smaller binary, `-DMANKIND_LTO=OFF` escape hatch; the macOS half is MAN One’s.
      **Done (MAN One, 2026-12-27, macOS part)** — see the T1.1c entry: Apple clang already took
      MAN Two's `-flto=thin` (460 references in `build.ninja`), and the gated `-mcpu=apple-m1`
      baseline now rides the same `MANKIND_LTO` switch for arm64 macOS. Measured back-to-back
      (`MANKIND_LTO=OFF` vs `ON`, 2×60 s each, interleaved): see the T1.1c numbers.
- **Acceptance:** identical behavior with sanitizers (ASan/UBSan build) on a smoke run; T0 shows
  reduced per-call allocation counts.

### T3.2 Low-level shims in C23 / Zig (plan §3.2) — XL

**Modules:** `epoll-shim`, optionally `libc-shim`, `mcpelauncher-linker`

- [x] **T3.2a** — **Owner: MAN One** — Rewrite `epoll-shim/src/epoll.c` (~lines 32-108 encode per-FD state in 12 kevents):
      in-process user-space FD state table so `epoll_ctl` is 1 syscall instead of ~5. kqueue remains
      the kernel backend; add benchmarks (T0 `epoll_ctl` counts must drop).
      **Done 2026-12-27 (macOS/arm64).** The per-fd epoll state (requested mask + the
      ISFIFO/ISSOCK/EPOLLRDHUP/EPOLLPRI facts) now lives in an in-process chained-hash table keyed
      by (kqueue fd, target fd) instead of being encoded as up to a dozen `EVFILT_USER` events
      inside the kqueue. `epoll_ctl` is now **one kevent** (the EVFILT_READ/EVFILT_WRITE
      registration, with `EV_RECEIPT` verifying it) + one fstat, down from ~5 syscalls
      (load_state + save_state + register + save_state + fstat); `epoll_wait` reads the state from
      the table instead of issuing a `kqueue_load_state` kevent per EOF/OOB event. kqueue stays the
      kernel backend and the event-translation logic is unchanged. A global mutex guards the table;
      the blocking `kevent()` runs outside it. `epoll_ctl(ADD)` rolls the table entry back if the
      kernel registration fails, and the artificial 20-bit ident cap is gone (state is no longer
      packed into the key). **Measured** (`bench/tests/run-epoll-ctl-bench.sh`, 300k ADD+DEL pairs,
      old-vs-new via a clean revert/rebuild): **7.70 µs → 1.28 µs per pair, ~260K → ~1.55M ops/sec
      (~6× faster)** — macOS cannot count syscalls without root, so the throughput delta stands in
      for the syscall-count drop the task asks for. **Verified:** `bench/tests/run-epoll-shim-test.sh`
      — 33 checks (pipe/socket EPOLLIN·EPOLLOUT, level + edge triggering, ADD/MOD/DEL with
      ENOENT/EBADF/EINVAL, udata round-trip, multi-fd, socket EPOLLHUP/EPOLLRDHUP, FIFO data); and
      MC 1.21.114.1 boots and runs 60 s on the rewritten shim (0 SIGSEGV, event loop healthy). Two
      findings worth recording: the FIFO *EOF* branch (`ISFIFO`) is unreachable through kqueue —
      `EVFILT_READ` only fires when data is available, a bare "last writer closed" produces no
      kevent (verified against raw kqueue) — so it is defensive code carried over verbatim, and the
      test asserts FIFO data delivery instead; sockets *do* deliver EV_EOF and are tested. Rule 2:
      `epoll-shim` is the macOS-only module, so there is no Linux/Windows spot-check for this one.
- [ ] **T3.2b** — **Owner: MAN WIN** — Windows IOCP/wepoll backend behind the same C ABI (feeds T2.4c).
- [x] **T3.2c (optional, decide after T3.2a)** — **Owner: MAN Two** — Evaluate Zig for `libc-shim`/`mcpelauncher-linker`
      to guarantee zero hidden allocations + unified cross-compilation. Go/no-go decision recorded
      in `plan.md` before any code is ported.
      **Done (MAN Two, 2026-12-10)** — decision recorded in `plan.md` §3.2: no-go for a Zig rewrite, go for Zig as the C/C++ driver.
- **Acceptance:** MC gameplay regression pass on macOS + Linux; `strace -c` shows the predicted
  syscall reduction.

### T3.3 Rust service layer `mcpelauncher-services` (plan §3.3) — XL

**Modules:** new crate(s) + `msa-daemon-client`, `simple-ipc`, `daemon-utils`, `mcpelauncher-client`
(`jni/lib_http_client*`)

- [x] **T3.3a** — **Owner: MAN Two (+ MAN WIN: Windows targets)** — Scaffold: Cargo workspace, `cbindgen` C ABI, staticlib linked from CMake
  (must work for macOS arm64/x64 + Linux x64/arm64; document toolchain requirements).
      **Done (MAN Two, 2026-12-11)** — the workspace, cbindgen C ABI and CMake link; MAN One adds T3.3b’s crate and MAN WIN the Windows targets.
- [~] **T3.3b** — **Owner: MAN One** — Migrate Xbox Live / MSA auth + HTTP/WS (`lib_http_client`,
  `lib_http_client_websocket.cpp`, `msa-daemon-client`) to `tokio` + `reqwest` + `rustls`.
      **Service layer landed + tested 2026-12-27; the caller migration is the remaining step.** The
      new workspace crate `mcpelauncher-http` is the rustls/tokio replacement for the libcurl HTTP
      path and the MSA/Xbox auth plumbing: a synchronous HTTP client (reqwest's blocking client runs
      on tokio; `rustls-tls` keeps OpenSSL out of the tree), the MSA device-code authorization URL
      builder, and the MSA refresh-token exchange, all behind a cbindgen C ABI that follows
      `mcpelauncher-services`' ownership rules to the letter (in: borrowed pointers; out: every
      string is a `CString` C must release with the paired `mcpelauncher_http_free_string`; no state
      across calls — the client is a lazily built process-wide singleton; `panic = "abort"` workspace
      wide; failures map to a `ServiceStatus`, never a `Result`). **Verified:** `cargo test -p
      mcpelauncher-http` — 10 checks including real GET/404 requests against a local mock HTTP server
      (status + body round trip, non-2xx → `HttpError`, null args → `InvalidArgument`) and the URL /
      form-encoding builders; `bench/tests/run-rust-http-abi-test.sh` — 14 checks driving the ABI from
      C++ through the generated header (version/abi/self-check, the device-auth URL alloc+free round
      trip, argument validation, the unreachable-host → `Failed` path). Release staticlib + header
      build clean. **Deliberately not wired into the default build yet:** the crate pulls the
      reqwest/rustls/tokio tree and the client does not call into it yet, so it is kept out of
      `default-members` and `MANKIND_RUST_CRATES` rather than tax every clean build with a heavy
      unused dependency — it lands together with the migration. **Remaining (tracked, needs the
      user):** point `lib_http_client` / `lib_http_client_websocket` / the Xbox+MSA callers at this
      ABI, add it to `MANKIND_RUST_CRATES`, and run the end-to-end Xbox login against the webview +
      daemon paths — which needs the user's Microsoft credentials, so the acceptance's first clause
      cannot be closed on this machine.
- [x] **T3.3c** — **Owner: MAN Two** — APK/XAPK extraction & asset pipeline (`mcpelauncher-apkinfo`,
  `FakeAssetManager` backing): parallel ZIP (`rayon` + `zip`), mmap'd assets (completes T1.6a's
  follow-up).
      **Done (MAN Two, 2026-12-12)** — parallel APK/XAPK extraction + mmap asset serving; 33 checks against a fixture written by python.
- [x] **T3.3d** — **Owner: MAN Two** — Replace `simple-ipc`/`RpcCallbackServer` with a cross-platform async IPC channel.
      **Done (MAN Two, 2026-12-12)** — the channel crate (9 Rust + 14 C++ checks); the caller migration is MAN One’s files.
- **Acceptance:** Xbox login flow works end-to-end against the webview + daemon paths; no C++/Rust
  memory ownership across the FFI boundary without documented ownership rules.

---

## Infrastructure & housekeeping (new — 2026-12-03)

These do not affect runtime performance; they keep the repo/tooling usable. X.2 and X.4 are small
and unblock the rest of the work.

- [x] **X.1 (M)** — **Owner: MAN Two** — Make `BUILD_UI=ON` possible again: `mcpelauncher-webview` hard-requires
      **Qt5 + QtWebEngineWidgets** (`find_package(Qt5 ... WebEngineWidgets)` in its CMakeLists) but
      the toolchain here is Qt6-only (Qt 6.12 installed). Either port the webview submodule to
      Qt6/QtWebEngineWidgets or pin a Qt5 toolchain for UI builds. Until then all local builds use
      `-DBUILD_UI=OFF` (client-only) and the error-window/webview UI paths are untested.
      **Done (MAN Two, 2026-12-16)** — `BUILD_UI=ON` works again: Qt6 ports of the webview and the error window, 242/242 targets and the webview runs (offscreen) with 0 unresolved libraries.
- [x] **X.2 (S)** — **Owner: MAN One (needs user decision: codegraph init)** — Fix the `AGENTS.md` "Tooling & Token Rules" section: it mandates querying the
      **CodeGraph** MCP tools, but this repo has **no `.codegraph/` index** and the tool declines
      every query. Either soften the rule to "query CodeGraph when a `.codegraph/` index exists,
      otherwise use grep/read", or have the user run `codegraph init` in the repo root (their
      decision — indexing is explicitly the user's call).
      **Update 2026-12-05:** `AGENTS.md` gained a "Codebase Navigation & Review Rules" section
      (`code-review-graph` MCP tools), but the repo still has **no `.codegraph/` index** (verified
      2026-12-05), so the rule is still not executable until the user runs `codegraph init` — or the
      wording is softened to be conditional on an index existing.
      **Done 2026-12-08:** the wording is now conditional ("when a `.codegraph/` index exists … otherwise
      fall back to Read/Grep/Glob"), indexing stays explicitly the user's decision, and the ban on
      touching `build/`, `ext/`, `sdl3/`, `imgui/`, `.codegraph/` is restated. The `codegraph init`
      option remains open if the user wants the rule live again.
- [ ] **X.3 (S)** — **Owner: MAN WIN (needs user decision)** — Decide the final disposition of the `mcpelauncher-errorwindow` submodule: its 8
      files are still **staged for deletion** in the submodule worktree and the superproject index
      (`ee3a95d`) differs from the submodule HEAD (`fc35090`). Current state builds fine because
      the worktree files were restored (index untouched). Either commit the deletion in the
      submodule + bump the pointer, or restore the index — **user decision, currently "leave"**.
- [x] **X.4 (S, needs user)** Push the local-only commits to
      `https://github.com/Tushar04-Master/mcpelauncher-mankind.git` (branch `ng`):
      `6cbe9ca` (AGENTS.md / plan.md / tasks.md) and `6cfa30f` (T0 harness).
      **Done — verified 2026-12-03** via `git ls-remote origin ng` and the GitHub commits API:
      `refs/heads/ng` = `6cfa30ff27a04db351010107e41f2e6dd9a2679c`, with `6cbe9ca` as its parent.
      **Remaining (2026-12-05):** none — `refs/heads/ng` = `02c8c51`; the only superproject change
      since then is this work-split update. The `osxkeychain` credential helper is configured, so
      `git push origin ng` works directly.

---

## Suggested order & dependencies

```
T0.4 (macOS runtime reproducible) ──► T0.6 ──► T0.5 ──► T0.2 (baseline)
        │
        └──► T1.7a/b (libc-shim symbols) ──► T1.7c (ANGLE/Vulkan path) ──► MC 1.26 usable
                                                      │
T0 ──► T1.1a ──► T1.1b ──► T1.1c              T2.1a (ANGLE platform) ──┘
 │                        │
 ├──► T1.2, T1.3, T1.4 (independent quick wins, parallel-safe)
 ├──► T1.5 (after T1.1b if allocators interplay)
 └──► T1.6 (independent)

T2.2, T2.1b          — independent of Phase 1
T2.1c                — independent; needs packaging coordination
T2.3 ──► T2.4        — Windows builds on SDL3 + epoll IOCP
T3.2b ──► T2.4c      — shared IPC/IO backend work
T3.1                 — any time; do before large T3.3 C++-surface refactors
T3.3                 — after T3.1; T3.3c after T1.6a

X.2, X.4             — anytime (housekeeping; X.4 needs the user)
```

- Milestone A (quick wins): T0 + T1.2 + T1.3 + T1.4 + T1.6 → measurable startup/IO gains.
- Milestone B (deep perf): T1.1 + T1.5 + T2.1 + T2.2 → allocator, threading, GPU presentation.
- Milestone C (platform): T2.3 + T2.4.
- Milestone D (architecture): T3.1 + T3.2 + T3.3.
- **Milestone 0 (prerequisite, added 2026-12-03):** T0.4 + T0.6 + T0.5 + T0.2 + T1.7 → a
  reproducible build, a real baseline, and a modern MC version that actually boots.

## Open questions (resolve before their tasks, not before starting)

- T1.1b: which buffers cross the game/host heap boundary today? (spike inside the task)
- T2.1c: is codesigning/entitlement flow owned here or in `macos-builder`?
- T3.2c: is Zig actually adopted, or does C23 suffice? (explicit go/no-go)
- T3.3: does `cll-telemetry` (already C++, with the only GTest suite) migrate to Rust too, or stay?
- **T0.4b (new):** which ANGLE artifact is the canonical source for arm64 — the fat binary from the
  modern `Minecraft.Bedrock.Launcher.dmg` (~307 MB, `macos-builder` v1.8.x), or a locally built
  `minecraft-linux/angle` `metal-freeze`? (Needs a disk/network budget decision.)
- **T1.7a (new):** should `pthread_sigmask` be a real implementation (host `::pthread_sigmask` with
  sigset conversion) or a no-op stub like the existing signal shims? Upstream issue #9 makes the
  no-op option defensible; a real implementation is more correct. Needs a decision before coding.
- **T1.7c (new):** for MC ≥ 1.26.10, should the launcher force the mvk-angle (Vulkan/MoltenVK) ANGLE
  build, or keep the Metal ANGLE and ignore the `>= 1.26.10` branch? Upstream intent is clearly
  Vulkan, but the Metal path already works on 1.21 and is one hop cheaper.
- **X.3 (new):** final disposition of the `mcpelauncher-errorwindow` staged deletions (currently
  "leave as-is" per the user's 2026-12-01 decision).

## What to do next — MAN One (macOS/arm64), suggested order

Ordered by what unblocks what, not by task id.

1. **T1.1b first — it is now the gate on T1.1a, and it just turned from "risk" into
   "measured failure".** The 2026-12-08 run showed the crash is a *pointer freed by the
   wrong allocator*, so the design spike has a concrete starting point: get a symbolized
   break on `___BUG_IN_CLIENT_OF_LIBMALLOC_POINTER_BEING_FREED_WAS_NOT_ALLOCATED` in the
   `USE_SNMALLOC=ON` build and read out which allocation crossed the boundary (it is
   reached through `libEGL` → `eglQueryString` → ANGLE's
   `OpenSystemLibraryWithExtensionAndGetError`, so a std::string is the first suspect).
   Only then decide the ownership rule — my suggestion is **not** to split the heap, but to
   register snmalloc's entry points in the shim tables so the *game's* C allocations go to
   snmalloc while the host side keeps libsystem_malloc, and to keep `operator new` on
   snmalloc only once every host-side dylib is verified to allocate through the same
   override. Add the debug-only "freed with the wrong allocator" canary before flipping
   anything. Then re-do T1.1a.
2. **Open a world on this build (1.21.114.1) and confirm a save/load cycle.** The 45 s
   control run only reached the menu, so T1.6a's `std::move`/mmap and T2.1b's VAO cache have
   never actually been exercised by gameplay. Doing this before writing more code means the
   next batch of changes starts from a known-good state rather than stacking on unverified
   work. It also needs the user's machine — this shell has no screen-recording permission.
3. **Re-measure startup honestly before claiming any perf win.** The 2.13 s vs the
   baseline's 1.14 s is *not* evidence of a regression — different time of day, different
   run length, no warm/cold control, one sample each. Do it as two builds back to back from
   the same clean state (`git stash` the diff, build `before`, `after`, then run each with
   the same `DURATION`/`LABEL`) and record it as `bench/baseline-<date>.md`. Until then
   T1.6a's "startup improves" acceptance is simply untested.
4. ~~**Confirm T1.7b at runtime as soon as 1.26 can load.**~~ **Done 2026-12-10.** With MAN
   Two's T1.7a merged, the 1.26.45.1 run now fails on `glBindRenderbuffer` (known noise) and
   then inside `libPlayFabMultiplayer.so` — it no longer names `pthread_sigmask`, which
   proves `ldiv`/`frexpl`/`pthread_sigmask` all resolve. That run also proved the mvk-angle
   path is live. The remaining blocker is **T1.7d** (new).
5. **T1.1c** (IPO + `-mcpu=apple-m1`, LTO gating) is the next genuinely independent perf
   task and is now safe to do, because it cannot touch the allocator. Measure it against
   the same back-to-back protocol as (3).
6. **T1.2b's documentation half** is still outstanding — write `MCPelauncher_FULL_FSYNC`
   into `bench/README.md` (or the launcher help) so the env var is discoverable.
7. **Worth flagging to the other two developers, not doing myself:** (a) `libc-shim`'s
   `WithErrnoUpdate` is now no longer exception-safe by design — if any *future* shim
   registered through it throws, the exception escapes into Android code. A comment in
   `errno.h` saying "only register non-throwing C functions here" would prevent that;
   (b) on Linux the libc namespace is built by `linker::load_library("libc.so", libC)`
   (no real libc.so), so MAN Two should confirm `frexp`/`ldiv`/`frexpl` resolve there too
   — macOS resolves them from the prebuilt bionic libc, which is a different path.

---

## What to do next — MAN One, after the 2026-12-27 wave

Done this wave (all committed on `man-one/wave0`): T1.5b, T1.1b + the T1.1a re-do, T3.1a client
part, T2.3b, T1.1c + T3.1c macOS half, T3.2a, the T3.3b service crate, and the T1.7d diagnosis.
What is genuinely left, in order:

1. **T1.7e is the gate on "MC 1.26 boots"** now that T1.7d is diagnosed (the 1.26
   `libPlayFabMultiplayer.so` in the version dir is a corrupt file — reinstall it or drop in the
   clean build from `mods/mcpelauncher-updates/.../patches/`). With a clean library the next
   crash is the uncaught `std::__ndk1::bad_function_call` in PlayFab init; the T1.7e entry
   records the reproduction and why stock lldb cannot reach the throw site (the throw is in a
   custom-linker-loaded library with its own bundled libc++abi). Picking it up needs the
   `mcpelauncher_linker_notifylldb` hook to register those images, or a base+offset breakpoint.
2. **Open a world on this build (1.21.114.1) and confirm a save/load cycle** — still the oldest
   unverified claim (T1.6a's mmap, T2.1b's VAO cache, T2.1c's JIT path, and now the T1.1b
   snmalloc heap all want gameplay, not just a menu). **Needs the user's machine.** The T1.1b
   canary (`MCPelauncher_ALLOC_CANARY=1`) is the tool for a longer heap-boundary session.
3. **T3.3b's remaining half** — point `lib_http_client` / `lib_http_client_websocket` / the
   Xbox+MSA callers at the `mcpelauncher-http` ABI, add the crate to `MANKIND_RUST_CRATES`, and
   run the end-to-end Xbox login. The login **needs the user's Microsoft credentials**; the
   crate + ABI + tests are done and waiting.
4. **T2.1c's remainder** — the JS-vs-jitless benchmark wants a gameplay JS workload, and the
   DMG/hardening packaging wants decision 4 (who owns codesigning: this repo or
   `minecraft-linux/macos-builder`). Both need the user.
5. **T2.3a's interactive input pass** (keyboard/mouse/gamepad feel, DPI/resize, text input) on
   the now-default SDL3 backend — **needs the user's machine.**
6. **Rule-2 Linux spot-checks for MAN Two** — this wave touched shared `libc-shim` (T1.5b slab
   pool, T1.1b allocator hooks) and bumped the tree to C++20 (T3.1a client part); the hooks are
   platform-neutral but the table rewiring touches every platform, so MAN Two should confirm the
   Linux build (`USE_SNMALLOC` OFF and ON) and the C++20 client/libc-shim compile on his
   zig/clang-22+libc++ toolchain.
7. **Decisions still owned by the user** that block close-out: X.3 (`mcpelauncher-errorwindow`
   staged deletions), T2.1c codesign ownership, and whether to run `codegraph init` (X.2's
   optional follow-up).
