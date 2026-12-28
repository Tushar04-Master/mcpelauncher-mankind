# Project MANKIND

An unofficial, performance-focused fork of [mcpelauncher](https://github.com/minecraft-linux/mcpelauncher-manifest)
that runs the **Android build of Minecraft: Bedrock Edition** on **Linux (x64 / arm64)** and
**macOS (Apple Silicon and Intel)**.

The launcher loads the game's native `libminecraftpe.so` through a custom Android-style ELF
loader and a shim layer (`libc-shim`) that translates Android/bionic calls to the host. This
fork's work is about making that path **faster**, getting **modern Minecraft (1.26+) to boot**,
and **modernizing the codebase** — every change is tracked task-by-task in
[`tasks.md`](tasks.md) and [`plan.md`](plan.md), with reproducible measurements in [`bench/`](bench/).

> **You supply the game.** This is a launcher, not a game distributor: it runs the licensed
> `libminecraftpe.so` from a Bedrock Edition APK you own. No game assets are bundled or implied.

---

## What was broken, and what this fork fixed

| Area | Problem before | Fix in Project MANKIND |
|---|---|---|
| **Hot-path allocations** | Every mutex/cond/rwlock was a `malloc`/`free` pair; the path-rewrite allocator allocated on every call; JNI class lookups built a temporary `std::string` per call | In-place mutexes on Linux, a lock-free-ish slab pool on macOS; zero-allocation `iorewrite` fast path; transparent-hash JNI class lookup (**1 → 0 allocations**) |
| **Syscall & spin overhead** | The event loop polled one FD at a time; the audio thread and `pthread_once` busy-spun a whole core; `epoll_ctl` cost ~5 syscalls | One `poll()` per loop iteration; adaptive audio sleep (**357× less CPU**); `futex`/`ulock` waits; `epoll-shim` rewritten around a user-space FD table (**~6× faster `epoll_ctl`**) |
| **Minecraft 1.26+ wouldn't load** | `pthread_sigmask`/`ldiv`/`frexpl` missing; the ANGLE/Vulkan path was dead code; a widely-shipped `libPlayFabMultiplayer.so` crashes the loader | Those symbols registered; the mvk-angle (Vulkan/MoltenVK) path made reachable; the PlayFab crash **diagnosed as a corrupt game file**, not a loader gap (a clean build of the same library loads and runs) |
| **Allocator** | Naively enabling snmalloc crashed the game (a global `operator new` override handed snmalloc pointers to host dylibs that freed them with libsystem) | Allocator **hooks**: only the *game's* allocations route to snmalloc; the host keeps the system allocator — plus a `MCPelauncher_ALLOC_CANARY` boundary checker |
| **Codebase age** | C++17, no LTO, mixed windowing backends, Qt5 UI that no longer built, no service layer | Whole tree on **C++20**; **ThinLTO + baseline ISA** flags (13.9 % smaller macOS binary); **SDL3** is the default window system; **Qt6** UI port; a Rust (tokio/reqwest/rustls) HTTP + MSA-auth service crate |
| **Reproducibility** | No baseline, no harness, macOS runtime needed manual `install_name_tool` | A benchmark harness (`bench/measure.sh`), per-platform baselines, and automatic SHA-verified ANGLE provisioning on macOS |

The full list, with acceptance criteria and per-task evidence, is in [`tasks.md`](tasks.md).

---

## Build & run

### Prerequisites

| | Linux | macOS |
|---|---|---|
| Toolchain | `git`, `cmake` (3.16+; **4.x needs the policy flag below**), a C/C++ compiler (clang recommended), `ninja-build` (or `make`) | Xcode command-line tools (`git`, `clang`), `cmake`, `ninja` (Homebrew) |
| Audio (optional) | PulseAudio headers (`libpulse-dev`) for the SDL3/Pulse audio backend | — |
| UI only (`BUILD_UI=ON`) | Qt6 (`qt6-base`, `qt6-declarative`, `qt6-webengine`) | Qt6 via Homebrew |

The default build is **client-only** (`BUILD_UI=OFF`) and needs no Qt.

### One command (Linux *and* macOS)

From a checkout that has its submodules, this configures and builds the launcher:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_UI=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 && cmake --build build -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
```

It produces **`build/mcpelauncher-client/mcpelauncher-client`**. On macOS the build also
auto-provisions the pinned, SHA-verified ANGLE frameworks into `build/Frameworks/` (no manual
`install_name_tool`).

Run it against your own Bedrock game directory:

```bash
./build/mcpelauncher-client/mcpelauncher-client -dg "<path-to-your-bedrock-version-dir>"
```

`-dd <data-dir>` and `-dc <cache-dir>` override the default data/cache locations. Pass
`--help` for the full option list.

> **Getting a complete source tree.** This is a superproject of 31 git submodules. The four
> submodules carrying this fork's work (`libc-shim`, `mcpelauncher-client`, `game-window`,
> `epoll-shim`) live on `Tushar04-Master` forks on branch `man-one/wave0`; the remaining
> submodules track `minecraft-linux` upstream. `.gitmodules` currently uses relative URLs, so a
> fresh `git clone --recursive` 404s on the submodules whose fork does not exist yet — pointing
> those entries at their upstream (or creating the forks) is a tracked repo-setup item. Until
> then, the reference checkout is the one whose submodules are already initialized.

---

## Performance: before vs now

Everything below is **measured**, not estimated — each row names the task and the script that
reproduces it (`bench/tests/`). The macOS reference is `bench/baseline-2026-12-04.md`; the Linux
reference is `bench/baseline-linux-2026-12-16.md`.

### Measured hot-path improvements

| Area | Task | Before | After | Gain |
|---|---|---|---|---|
| `epoll_ctl` (ADD+DEL) | T3.2a | 7.70 µs, ~5 syscalls | 1.28 µs, ~2 syscalls | **~6× faster** |
| Audio queue wait (100 ms) | T1.6c | 91.3 ms CPU (91 % of a core) | 0.3 ms CPU (0 %) | **357× less CPU** |
| Looper poll, 8 idle FDs | T1.6b | 2198 ns, 8 syscalls | 553 ns, 1 syscall | **4.0× faster** |
| `pthread_once` wait (8 waiters) | T1.5c | ~1 full core | 1.3 % of one core | **~77× less CPU** |
| JNI class lookup | T3.1b | 41.3 ns, 1 allocation | 28.1 ns, 0 allocations | **~1.5× faster, alloc-free** |
| Path rewrite (`iorewrite`) | T1.3a | 1000 allocations / 1000 calls | 0 allocations | **alloc-free** |
| Mutex/cond/rwlock payload | T1.5a / T1.5b | `malloc`+`free` per object | in-place (Linux) / slab pool (macOS) | **no per-object heap traffic** |
| Game allocator | T1.1b | system allocator | snmalloc (game-only, via hooks) | scalable allocator, canary-verified |
| macOS binary size | T1.1c / T3.1c | 10.07 MB | 8.68 MB | **13.9 % smaller** (ThinLTO) |

### Launcher baseline (menu-idle, no world)

| Platform | Metric | Value |
|---|---|---|
| macOS (Apple M2) | renderer-ready startup proxy | **~1.14 s** |
| macOS (Apple M2) | average process CPU, menu-idle | **~203 %** (100 % = one core) |
| Linux x64 | startup to the point it needs a display | **16–19 ms** |

### Honest limits — read this before quoting a number

- The menu-idle CPU/startup figures are **dominated by the game's own rendering loop** (ANGLE),
  not by the launcher's hot paths, so the optimizations above do **not** move those headline
  numbers much. The wins land exactly where the old code spun, allocated, or syscall'd per
  iteration — audio drain, idle-FD polling, path rewrites, JNI lookups, mutex init/destroy.
- **In-game frame time / fly-through FPS has not been captured.** It needs a gameplay session on
  a machine with the licensed game and a display; the harness and the exact commands are recorded
  (`bench/README.md`, and §5 of the Linux baseline) so it can be closed in minutes on such a box.
  No frame-time number is claimed here, and none should be inferred from the menu-idle CPU.
- Performance claims are only comparable **within the same platform** (macOS baseline vs macOS,
  Linux baseline vs Linux).

---

## Known limitations

- **Minecraft 1.26+** still does not reach the main menu: after the corrupt-PlayFab-file issue
  (T1.7d, diagnosed) a clean library then hits an uncaught `bad_function_call` during PlayFab init
  (**T1.7e**, reproduced and characterized; the throw site needs custom-linker/lldb integration to
  pinpoint). Tracked in `tasks.md`.
- **The UI** (`BUILD_UI=ON`) requires Qt6 and was ported from Qt5 (X.1); the client-only build
  above does not.
- **Xbox live game invites / friend-join** and a few version-specific gameplay bugs are inherited
  from upstream and unresolved.
- Some verification (world save/load, interactive SDL3 input, in-game metrics) needs a machine
  with the licensed game and a display.

---

## Links

- **Task tracker & plan:** [`tasks.md`](tasks.md) · [`plan.md`](plan.md)
- **Benchmarks & harness:** [`bench/`](bench/) — `bench/measure.sh`, `bench/tests/`,
  `bench/baseline-2026-12-04.md` (macOS), `bench/baseline-linux-2026-12-16.md` (Linux)
- **Upstream project:** [minecraft-linux/mcpelauncher-manifest](https://github.com/minecraft-linux/mcpelauncher-manifest)
- **Companion UI (login/download/manage):** [mcpelauncher-ui-manifest](https://github.com/minecraft-linux/mcpelauncher-ui-manifest)
- **Upstream wiki:** [minecraft-linux.github.io](https://minecraft-linux.github.io)

*Project MANKIND is an unofficial fan project, not affiliated with Mojang or Microsoft.
Minecraft is a trademark of Mojang Synergies AB.*