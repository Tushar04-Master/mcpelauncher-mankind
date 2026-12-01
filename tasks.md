# tasks.md — Project MANKIND detailed task breakdown

Derived from `plan.md` in the repo root. All code references verified against the current tree
(Dec 2026).

**Status legend:** `[ ]` todo · `[~]` in progress · `[x]` done · `[!]` blocked
**Size:** S (<1h) · M (half day) · L (1–3 days) · XL (epic, split before starting)

## Global conventions (apply to every task)

- **Code lives in git submodules.** Each task below lists the submodule(s) it touches. Work
  happens inside the submodule (create a branch — HEAD is detached), commit there, then commit
  the bumped pointer in the superproject. One task = one logical submodule commit + one pointer bump.
- **Verification = it builds.** There is no test suite. Per task: `cmake -B cmake-build-release
  -DCMAKE_BUILD_TYPE=Release && cmake --build cmake-build-release -j` (macOS is the dev machine;
  also spot-check Linux before merging anything touching `libc-shim`/`epoll-shim`).
- **Definition of done for every perf task:** (1) builds clean, (2) game launches and a world
  loads on at least one recent MC version, (3) the metric it targets improves vs. the T0 baseline
  and nothing regresses in the T0 dashboard.
- **ABI-safety:** anything sized/layed-out to match Android (bionic `pthread_mutex_t`, ELF structs,
  JNI types) must ship with `static_assert`s. Minecraft versions 1.13–1.21 exercise different code
  paths; test at least one old (≤1.16) and one current version for shim changes.
- Do not edit inside `build/`, `ext/`, `sdl3/`, `imgui/`, `.codegraph/` (vendored/generated).

---

## T0 — Baseline measurement harness (prerequisite for all Phase 1–2 claims)

**Size:** M · **Modules:** none (scripts + docs only) · **Blocks:** acceptance of every perf task

- [x] **T0.1** Create a benchmark script (repo root, e.g. `bench/measure.sh`) producing a TSV:
      startup time `main()` → first `eglSwapBuffers`, frame-time histogram (avg / 1% low / 0.1% low),
      and syscall counts (`dtruss` on macOS, `strace -c` on Linux) for `open`/`stat`/`epoll_ctl`/`poll`
      and `fdatasync`/`fsync`. Same MC version + same world seed + fixed 60 s fly-through path each run.
- [!] **T0.2** Record baseline numbers in `bench/baseline-<date>.md` on the unmodified build, and
      optionally a Tracy/Instruments capture of one frame and one chunk save. **Blocked 2026-12-01:**
      no green build possible — see the progress note before Phase 1.
- [x] **T0.3** Add a short "how to reproduce" note (build flags used — e.g. `USE_SNMALLOC=OFF`,
      `GAMEWINDOW_SYSTEM` value) so deltas are comparable.

---

## Progress note — 2026-12-01 (before any Phase 1 work)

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
1. Resolve the `mcpelauncher-errorwindow` submodule state (restore the deleted files or adjust the
   root build), then: `cmake -B cmake-build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
   -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_UI=OFF` → `cmake --build cmake-build-release -j 8`.
2. Record the baseline (T0.2): `LABEL=baseline DURATION=90 BIN=<client-binary> ./bench/measure.sh`
   with a fixed MC version + world; write `bench/baseline-<date>.md` (usage: `bench/README.md`).
3. Milestone A quick wins in order: **T1.2 → T1.6a → T1.4 → T1.3 → T1.6b → T1.6c** — one submodule
   commit + pointer bump each; user smoke-tests each batch (build + micro-bench done here).
4. T1.5a (Linux pthread work): exact build/test commands prepared for the user's Linux machine.

## Phase 1 — Immediate high-impact optimizations

### T1.1 Allocator unification (plan §1.1) — XL, split into 3 commits

**Modules:** superproject (`CMakeLists.txt`), `libc-shim` (+ later `mcpelauncher-client`)

- [ ] **T1.1a (S)** Flip `option(USE_SNMALLOC ...)` default to `ON` in root `CMakeLists.txt`
      (line 85) and confirm a clean build both with and without (`-DUSE_SNMALLOC=OFF` must still work —
      it is the fallback path). Verify `ext/snmalloc.cmake` is picked up and the static lib links.
- [ ] **T1.1b (L)** Route game C allocations to snmalloc: in `libc-shim/src/common.cpp`
      `add_malloc_shimmed_symbols` (line 632, registered at 1162), map `malloc`, `calloc`, `realloc`,
      `free`, `memalign`, `posix_memalign` (and check what `malloc_usable_size`/`mallinfo` do) to
      snmalloc entry points instead of `::malloc`-family.
      - **Risk to resolve first (design spike, S):** cross-allocator frees. Game code and host code
        (JNI strings, `fake_*` layers, `libc-shim` internals) currently share one heap; any buffer
        allocated on one side and freed on the other breaks under split allocators. Inventory
        cross-boundary transfers (e.g. `FakeAssetManager` buffers, JNI `GetStringUTFChars`, thread
        start args) and either keep those on host `::malloc` or route *all* of them uniformly.
      - Add `static_assert`s on sizes; add a debug-only "freed with wrong allocator" canary run.
- [ ] **T1.1c (M)** Release flags: enable `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON` and baseline
      ISA flags (`-march=x86-64-v2` on Linux x86_64; `-mcpu=apple-m1` on macOS arm64) — gated so
      generic/distro builds can still target baseline. Measure with T0 (startup target: >30% combined
      with T1.6).
- **Acceptance:** T0 startup + frame-time not worse in any config; MC 1.16-era and current version both
  run a world save/load cycle without heap corruption.

### T1.2 macOS disk I/O: drop `F_FULLFSYNC` (plan §1.2a) — S

**Modules:** `libc-shim`

- [ ] **T1.2a** In `libc-shim/src/common.cpp:451` (`shim::fdatasync`, currently `::fcntl(fildes,
      F_FULLFSYNC)`), replace with `::fsync(fildes)` as the default.
- [ ] **T1.2b** Gate strict durability behind an env var (e.g. `MCPelauncher_FULL_FSYNC=1`) restoring
      `F_FULLFSYNC`; document in README or launcher help. Match on the env var once at first use, not
      per call.
- **Acceptance:** T0 chunk-save latency trace shows the 10–50 ms flush spikes gone (metric:
  `fdatasync`/`fsync` wall time); note the durability trade-off in the commit message.

### T1.3 Zero-allocation path rewriting (plan §1.2b) — M

**Modules:** `libc-shim`

- [ ] **T1.3a** Refactor `iorewrite0` in `libc-shim/src/iorewrite.h:5-19`: stack buffer
      (`char[PATH_MAX]`) or `std::string_view` fast path when no prefix in
      `shim::rewrite_filesystem_access` matches; only heap-allocate on an actual rewrite hit.
      The two-arg variant (`iorewrite.h:35`) and the `org(...)` wrappers at lines 24/35 must keep
      returning valid `const char*` lifetimes — watch dangling views.
- **Acceptance:** T0 `open`/`stat` syscall path shows no heap allocations (Instruments alloc trace
  or `strace`-independent malloc counter); no behavior change for rewritten prefixes.

### T1.4 errno translation hot path (plan §1.2c) — S

**Modules:** `libc-shim`

- [ ] **T1.4a** In `libc-shim/src/errno.h` (around lines 48–67): remove `try/catch` and the RAII
      `make_destroy_invoker` from the noexcept C wrappers (`read`, `write`, `close`, `lseek`);
      translate errno only when the host call returns `-1`.
- **Acceptance:** builds clean with `-fno-exceptions`-ish assumptions intact; T0 frame-time smoke.

### T1.5 pthread / concurrency hot path (plan §1.3) — L

**Modules:** `libc-shim`

- [ ] **T1.5a (M, Linux)** In-place `pthread_mutex_t`: store Linux's 40-byte
      `::pthread_mutex_t` directly inside `bionic::pthread_mutex_t` (`int32_t data[10]`), see
      `libc-shim/src/pthreads.h:90-116` + `pthreads.cpp:307-346`. Removes a `malloc` + indirection
      per lock/unlock. `static_assert(sizeof(::pthread_mutex_t) <= sizeof(bionic::pthread_mutex_t))`.
      Check `PTHREAD_MUTEX_INITIALIZER`-style constants and cond/rwlock interplay.
- [ ] **T1.5b (M, macOS)** `sizeof(::pthread_mutex_t) == 64` > 40 bytes, so in-place doesn't fit:
      replace per-mutex `malloc`/`free` with a lock-free slab pool of 64-byte slots. Same for cond
      vars if the same pattern exists.
- [ ] **T1.5c (S)** `shim::pthread_once` (`pthreads.cpp:498-512`): replace the
      `std::this_thread::yield()` spin at line 511 with `::pthread_once` semantics or a futex/ulock
      wait (`ulock_wait` on macOS / `futex` on Linux).
- **Acceptance:** stress test — world load + 10-min gameplay + world save on both platforms;
  T0 `open`/frame-time unaffected; no deadlocks (watch `THREAD_Mover` interaction in
  `mcpelauncher-client/src/thread_mover.cpp`).

### T1.6 Asset loading & event loop (plan §1.4) — M

**Modules:** `mcpelauncher-client`

- [ ] **T1.6a (S)** `fake_assetmanager.cpp:61`: `ret->buffer = content;` → `ret->buffer =
      std::move(content);` (verify `AAsset` lifetime — buffer must outlive the asset handle).
      Follow-up: mmap large read-only assets instead of heap copies (size threshold, e.g. >1 MB).
- [ ] **T1.6b (M)** `fake_looper.cpp:126-156` `FakeLooper::pollAll`: replace the per-FD
      `poll(&f, 1, 0)` loop at line 145 with one `poll(fds.data(), fds.size(), 0)` per call, then
      dispatch ready FDs. Preserve `ALooper_pollAll` callback semantics (`jni_support.cpp:340`
      drains with timeout 0 — must not block).
- [ ] **T1.6c (M)** `jni/sdl3audio.cpp:39-50`: replace the `sleep_for(1ns)` spin (lines 40/49) with
      an adaptive sleep or a pull-based SDL3 audio stream callback, matching the pattern in
      `fake_audio.cpp` (~line 113).
- **Acceptance:** T0 startup target (>30% with T1.1) and CPU-while-idle-in-menu drops measurably
  (audio thread no longer spins).

---

## Phase 2 — Graphics & platform-native rendering

### T2.1 macOS: ANGLE Metal + V8 JIT (plan §2.1) — L

**Modules:** `mcpelauncher-client`

- [ ] **T2.1a (M)** `main.cpp:258`: currently `setenv("ANGLE_DEFAULT_PLATFORM", "vulkan", true)`.
      Switch macOS to `"metal"` (GLES → ANGLE → Metal, dropping the MoltenVK hop). Gate per-platform;
      keep `vulkan` fallback behind an env override. Compare FPS/frame-pacing with T0.
- [ ] **T2.1b (S)** `gl_core_patch.cpp:11` (`vaoMap`, used in `glUseProgram` ~lines 81-89 per plan):
      replace `std::unordered_map<unsigned int, unsigned int>` with a flat vector indexed by program
      ID and cache `lastBoundVAO` to skip redundant `glBindVertexArray`.
- [ ] **T2.1c (L)** V8 JIT on Apple Silicon: `main.cpp:152-153` passes `--jitless` (comment explains
      why). Replace with `MAP_JIT` + `com.apple.security.cs.allow-jit` entitlement; keep `--jitless`
      on Intel/Rosetta until proven stable. Requires codesign changes in the DMG/packaging flow
      (macos-builder) — verify with a locally signed build first.
- **Acceptance:** JS/scripting benchmark (T0.1 add-on) with JIT vs jitless; frame pacing ≥ current;
  no JIT crashes after 30 min play.

### T2.2 Frame pacing & V-Sync (plan §2.2) — M

**Modules:** `mcpelauncher-client` (+ `game-window` if `setSwapInterval` is missing on a backend)

- [ ] **T2.2a (S)** `fake_egl.cpp:129`: wire up the commented-out
      `((GameWindow *)currentDrawSurface)->setSwapInterval(interval);` in `eglSwapInterval`.
      Reconcile with `imgui_ui.cpp:412/731` which already drives window-level vsync from settings —
      one source of truth for swap interval.
- [ ] **T2.2b (S)** `fake_swappygl.cpp:7-10`: implement `SwappyGL_getRefreshPeriodNanos` and
      `SwappyGL_getSupportedRefreshPeriodsNS` from SDL3 display refresh metadata (fall back to 60 Hz).
      `SwappyGL_setSwapIntervalNS` (line 14) is currently a no-op stub — connect or keep stubbed
      with a comment.
- [ ] **T2.2c (S)** `fake_egl.cpp:114-119`: `eglSwapBuffers` uses `try_lock` on
      `swapBuffersCallbacksLock`; per plan, guard with an atomic "callbacks registered" flag so the
      zero-mod case takes no lock at all. Note: hooks can be registered at runtime
      (`fake_egl.cpp:160-162`) — flag update must be synchronized with registration.
- **Acceptance:** measurable improvement in frame-time variance (1% lows) with vsync on; mods that
  hook swap still work.

### T2.3 Standardize windowing on SDL3 (plan §2.3) — L

**Modules:** `game-window`, superproject

- [ ] **T2.3a** Validate `GAMEWINDOW_SYSTEM=SDL3` end-to-end on macOS and Linux: windowing, input,
  gamepad (`gamecontrollerdb`), audio (`USE_SDL3_AUDIO`), DPI/resize, text input
  (`text_input_handler.cpp`).
- [ ] **T2.3b** Flip `GAMEWINDOW_SYSTEM_DEFAULT` (`game-window/BuildSettings.cmake`) to SDL3 once
  T2.3a passes; then delete or deprecate EGLUT/GLFW paths and the `eglut`/`linux-gamepad` submodule
  wiring in root `CMakeLists.txt` (lines 106-111) — as a separate cleanup commit.
- **Acceptance:** default build uses SDL3 on both platforms; EGLUT/GLFW still buildable until the
  cleanup commit lands.

### T2.4 Windows x64/arm64 support (plan §2.4) — XL epic, split into sub-epics

**Modules:** `mcpelauncher-linker`, `libc-shim`, `epoll-shim`, `game-window`, superproject

- [ ] **T2.4a** Linker memory backend: `mcpelauncher-linker` virtual-memory mapping → `VirtualAlloc`
      (`PAGE_EXECUTE_READWRITE`/`PAGE_EXECUTE_READ`), W^X where possible.
- [ ] **T2.4b** ABI thunk layer for Win32/ARM64EC calling conventions at the game boundary.
- [ ] **T2.4c** `libc-shim` Win32 filesystem/IO backends (paths, `epoll` → IOCP — coordinate with
      T3.2b).
- [ ] **T2.4d** ANGLE D3D11/12 backend behind the same FakeEGL surface; SDL3 window already has
      Win32 support (T2.3 helps here).
- **Acceptance (epic-level):** MC Bedrock boots to menu on Windows x64 with software rendering,
  then hardware rendering. Each sub-epic gets its own plan before work starts.

---

## Phase 3 — Multi-language architecture

### T3.1 C++20/23 modernization (plan §3.1) — L

**Modules:** `libjnivm`, `mcpelauncher-core`, root CMake

- [ ] **T3.1a** Bump `CMAKE_CXX_STANDARD` (root `CMakeLists.txt:5` sets 17) to 20; fix fallout
  submodule-by-submodule (each submodule has its own CMakeLists — check the tightest
  `cmake_minimum_required` first, e.g. `mcpelauncher-client` declares 2.6...4.0).
- [ ] **T3.1b** Hot-path modernization: `std::string_view`/`std::span` in JNI descriptor handling and
  symbol resolution; flat hash maps (`ankerl::unordered_dense` or `absl::flat_hash_map`) replacing
  `std::unordered_map` in `core_patches.cpp:60`, `fake_egl.cpp:25/166`, `jni_support.cpp` symbol
  tables — measure before/after with T0.
- [ ] **T3.1c** Clang + ThinLTO across macOS and Linux builds (supersedes/extends T1.1c's LTO flag).
- **Acceptance:** identical behavior with sanitizers (ASan/UBSan build) on a smoke run; T0 shows
  reduced per-call allocation counts.

### T3.2 Low-level shims in C23 / Zig (plan §3.2) — XL

**Modules:** `epoll-shim`, optionally `libc-shim`, `mcpelauncher-linker`

- [ ] **T3.2a** Rewrite `epoll-shim/src/epoll.c` (~lines 32-108 encode per-FD state in 12 kevents):
      in-process user-space FD state table so `epoll_ctl` is 1 syscall instead of ~5. kqueue remains
      the kernel backend; add benchmarks (T0 `epoll_ctl` counts must drop).
- [ ] **T3.2b** Windows IOCP/wepoll backend behind the same C ABI (feeds T2.4c).
- [ ] **T3.2c (optional, decide after T3.2a)** Evaluate Zig for `libc-shim`/`mcpelauncher-linker`
      to guarantee zero hidden allocations + unified cross-compilation. Go/no-go decision recorded
      in `plan.md` before any code is ported.
- **Acceptance:** MC gameplay regression pass on macOS + Linux; `strace -c` shows the predicted
  syscall reduction.

### T3.3 Rust service layer `mcpelauncher-services` (plan §3.3) — XL

**Modules:** new crate(s) + `msa-daemon-client`, `simple-ipc`, `daemon-utils`, `mcpelauncher-client`
(`jni/lib_http_client*`)

- [ ] **T3.3a** Scaffold: Cargo workspace, `cbindgen` C ABI, staticlib linked from CMake
  (must work for macOS arm64/x64 + Linux x64/arm64; document toolchain requirements).
- [ ] **T3.3b** Migrate Xbox Live / MSA auth + HTTP/WS (`lib_http_client`,
  `lib_http_client_websocket.cpp`, `msa-daemon-client`) to `tokio` + `reqwest` + `rustls`.
- [ ] **T3.3c** APK/XAPK extraction & asset pipeline (`mcpelauncher-apkinfo`,
  `FakeAssetManager` backing): parallel ZIP (`rayon` + `zip`), mmap'd assets (completes T1.6a's
  follow-up).
- [ ] **T3.3d** Replace `simple-ipc`/`RpcCallbackServer` with a cross-platform async IPC channel.
- **Acceptance:** Xbox login flow works end-to-end against the webview + daemon paths; no C++/Rust
  memory ownership across the FFI boundary without documented ownership rules.

---

## Suggested order & dependencies

```
T0 ──► T1.1a ──► T1.1b ──► T1.1c
 │                        │
 ├──► T1.2, T1.3, T1.4 (independent quick wins, parallel-safe)
 ├──► T1.5 (after T1.1b if allocators interplay)
 └──► T1.6 (independent)

T2.2, T2.1b          — independent of Phase 1
T2.1a                — after T2.2 (both touch frame presentation)
T2.1c                — independent; needs packaging coordination
T2.3 ──► T2.4        — Windows builds on SDL3 + epoll IOCP
T3.2b ──► T2.4c      — shared IPC/IO backend work
T3.1                 — any time; do before large T3.3 C++-surface refactors
T3.3                 — after T3.1; T3.3c after T1.6a
```

- Milestone A (quick wins): T0 + T1.2 + T1.3 + T1.4 + T1.6 → measurable startup/IO gains.
- Milestone B (deep perf): T1.1 + T1.5 + T2.1 + T2.2 → allocator, threading, GPU presentation.
- Milestone C (platform): T2.3 + T2.4.
- Milestone D (architecture): T3.1 + T3.2 + T3.3.

## Open questions (resolve before their tasks, not before starting)

- T1.1b: which buffers cross the game/host heap boundary today? (spike inside the task)
- T2.1c: is codesigning/entitlement flow owned here or in `macos-builder`?
- T3.2c: is Zig actually adopted, or does C23 suffice? (explicit go/no-go)
- T3.3: does `cll-telemetry` (already C++, with the only GTest suite) migrate to Rust too, or stay?
