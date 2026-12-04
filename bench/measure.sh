#!/usr/bin/env bash
# Project MANKIND — T0 measurement harness. See bench/README.md for usage.
# Runs the launcher for a fixed duration, records a startup proxy, CPU usage,
# a steady-state thread sample, and (Linux) syscall counts. No source changes.
set -u

BIN="${BIN:-}"
ARGS="${ARGS:-}"                  # extra args; simple space-separated only (no quoted values)
GAME_DIR="${GAME_DIR:-}"          # passed as -dg; safe for paths with spaces
DATA_DIR="${DATA_DIR:-}"          # passed as -dd
CACHE_DIR="${CACHE_DIR:-}"        # passed as -dc
DURATION="${DURATION:-60}"        # total seconds to let the game run
LABEL="${LABEL:-run}"
BUILD_DIR="${BUILD_DIR:-cmake-build-release}"
STRACE="${STRACE:-auto}"          # auto|never — Linux syscall counts
SAMPLE_THREADS="${SAMPLE_THREADS:-1}"  # 1 = capture steady-state thread stacks
SAMPLE_AT="${SAMPLE_AT:-20}"      # seconds after launch to capture thread stacks
OUT="${OUT:-}"

if [[ -z "$BIN" || ! -x "$BIN" ]]; then
  echo "error: set BIN=/path/to/mcpelauncher-client (executable)" >&2
  exit 2
fi

# ---- argv assembly (space-safe: GAME_DIR/DATA_DIR/CACHE_DIR may contain spaces)
CMD_ARGS=()
[[ -n "$GAME_DIR" ]] && CMD_ARGS+=(-dg "$GAME_DIR")
[[ -n "$DATA_DIR" ]] && CMD_ARGS+=(-dd "$DATA_DIR")
[[ -n "$CACHE_DIR" ]] && CMD_ARGS+=(-dc "$CACHE_DIR")
if [[ -n "$ARGS" ]]; then
  # shellcheck disable=SC2206 # intentional word-splitting: simple extra args only
  EXTRA_ARGS=($ARGS)
  CMD_ARGS+=("${EXTRA_ARGS[@]}")
fi
# Portable (bash 3.2 on macOS) expansion of possibly-empty arrays under `set -u`.
ARGS_STR="$(printf '%s ' "${CMD_ARGS[@]+"${CMD_ARGS[@]}"}")"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
if [[ "$BUILD_DIR" == /* ]]; then
  BUILD_PATH="$BUILD_DIR"
else
  BUILD_PATH="$REPO_ROOT/$BUILD_DIR"
fi
STAMP="$(date +%Y%m%d-%H%M%S)"
OUT="${OUT:-$SCRIPT_DIR/results/$STAMP-$LABEL}"
mkdir -p "$OUT"
LOG="$OUT/launcher.log"

now_s() { python3 -c 'import time; print(f"{time.time():.3f}")'; }

# ---- metadata ---------------------------------------------------------------
{
  echo "label: $LABEL"
  echo "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "uname: $(uname -a)"
  echo "binary: $BIN"
  echo "args: $ARGS_STR"
  echo "duration: $DURATION"
  echo "superproject: $(git -C "$REPO_ROOT" rev-parse HEAD 2>/dev/null)"
  echo "submodules:"
  git -C "$REPO_ROOT" submodule status --recursive 2>/dev/null | sed 's/^/  /'
  if [[ -f "$BUILD_PATH/CMakeCache.txt" ]]; then
    grep -E '^(CMAKE_BUILD_TYPE|GAMEWINDOW_SYSTEM|USE_SNMALLOC|USE_SDL3_AUDIO|BUILD_UI|USE_OWN_CURL|ENABLE_DEV_PATHS|MACOS_PROVISION_ANGLE):' \
      "$BUILD_PATH/CMakeCache.txt" || true
  fi
  if [[ -f "$BUILD_PATH/Frameworks/ANGLE_SOURCE.txt" ]]; then
    echo "angle_frameworks:"
    sed 's/^/  /' "$BUILD_PATH/Frameworks/ANGLE_SOURCE.txt"
  fi
} > "$OUT/meta.txt"

# ---- launch -----------------------------------------------------------------
START="$(now_s)"
STRACE_USED=0
if [[ "$(uname)" == "Linux" && "$STRACE" != "never" ]] && command -v strace >/dev/null; then
  strace -f -c -o "$OUT/strace.txt" "$BIN" "${CMD_ARGS[@]+"${CMD_ARGS[@]}"}" > "$LOG" 2>&1 &
  STRACE_USED=1
else
  "$BIN" "${CMD_ARGS[@]+"${CMD_ARGS[@]}"}" > "$LOG" 2>&1 &
fi
PID=$!
echo "pid $PID (label=$LABEL, out=$OUT)"

# ---- observe ----------------------------------------------------------------
LAST_SIZE=0
LAST_CHANGE="$START"
STARTUP_PROXY=""
THREADS_SAMPLED=0
: > "$OUT/cpu.txt"
for ((i = 0; i < DURATION; i++)); do
  sleep 1
  if ! kill -0 "$PID" 2>/dev/null; then
    echo "process exited after $((i + 1))s"
    break
  fi
  SIZE=$(stat -f%z "$LOG" 2>/dev/null || stat -c%s "$LOG")
  NOW="$(now_s)"
  if [[ "$SIZE" != "$LAST_SIZE" ]]; then
    LAST_SIZE="$SIZE"
    LAST_CHANGE="$NOW"
  fi
  if [[ -z "$STARTUP_PROXY" ]] && grep -q '\[GL\] Renderer:' "$LOG"; then
    # Renderer-ready proxy: first observed GL renderer line (1 Hz, so ±1 s).
    STARTUP_PROXY="$(python3 -c "print(f'{$NOW - $START:.2f}')")"
    echo "startup proxy: ${STARTUP_PROXY}s (GL renderer ready)"
  elif [[ -z "$STARTUP_PROXY" ]] && python3 -c "import sys; sys.exit(0 if $NOW - $LAST_CHANGE >= 3 else 1)"; then
    # Fallback for builds without the GL renderer marker.
    STARTUP_PROXY="$(python3 -c "print(f'{$NOW - $START:.2f}')")"
    echo "startup proxy: ${STARTUP_PROXY}s (log quiet 3s)"
  fi
  if [[ "$SAMPLE_THREADS" == "1" && "$THREADS_SAMPLED" == 0 ]] && ((i + 1 >= SAMPLE_AT)); then
    THREADS_SAMPLED=1
    # Fixed-delay steady-state stacks; continuous game logging cannot suppress them.
    if [[ "$(uname)" == "Darwin" ]]; then
      sample "$PID" 2 -file "$OUT/threads-sample.txt" 2>/dev/null &
    elif command -v top >/dev/null; then
      top -b -H -n 1 -p "$PID" > "$OUT/threads-top.txt" 2>/dev/null &
    fi
  fi
  ps -o %cpu= -p "$PID" 2>/dev/null | awk -v t="$NOW" '{printf "%s %s\n", t, $1}' >> "$OUT/cpu.txt"
done

# macOS syscall counts need root + SIP allowances; opt-in via DTRUSS=1 is not
# automated here — see bench/README.md for the manual dtruss command.

kill -TERM "$PID" 2>/dev/null
for _ in 1 2 3 4 5; do kill -0 "$PID" 2>/dev/null || break; sleep 1; done
kill -KILL "$PID" 2>/dev/null
wait "$PID" 2>/dev/null

# ---- summary ----------------------------------------------------------------
CPU_AVG="$(awk '{s+=$2; n++} END {if (n) printf "%.1f", s/n; else print "n/a"}' "$OUT/cpu.txt")"
CPU_LAST30="$(tail -30 "$OUT/cpu.txt" | awk '{s+=$2; n++} END {if (n) printf "%.1f", s/n; else print "n/a"}')"
RENDERER="$(sed -n 's/^.*\[GL\] Renderer: //p' "$LOG" | head -1)"
{
  echo -e "label\t$LABEL"
  echo -e "startup_proxy_s\t${STARTUP_PROXY:-n/a}"
  echo -e "cpu_avg_percent\t$CPU_AVG"
  echo -e "cpu_last30_avg_percent\t$CPU_LAST30"
  echo -e "renderer\t${RENDERER:-n/a}"
  echo -e "log_lines\t$(wc -l < "$LOG" | tr -d ' ')"
  echo -e "strace_used\t$STRACE_USED"
} > "$OUT/summary.tsv"

echo "---- summary ($OUT)"
cat "$OUT/summary.tsv"
[[ -f "$OUT/strace.txt" ]] && { echo "---- strace (top)"; head -30 "$OUT/strace.txt"; }
echo "done."
