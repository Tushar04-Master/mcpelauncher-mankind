# Linux x64 baseline (T0.7) — 2026-12-16

Recorded by **MAN Two** on the Linux box (no root, user-local toolchain; see `tasks.md`
for the environment notes). This is the Linux counterpart of the macOS-style
`baseline-2026-12-04.md`.

**What this document can and cannot contain.** The launcher runs the *licensed*
`libminecraftpe.so` from a purchased Bedrock APK and opens a real window. This box has
**no Bedrock assets** (only the Java `~/.minecraft`) and **no display** (no X11/Wayland)
and **no GPU**, so every number that requires the game running could not be recorded.
Those rows are marked `BLOCKED` below, each with the exact command that produces them,
so the next person on a machine with the game closes them in minutes.

## 1. Build matrix

Two windowing configurations were built and verified; `BUILD_UI` is back on (X.1).

| Configuration | Result | Targets | Binary |
| --- | --- | --- | --- |
| `-DBUILD_UI=ON -DGAMEWINDOW_SYSTEM=SDL3` (the UI build) | ✅ 242/242 | 242 | `mcpelauncher-client` 87.5 MB |
| `-DBUILD_UI=OFF -DGAMEWINDOW_SYSTEM=SDL3` (client-only) | ✅ 473/473 | 473 | 84.8 MB (LTO) |
| `-DBUILD_UI=OFF` (default windowing = EGLUT) | ✅ 455/455 | 455 | 88.0 MB |
| `-DBUILD_UI=ON` + Qt6 | ✅ see above | — | `mcpelauncher-webview` 5.4 MB, `mcpelauncher-error` 1.7 MB |

Command:

```sh
. /run/media/anuvab/EXTRA/.toolchain/env.sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_UI=ON -DGAMEWINDOW_SYSTEM=SDL3 \
      -DCMAKE_EXE_LINKER_FLAGS="$MANKIND_EXE_LINKER_FLAGS" \
      -DSDL_PIPEWIRE=OFF -DSDL_CAMERA=OFF -DSDL_KMSDRM=OFF
cmake --build build -j 8
```

Notes about the two knobs and the linker flag:

* `MANKIND_EXE_LINKER_FLAGS` (`-fsanitize=undefined` + the sysroot rpath) is needed by a
  fresh build directory because `ext/curl` 8.21 is UBSan-instrumented; the flag was
  exported by `env.sh`.
* The three `SDL_*` options are off because the refreshed sysroot reaches the
  pipewire/drm headers and the pinned SDL 3.1.7-preview cannot compile the pipewire path
  with clang 22 (clang turned its implicit pointer conversion into an error). None of the
  three backends is used by the X11/Wayland windowing the launcher runs with.
* LTO + `-march=x86_64_v2` (T3.1c) are on by default; the binary is ~5% smaller than the
  non-LTO one (84.8 MB vs 89.4 MB). `-DMANKIND_LTO=OFF` restores the old flags.

## 2. Process-level numbers (measurable without the game)

| Measurement | Value | How |
| --- | --- | --- |
| Launcher startup, `--version` (to the point it needs a display) | **16–19 ms** wall | `time` loop, 3 runs |
| Client binary size (LTO, SDL3 UI build) | **87.5 MB** | `ls -l` |
| Build tree on disk | 759 MB (`build`), 479 MB (`build-sdl3`) | `du -sh` |

`--version` exits by design on this box (`No available video device`), so the number
covers process start, argument parsing, settings load and the linker shim bootstrap.

## 3. Hot-path numbers (measured, with the before/after each task produced)

Every row names the bench/test that reproduces it, so the numbers can be re-checked or
re-measured on another box.

| Path | Task | Before | After | Script |
| --- | --- | --- | --- | --- |
| Audio queue wait (100 ms of audio above the limit, 48 kHz stereo) | T1.6c | 91.3 ms CPU (91% of one core) for 100.0 ms wall | **0.3 ms CPU (0%) for 100.3 ms wall — 357× less CPU** | `bench/tests/run-audio-wait-bench.sh` |
| Looper poll, 8 idle descriptors | T1.6b | 2198 ns per loop iteration, **8 syscalls** | **553 ns, 1 syscall (4.0× faster)** | `bench/tests/run-looper-poll-bench.sh` |
| `iorewrite` fast path (1000 path calls) | T1.3a | **1000 heap allocations** | **0** | `bench/tests/run-iorewrite-test.sh` |
| JNI class lookup, map `find(const char*)` | T3.1b | 41.3 ns, **1 allocation per lookup** | **28.1 ns, 0 allocations** | `bench/tests/run-jnivm-classlookup-bench.sh` |
| Full `FindClass` (localframe push) | — | — | 657 ns, 5 allocations (unchanged; a known separate cost) | same |
| `pthread_mutex_t` shim lock/unlock | T1.5a | host `pthread_mutex_lock` 27.8 ns | **30.9 ns (parity)** | `bench/tests/run-pthread-mutex-test.sh` |
| `pthread_once` wait phase (8 waiters) | T1.5c | a full core per waiter | **1.3% of one core (0.003 s CPU / 0.201 s wall)** | `bench/tests/run-pthread-once-test.sh` |
| `eglSwapBuffers` with no mod | T2.2c | `try_lock` per swap | **one atomic load, no lock** (1000 dispatches: 0 lock attempts) | `bench/tests/run-swap-callbacks-test.sh` |
| SwappyGL refresh period | T2.2b | 0 (unknown frame duration) | **16.67 ms (60 Hz)** — the display-less fallback, correct here | `bench/tests/run-display-refresh-test.sh` |
| Checks overall | all | — | **235 C++ checks + 10 Rust tests pass** | `bench/tests/*.sh` |

## 4. Syscall counts (partially measurable)

| Path | Task | Status |
| --- | --- | --- |
| Looper poll: one `poll()` per iteration instead of one per descriptor | T1.6b | ✅ measured (4.0× time, N-1 syscalls per iteration) |
| `pthread_once`: `futex(FUTEX_WAIT)` instead of a `yield()` spin | T1.5c | ✅ by construction (the futex path is `SYS_futex` directly); the `strace -c` count needs the game to trigger a once-init |
| `strace -c` of the whole launcher with the game running | T0.7 | **BLOCKED** — needs `libminecraftpe.so` |

## 5. The in-game numbers (BLOCKED — what to run, where)

The task's headline metrics. Each line is what the machine with the game and a display
must produce, so the baseline is comparable to the macOS one.

```sh
# 1. Startup time and syscall counts, in-game
LIBGL_ALWAYS_SOFTWARE=0 strace -c -o strace-startup.log \
    ./build/mcpelauncher-client/mcpelauncher-client --game-dir <apk-extracted-dir>
#    -> wall time to the menu, and the syscall histogram (T0.7's headline number)

# 2. CPU while idle in the main menu (the T1.6c audio spin and the T1.6b poll loop show here)
timeout 60 ./build/mcpelauncher-client/mcpelauncher-client --game-dir <dir> &
PID=$!; sleep 30; pidstat -p $PID 30 1; kill $PID

# 3. Frame pacing with vsync on (T2.2a/b/c acceptance: frame-time variance, 1% lows)
#    MangoHud / DXVK frame stats, or the game's own F3 graph, 5 min in-world

# 4. Audio: no underruns/dropouts with the pipeline at default buffer size
aplay -l  # the device the game opens
```

Why blocked here, concretely: `libminecraftpe.so` is licensed content that only ships in
a purchased APK; `~/.minecraft` on this box is the Java edition. There is no X11/Wayland
session and no GPU driver, so even a fully-extracted game cannot open its window.

## 6. Verdict for the Linux half

* Everything that is measurable **without the game** is measured, and every number that
  changed is attributed to the task that changed it and has a reproducing script.
* The in-game half (startup `strace -c`, idle CPU, frame pacing, audio underruns) needs a
  display, a GPU and the licensed APK. The commands to produce them are in §5; nothing in
  them depends on this box's toolchain.
* This is the same split as T2.3a's validation (`bench/sdl3-linux-validation.md`): build
  and code-level completeness verified here, runtime UX deferred to a machine that can
  run the game.
---

## 7. The headless display attempt (added 2026-12-16)

After the first version of this document, a headless **X11 session was built** into the
toolchain to move the "no display" boundary as far as the box allows. What was installed
and what it buys:

| Piece | Package(s) | Verified |
| --- | --- | --- |
| X server | `xorg-server`, `xorg-server-xvfb`, `xorg-server-common`, `libxfont2`, `libfontenc`, `libpciaccess`, `libtirpc`, `rpcsvc-proto`, `libxcvt`, `nettle` 3.10 (`.so.8`) + 4.0 (`.so.9`), `libunwind`, `xkeyboard-config`, `xbitmaps` | ✅ `Xvfb :99 -screen 0 1280x720x24 +extension GLX +render` runs |
| Display tools | `xorg-xdpyinfo`, `mesa-utils` | ✅ `xdpyinfo` reports 1280x720, 24 planes |
| Software GL | `mesa`, `llvm`, `llvm-libs`, `spirv-tools`, `lm_sensors`, `libedit`, `ncurses` | ✅ **`eglInitialize` succeeds with EGL 1.5 / Mesa Project** on `:99` (llvmpipe) |
| launcher behaviour | — | ✅ **works**: the launcher runs its whole startup on `:99` — GL context, settings, linker, path redirects, host libs — and stops only at `Could not find the game … libminecraftpe.so` (the licensed binary, which is not on this box) |
| window proof | — | ✅ `xwininfo -root -tree` shows `"mankind-xvfb-hold" 320x200+480+260`, and the same SDL/EGL window reports `GL: llvmpipe (LLVM 23.1.5) | OpenGL ES 3.2 Mesa 26.3.2` |

## 7a. The recipe that makes it work (the three non-obvious steps)

It took more than installing packages; the three things a rebuild on another box must
get right are worth writing down:

1. **SDL must be configured with GLX, and its result must not be cached stale.** The GLX
   compile check (`HAVE_OPENGL_GLX`) is cached in the *top-level* `build/CMakeCache.txt`;
   the tree had been configured before Mesa's headers were installed, so the check result
   stayed "failed" and the build behaved as if GLX did not exist. `rm -rf build` (not just
   `build/sdl3`) is required after installing Mesa.
2. **GLX is a dead end under Xvfb here.** Xvfb refuses a 32-bit screen ("Couldn't add
   screen"), and Mesa's GLX needs a 32-bit RGB visual — `glxinfo` ends with *"couldn't
   find RGB GLX visual or fbconfig"*. The way out is SDL's EGL route: `SDL_VIDEO_FORCE_EGL=1`
   (SDL3 falls back to `SDL_EGL_LoadLibrary` instead of GLX), plus `SDL_VIDEO_EGL_PLATFORM=x11`
   — without the platform hint Mesa's EGL probes Wayland first and segfaults in
   `wl_proxy_create_wrapper`.
3. **glvnd does not see the sysroot.** `libEGL.so` finds no vendor without
   `__EGL_VENDOR_LIBRARY_DIRS=<sysroot>/usr/share/glvnd/egl_vendor.d` (it reads the host
   `/usr/share/glvnd`), and the runtime chain also needs `LIBGL_ALWAYS_SOFTWARE=1`
   (llvmpipe: no GPU here) and `LD_LIBRARY_PATH=<sysroot>/usr/lib`.

`.toolchain/xvfb-env.sh` carries all of it (source it after `env.sh`): it starts Xvfb on
`:99` with `+extension GLX +render`, exports the four variables above, and re-uses the
launcher's own rpath. With a fresh build tree (see 1.) the full build is green and
`mcpelauncher-client` runs on the virtual display until it asks for the game.

## 7b. Where the boundary now sits

The launcher **runs on a headless display** through its whole startup: GL context
(Mesa/llvmpipe/GLES 3.2 over EGL), settings, linker, bionic path redirects, host library
loads, and then `Could not find the game: lib/x86_64/libminecraftpe.so` — the licensed
binary. Startup on that path measures **74–78 ms** (3 runs) against the 16–19 ms of §2
(which stopped before creating a window).

What is missing is unchanged and stays hardware/licence bound: the `libminecraftpe.so`
itself (§5's commands), and with it every in-game metric. Everything up to that missing
file is now verified rather than assumed.
