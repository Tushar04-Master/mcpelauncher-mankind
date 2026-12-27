# Project MANKIND — Cross-Platform Performance & Architecture Plan

**Target Platforms:** macOS (Apple Silicon & Intel), Linux (x86_64 & ARM64), Windows (x86_64 & ARM64)  
**Core Stack:** **C++20/23** (Compatibility Engine & ABI Core) + **C23 / Zig** (Zero-Overhead Syscall & ELF/PE Shims) + **Rust** (Launcher Services, Auth Daemon, Asset/APK Pipeline) + **Native Graphics Backends** (ANGLE Metal / D3D11-12 / Native GLES)

---

## Executive Summary

Because ~95%+ of runtime CPU/GPU work executes inside the precompiled Android `libminecraftpe.so` binary and the host GPU driver, maximum cross-platform performance comes from:
1. **Eliminating translation & syscall tax** in the compatibility shims (`libc-shim`, `epoll-shim`, `FakeEGL`, `GLCorePatch`).
2. **Matching native graphics & memory subsystems** directly on each OS (Metal via ANGLE on macOS, D3D11/12 via ANGLE on Windows, native GLES/EGL on Linux, and `snmalloc` across both C++ and C allocations).
3. **Isolating non-ABI services** (APK extraction, Xbox Live/MSA auth, HTTP/WebSocket, UI) into memory-safe, async **Rust** modules while keeping the hot ABI boundary in **C++20/23 + C23/Zig**.

---

## Phase 1 — Immediate High-Impact Optimizations (Current C++ Codebase)

These optimizations can be applied directly to the existing codebase with minimal architectural risk.

### 1.1 Memory Allocator Unification (`CMakeLists.txt`, `libc-shim`)
- [ ] **Enable `snmalloc` by default** in [CMakeLists.txt](CMakeLists.txt#L85) (`option(USE_SNMALLOC "..." ON)`).
- [ ] **Route C allocations to `snmalloc`:** Update [libc-shim/src/common.cpp](libc-shim/src/common.cpp#L632-L650) (`add_malloc_shimmed_symbols`) so `malloc`, `calloc`, `realloc`, `free`, `memalign`, and `posix_memalign` inside `libminecraftpe.so` use `snmalloc` rather than falling back to host `libmalloc` / glibc `ptmalloc2`.
- [ ] **Enable Release LTO & Target ISA flags:** Configure `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON` (LTO) and baseline SIMD flags (`-march=x86-64-v2` on x86_64, `-mcpu=apple-m1` on macOS ARM64).

### 1.2 macOS Disk I/O & Filesystem Hitches (`libc-shim`)
- [ ] **Replace `F_FULLFSYNC` with `fsync`:** In [libc-shim/src/common.cpp](libc-shim/src/common.cpp#L449-L453), `shim::fdatasync` currently calls `fcntl(fildes, F_FULLFSYNC)`, stalling chunk/LevelDB writes by 10–50 ms per flush. Replace with `::fsync(fildes)` (optionally gated behind an env flag if strict power-loss durability is requested).
- [ ] **Zero-allocation path rewriting:** Refactor `iorewrite0` in [libc-shim/src/iorewrite.h](libc-shim/src/iorewrite.h#L5-L19) to avoid constructing/returning a heap-allocated `std::string` on every `open`/`stat`/`access` syscall when no prefix in `shim::rewrite_filesystem_access` matches. Use a stack buffer (`char[PATH_MAX]`) or `std::string_view` fast path.
- [ ] **Streamline `errno` translation on macOS:** In [libc-shim/src/errno.h](libc-shim/src/errno.h#L48-L67), remove `try/catch` and RAII `make_destroy_invoker` from noexcept C wrappers (`read`, `write`, `close`, `lseek`), and only translate `errno` when the host call returns an error (`-1`).

### 1.3 Pthread & Concurrency Hot Path (`libc-shim`)
- [ ] **In-place `pthread_mutex_t` on 64-bit Linux:** In [libc-shim/src/pthreads.h](libc-shim/src/pthreads.h#L90-L116) and [libc-shim/src/pthreads.cpp](libc-shim/src/pthreads.cpp#L307-L346), store Linux's 40-byte `::pthread_mutex_t` directly inside `bionic::pthread_mutex_t` (`int32_t data[10]`, 40 bytes) to eliminate `malloc()` per mutex and pointer indirection on every `lock`/`unlock`.
- [ ] **Pool-allocate macOS mutex/cond wrappers:** On macOS (`sizeof(::pthread_mutex_t) == 64`), replace individual `malloc`/`free` calls with a lock-free slab pool.
- [ ] **Fix `pthread_once` spin-yield:** Replace the `std::this_thread::yield()` loop in [libc-shim/src/pthreads.cpp](libc-shim/src/pthreads.cpp#L510-L512) with `::pthread_once` or a futex/ulock wait.

### 1.4 Asset Loading & Event Loop (`mcpelauncher-client`)
- [ ] **Eliminate double-copy in `AAssetManager_open`:** In [mcpelauncher-client/src/fake_assetmanager.cpp](mcpelauncher-client/src/fake_assetmanager.cpp#L56-L62), change `ret->buffer = content;` to `ret->buffer = std::move(content);`, and migrate large read-only assets to `mmap()`.
- [ ] **Batch `poll()` calls in `FakeLooper::pollAll`:** In [mcpelauncher-client/src/fake_looper.cpp](mcpelauncher-client/src/fake_looper.cpp#L141-L156), consolidate per-FD `poll(&f, 1, 0)` syscalls into a single `poll(fds.data(), fds.size(), 0)` call per frame.
- [ ] **Fix audio spin-sleep:** Replace `std::this_thread::sleep_for(std::chrono::nanoseconds(1))` in [mcpelauncher-client/src/jni/sdl3audio.cpp](mcpelauncher-client/src/jni/sdl3audio.cpp#L39-L50) with an adaptive sleep or pull-based SDL3 audio stream callback (matching [fake_audio.cpp](mcpelauncher-client/src/fake_audio.cpp#L113)).

---

## Phase 2 — Graphics & Platform-Native Rendering Pipeline

The highest FPS and frame-pacing gains come from minimizing OpenGL ES translation layers on each OS.

### 2.1 macOS: Direct Metal via ANGLE + Native V8 JIT
- [ ] **Use ANGLE Metal backend directly:** In [mcpelauncher-client/src/main.cpp](mcpelauncher-client/src/main.cpp#L250-L275), migrate from `ANGLE_DEFAULT_PLATFORM=vulkan` (GLES → ANGLE → Vulkan → MoltenVK → Metal) to `ANGLE_DEFAULT_PLATFORM=metal` (GLES → ANGLE → Metal), removing the MoltenVK translation layer.
- [ ] **Optimize `GLCorePatch` for legacy versions:** In [mcpelauncher-client/src/gl_core_patch.cpp](mcpelauncher-client/src/gl_core_patch.cpp#L81-L89), replace `std::unordered_map` VAO lookup in `glUseProgram` with a flat vector indexed by program ID, and cache `lastBoundVAO` to skip redundant `glBindVertexArray` calls.
- [ ] **Enable V8 JIT on Apple Silicon:** In [mcpelauncher-client/src/main.cpp](mcpelauncher-client/src/main.cpp#L150-L157), replace `--jitless` on `macOS arm64` with proper `MAP_JIT` + `com.apple.security.cs.allow-jit` code-signing entitlements so JavaScript/scripting runs JIT-compiled.

### 2.2 Frame Pacing & V-Sync (`FakeEGL` & `FakeSwappyGL`)
- [ ] **Wire `eglSwapInterval`:** Uncomment and connect `((GameWindow *)currentDrawSurface)->setSwapInterval(interval);` in [mcpelauncher-client/src/fake_egl.cpp](mcpelauncher-client/src/fake_egl.cpp#L128-L131).
- [ ] **Implement `SwappyGL` timing hooks:** Populate `SwappyGL_getRefreshPeriodNanos` and `SwappyGL_getSupportedRefreshPeriodsNS` in [mcpelauncher-client/src/fake_swappygl.cpp](mcpelauncher-client/src/fake_swappygl.cpp#L7-L10) using SDL3 display refresh metadata.
- [ ] **Skip lock when no swap callbacks exist:** In [mcpelauncher-client/src/fake_egl.cpp](mcpelauncher-client/src/fake_egl.cpp#L114-L119), guard `swapBuffersCallbacksLock` with an atomic flag so `eglSwapBuffers` does zero locking when no mods hook frame swap.

### 2.3 Unified Windowing (`SDL3` across macOS, Linux, Windows)
- [ ] **Standardize on SDL3 (`-DGAMEWINDOW_SYSTEM=SDL3`):** Unify windowing, input, Wayland/X11, Cocoa, Win32, and audio on SDL3 ([game-window/src/window_sdl3.cpp](game-window/src/window_sdl3.cpp)) instead of maintaining separate EGLUT/GLFW/SDL3 subsystems.

### 2.4 Windows Support Architecture
- [ ] **Graphics:** Use **ANGLE (Direct3D 11 / D3D12 backend)** for OpenGL ES → DirectX translation with minimal driver overhead.
- [ ] **Linker / Binary Loading:** Extend `mcpelauncher-linker` virtual memory mapping to `VirtualAlloc` (`PAGE_EXECUTE_READWRITE` / `PAGE_EXECUTE_READ`) and map Windows ABI / PE ↔ SysV/ARM64 ABI calling convention thunks where needed.

---

## Phase 3 — Next-Gen Multi-Language Architecture (The "Best of the Best" Stack)

To maximize long-term performance, maintainability, and cross-platform reach across **macOS, Linux, and Windows**, split the launcher cleanly along ABI vs. service boundaries:

```
┌──────────────────────────────────────────────────────────────────────┐
│                   Minecraft: Bedrock (libminecraftpe.so)             │
└──────────────┬───────────────────────────────────────┬───────────────┘
               │ C / C++ ABI + ELF Symbols             │ JNI / Sockets / Files
┌──────────────▼───────────────────────┐ ┌─────────────▼───────────────┐
│   Core Compatibility Engine          │ │  Platform & Network Services│
│   [C++20/23 + C23 / Zig]             │ │  [Rust]                     │
│                                      │ │                             │
│ • ELF Loader & Relocator (Linker)    │ │ • APK/XAPK Extractor & VFS  │
│ • Bionic libc / pthread / fs Shims   │ │ • MSA / Xbox Live Auth      │
│ • libjnivm (C++20 Compile-Time JNI)  │ │ • Async HTTP/WS (tokio)     │
│ • FakeEGL / SwappyGL / GL Core Patch │ │ • Launcher UI / IPC Daemon  │
│ • In-process epoll→kqueue/IOCP table │ │ • Telemetry / Crash Upload  │
└──────────────┬───────────────────────┘ └─────────────┬───────────────┘
               │                                       │
┌──────────────▼───────────────────────────────────────▼───────────────┐
│          Host OS & Native GPU Backends (SDL3 + snmalloc)             │
│   • macOS: ANGLE (Metal) + kqueue + Darwin                           │
│   • Linux: Native GLES/EGL + epoll + glibc                           │
│   • Windows: ANGLE (D3D11/12) + IOCP + Win32                         │
└──────────────────────────────────────────────────────────────────────┘
```

### 3.1 Upgrade Core Engine to **C++20/23**
- Modernize `libjnivm` and `mcpelauncher-core` with `std::string_view`, `std::span`, `constexpr` descriptor hashing, and flat hash maps (`ankerl::unordered_dense` / `absl::flat_hash_map`) to eliminate per-call `std::string` allocations on JNI and symbol resolution.
- Compile with **Clang + ThinLTO** across all 3 platforms for consistent optimization and sanitizer support.

### 3.2 Rewrite Low-Level Syscall & Event Shims in **C23 / Zig**
- **Replace `epoll-shim` (`kqueue` `EVFILT_USER` round-trips):** In [epoll-shim/src/epoll.c](epoll-shim/src/epoll.c#L32-L108), replace the 12-kevent-per-FD kernel state encoding with an in-process user-space FD state table (reducing `epoll_ctl` from 5 syscalls to 1), and add a Windows `IOCP`/`wepoll` backend behind the same C ABI.
- **Zig as Cross-Compiler & Shim Layer (Optional):** Use Zig's `@cImport` and explicit allocator model for `libc-shim` and `mcpelauncher-linker` to guarantee zero hidden allocations and unified Linux/macOS/Windows cross-compilation.

#### T3.2c decision (MAN Two, Linux, 2026-12-11) — **NO-GO for a Zig rewrite; keep Zig as a C/C++ compiler**

Go/no-go for porting `libc-shim` and `mcpelauncher-linker` to Zig. Evidence from the Linux
x64 box, where Zig 0.17.1 is *already* the toolchain (`zig cc` / `zig c++` → clang 22, `ld.lld`)
and builds this whole tree: both windowing configs, 473/473 targets, and 169 shim/unit checks.

**Why not a rewrite:**

1. **It is not a port, it is a rewrite.** `libc-shim` is C++ with exceptions, the STL and libc++
   (`libc++_shared.so` is loaded by the game), and `mcpelauncher-linker` manipulates ELF/`dlopen`
   in C++. Zig cannot consume C++ headers (`@cImport` is C-only), has no exceptions, no STL and
   limited C++ ABI interop — the two modules would be rebuilt from scratch and would lose the
   ABI compatibility they exist to provide.
2. **"Zero hidden allocations" is already reachable in C++.** The shim's allocator is owned by us
   (malloc hooks), and the measured hot paths already hit zero: T1.3a measured 1000 `iorewrite`
   calls at 0 allocations (was 1000), and T1.5a stores the host `pthread_mutex_t` in place, so a
   mutex costs no `malloc`/`free` either. An explicit Zig allocator model would add a rewrite to
   solve a problem that is already measured and fixed in the current code.
3. **"Unified cross-compilation" is not achievable with this tree.** Zig would still need the
   target sysroots (glibc/musl/macOS/Windows); this box has exactly one (Linux x64) and no macOS
   or Windows sysroots. MAN One builds with Xcode's clang and MAN WIN with MSVC/clang-cl, so the
   macOS and Windows halves would keep their own compilers — "unified" would be one compiler for
   Linux plus two for everyone else.
4. **Concrete maintenance cost is already visible.** Zig is clang, but not flag-identical: it
   rejects the standard `-march=x86-64-v2` and spells the same target `x86_64_v2` (T3.1c hit this
   and now accepts both spellings). Every "portable" build flag in this repo has to be checked
   against two spellings; a Zig rewrite multiplies that across the whole build.

**What Zig *is* good for here — and what stays:** Zig as the C/C++ **driver**, which is how it is
already used. It builds every target and every test with no root and no system dev packages, and
that is worth keeping. That is a toolchain decision, not a source-language one.

**The tractable part of §3.2 stays as planned:** the pure-C shims (`epoll-shim` in T3.2a, and any
new C shim) are written in C23 with the project's existing clang/gcc — that composes with all
three platforms' compilers and needs no new toolchain.

**Revisit triggers:** (a) a pure-C, fully-owned-ABI component that must be cross-compiled to macOS
and Windows from Linux with no other toolchain available; (b) a measurement showing hidden
allocations in a hot path that C++ cannot remove; (c) MAN One's or MAN Win's compilers failing to
deliver the T3.1c baseline ISA/ThinLTO, where Zig's multi-target LTO would become the unifier.
Note this decision is provisional in the order given by the plan: T3.2a (MAN One's `epoll-shim`
rewrite) lands first, and if it shows C23 is not enough for the FD state table, this decision is
re-opened.

### 3.3 Migrate Surrounding Services to **Rust** (C-ABI Static Library)
Move non-hot-path, security-sensitive, and I/O-heavy components into a Rust crate (`mcpelauncher-services`) linked statically via C ABI (`cbindgen`):
- **Xbox Live / MSA Auth & WebSocket/HTTP (`lib_http_client`, `msa-daemon-client`):** Replace custom OpenSSL/cURL/IPC boilerplate with `tokio` + `reqwest` + `rustls`.
- **APK/XAPK & Asset Pipeline:** Parallel ZIP decompression (`rayon` + `zip`) and memory-mapped asset serving.
- **IPC & File Handler:** Replace `RpcCallbackServer` and `simple-ipc` with a clean cross-platform async IPC channel (Unix domain sockets / Windows named pipes).

---

## Success Metrics & Verification Checklist

- [ ] **Startup Time:** Measure time from `main()` to first `eglSwapBuffers` frame (target: >30% reduction via `snmalloc`, LTO, and `AAssetManager` `std::move`/`mmap`).
- [ ] **Frame Time & 1% Lows:** Profile `eglSwapBuffers` + `glUseProgram` + chunk-save (`fdatasync`) spikes on macOS and Linux using Tracy / Instruments / `perf`.
- [ ] **Syscall Count:** Trace `open`/`stat`/`epoll_ctl`/`poll` frequency per frame with `dtruss` (macOS) and `strace -c` (Linux).
- [ ] **Scripting Benchmarks:** Compare V8 JS execution on macOS Apple Silicon with JIT enabled vs. `--jitless`.
