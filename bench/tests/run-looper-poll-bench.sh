#!/bin/sh
# Builds and runs the looper poll bench (T0.7 Linux baseline).
#
# Usage: bench/tests/run-looper-poll-bench.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-looper-poll-bench

"$CXX" -std=c++17 -O2 \
    -I"$ROOT/android-support-headers/include" \
    -I"$ROOT/mcpelauncher-client/src" \
    "$ROOT/bench/tests/looper_poll_bench.cpp" \
    -o "$OUT"

"$OUT"
