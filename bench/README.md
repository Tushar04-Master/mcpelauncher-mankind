# bench/ — T0 measurement harness

External (no source changes) benchmark runner for the Milestone A/B performance work in
`tasks.md`. Run the **same game version + same world + same duration** before and after every
perf task, and record the delta in the task report.

## macOS runtime provisioning (required once per build directory)

A development build automatically runs `bench/fetch-angle-macos.sh` before linking the client.
The script downloads the pinned upstream `minecraft-linux/macos-builder` **v1.8.5** DMG, verifies
its SHA-256, and copies the ANGLE Metal and mvk-angle/MoltenVK files into
`<build>/Frameworks/`. CMake also sets the client's build rpath to
`@loader_path/../Frameworks`; no manual `install_name_tool` or file copying is needed.

```sh
cmake -B cmake-build-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_UI=OFF
cmake --build cmake-build-release -j 8

# Optional: provision explicitly, inspect the paths, or repair a partial copy.
./bench/fetch-angle-macos.sh --build-dir cmake-build-release
```

Downloads are cached in `~/.cache/mcpelauncher-mankind/angle/macos-v1.8.5/` and subsequent
builds skip both download and copying when the frameworks are valid. Set
`MACOS_PROVISION_ANGLE=OFF` to disable automatic provisioning (package builds also skip it when
`ENABLE_DEV_PATHS=OFF`). For offline use, `--source-dir "/path/to/Contents/Frameworks"` copies
from an existing upstream app bundle. `ANGLE_SOURCE.txt` in the destination records provenance
and file hashes.

## Quick start (macOS and Linux)

```sh
# Baseline: MC 1.21.114.1 (1.26.45.1 is blocked by the separate T1.7 symbol gap).
BIN="$PWD/cmake-build-release/mcpelauncher-client/mcpelauncher-client" \
GAME_DIR="$HOME/Library/Application Support/mcpelauncher/versions/1.21.114.1" \
LABEL=baseline DURATION=90 \
  ./bench/measure.sh

# After a change (example: T1.2 fsync fix in libc-shim): same command, new LABEL.
BIN="$PWD/cmake-build-release/mcpelauncher-client/mcpelauncher-client" \
GAME_DIR="$HOME/Library/Application Support/mcpelauncher/versions/1.21.114.1" \
LABEL=t1.2-fsync DURATION=90 \
  ./bench/measure.sh
```

> The launcher runs for `DURATION` seconds and is then killed automatically — do not use
> `measure.sh` as a way to play. Launch the client directly for interactive play.

Results land in `bench/results/<timestamp>-<label>/` (git-ignored):

| file | contents |
|---|---|
| `meta.txt` | date, machine, superproject + **all recursive submodule SHAs**, CMake cache flags, ANGLE hashes |
| `launcher.log` | full launcher stdout/stderr |
| `summary.tsv` | startup proxy, average/last-30-s CPU, renderer, log lines |
| `cpu.txt` | 1 Hz process CPU samples (`epoch_s %cpu`) |
| `threads-sample.txt` (macOS) / `threads-top.txt` (Linux) | steady-state thread stacks — catches spinning threads (T1.6c audio fix) |
| `strace.txt` (Linux) | `strace -f -c` syscall counts + time |

Environment knobs:

| var | meaning |
|---|---|
| `GAME_DIR` | game version dir → passed as `-dg` (space-safe) |
| `DATA_DIR` | data dir → `-dd` (space-safe) |
| `CACHE_DIR` | cache dir → `-dc` (space-safe) |
| `ARGS` | extra launcher args, **simple space-separated only** (word-split; cannot carry values with spaces — use the vars above) |
| `DURATION` | seconds to run before the launcher is killed (default 60) |
| `OUT` | output directory (default `bench/results/<timestamp>-<label>`) |
| `BUILD_DIR` | build dir to read `CMakeCache.txt` flags from (default `cmake-build-release`) |
| `STRACE` | `auto`\|`never` — Linux syscall counts |
| `SAMPLE_THREADS` | `1` (default) captures steady-state thread stacks |
| `SAMPLE_AT` | seconds after launch to capture those stacks (default 20) |

## Launcher runtime env vars (not harness knobs)

| var | meaning |
|---|---|
| `MCPelauncher_FULL_FSYNC` | **macOS only.** When set to anything other than `0`/`false`/`off`, the launcher's `fdatasync` shim restores the strict `F_FULLFSYNC` durability behaviour (T1.2b). The default is a plain `fsync`, which is much faster on chunk saves but can lose the last flushes on power loss. Read once at first use. Set it when a benchmark must measure the strict-durability path, or when comparing `fsync`/`fdatasync` wall times with dtruss (see below). |
| `MCPELAUNCHER_ANGLE_PLATFORM` | Overrides the ANGLE backend (`metal`/`vulkan`) instead of following the provisioned build (T2.1a). Used for fps comparisons between the Metal and mvk-angle ANGLE builds. |

## Metric definitions (and their honest limits)

- **startup_proxy_s** — spawn → first `[GL] Renderer:` line observed by the 1 Hz monitor (±1 s),
  with log-quiet-for-3-s as a fallback. A *proxy* for renderer readiness, not time-to-menu and not
  `main()` → first `eglSwapBuffers`. Compare like-for-like: same version, warm vs cold disk cache
  noted in the report.
- **cpu_avg_percent** — average of the 1 Hz `ps %cpu` samples over the run; 100% = one core.
  **cpu_last30_avg_percent** is the same average over the final 30 samples and is useful for an
  unattended menu-idle run. The sdl3audio spin (T1.6c) can also appear in `threads-sample.txt`.
- **strace.txt** — syscall counts/time. Watch `open`/`stat`/`poll`/`ppoll` (T1.3, T1.6b) and
  `fsync`/`fdatasync` (T1.2, Linux only — see below).

## macOS syscall tracing (T1.2 `fdatasync` verification)

`dtruss` needs root and SIP allowances, so it is **not** automated. Manual run:

```sh
sudo dtruss -c ./cmake-build-release/mcpelauncher-client/mcpelauncher-client 2> bench/dtruss.txt
# play ~60s incl. a world save, then quit; inspect fdatasync/fsync counts + elapsed time
```

If SIP blocks dtruss entirely, fall back to an Instruments "File Activity" recording, or verify
T1.2 on the Linux machine with `strace -f -c` (automated above) and treat macOS as code-reviewed.

## Recording the baseline

1. Build the **unmodified game/submodule sources** with the configure/build commands above.
   The T0 provisioning and measurement changes do not alter game code or hot paths.
2. Run `LABEL=baseline DURATION=90 GAME_DIR="<version dir>" ./bench/measure.sh` with `BIN` set
   (same MC version every run). Use `DATA_DIR` and `CACHE_DIR` too when they differ from defaults.
3. Copy `bench/results/<ts>-baseline/summary.tsv` into `bench/baseline-<date>.md` with the
   game version, world used (or `menu idle; no world`), and any dtruss/strace numbers. Preserve
   the full `meta.txt` submodule list and ANGLE provenance in the report.
4. Repeat after each perf task (`LABEL=tX.Y-...`) and paste both rows into the task report.

This external harness does **not** capture a frame-time histogram or automate a world fly-through;
those fields must be reported as `n/a`, not inferred from the startup proxy. An unattended run is
a menu/startup baseline only.

## Per-task metric map

| task | primary evidence |
|---|---|
| T1.1 allocator | startup proxy + separately captured frame times, no heap corruption in smoke test |
| T1.2 fsync | dtruss/strace `fsync`/`fdatasync` time, world-save latency |
| T1.3 iorewrite | fewer allocations on open/stat path (Instruments / strace delta) |
| T1.4 errno | build + smoke; micro |
| T1.6a asset move | startup proxy |
| T1.6b poll batching | strace `poll` count drop |
| T1.6c audio spin | `cpu_avg_percent` + `threads-sample.txt` hot stack gone |
