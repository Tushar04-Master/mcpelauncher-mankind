# bench/ — T0 measurement harness

External (no source changes) benchmark runner for the Milestone A/B performance work in
`tasks.md`. Run the **same game version + same world + same duration** before and after every
perf task, and record the delta in the task report.

## Quick start (macOS and Linux)

```sh
# after building (default config):
BIN="$PWD/cmake-build-release/mcpelauncher-client/mcpelauncher-client" \
LABEL=baseline DURATION=90 \
  ./bench/measure.sh

# after a change (example: T1.2 fsync fix in libc-shim):
BIN="$PWD/cmake-build-release/mcpelauncher-client/mcpelauncher-client" \
LABEL=t1.2-fsync DURATION=90 \
  ./bench/measure.sh
```

Results land in `bench/results/<timestamp>-<label>/` (git-ignored):

| file | contents |
|---|---|
| `meta.txt` | date, machine, superproject + submodule SHAs, CMake cache flags |
| `launcher.log` | full launcher stdout/stderr |
| `summary.tsv` | startup proxy, average CPU, log lines |
| `cpu.txt` | 1 Hz process CPU samples (`epoch_s %cpu`) |
| `threads-sample.txt` (macOS) / `threads-top.txt` (Linux) | steady-state thread stacks — catches spinning threads (T1.6c audio fix) |
| `strace.txt` (Linux) | `strace -f -c` syscall counts + time |

Environment knobs: `ARGS` (extra launcher args, e.g. `ARGS="-dg /path/to/game"`),
`DURATION`, `OUT`, `BUILD_DIR`, `STRACE=never`, `SAMPLE_THREADS=0`.

## Metric definitions (and their honest limits)

- **startup_proxy_s** — spawn → launcher log quiet for 3 s. A *proxy* for time-to-menu, not
  `main()` → first `eglSwapBuffers` (that needs the optional in-app instrumentation, T0.4).
  Compare like-for-like: same version, warm vs cold disk cache noted in the report.
- **cpu_avg_percent** — average process CPU over the run. 100% = one core. The sdl3audio spin
  (T1.6c) shows up here and as a hot `sleep_for` loop in `threads-sample.txt`.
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

1. Build the **unmodified** tree (`cmake -B cmake-build-release -DCMAKE_BUILD_TYPE=Release`,
   then `cmake --build cmake-build-release -j`).
2. `LABEL=baseline DURATION=90 ./bench/measure.sh` with `BIN` set (same MC version every run).
3. Copy `bench/results/<ts>-baseline/summary.tsv` into `bench/baseline-<date>.md` with the
   game version, world used, and any dtruss/strace numbers.
4. Repeat after each perf task (`LABEL=tX.Y-...`) and paste both rows into the task report.

## Per-task metric map

| task | primary evidence |
|---|---|
| T1.1 allocator | startup proxy + frame times (T0.4), no heap corruption in smoke test |
| T1.2 fsync | dtruss/strace `fsync`/`fdatasync` time, world-save latency |
| T1.3 iorewrite | fewer allocations on open/stat path (Instruments / strace delta) |
| T1.4 errno | build + smoke; micro |
| T1.6a asset move | startup proxy |
| T1.6b poll batching | strace `poll` count drop |
| T1.6c audio spin | `cpu_avg_percent` + `threads-sample.txt` hot stack gone |
