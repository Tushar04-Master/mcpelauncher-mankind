#!/bin/sh
# Builds and runs the SDL3 audio queue wait bench (T0.7 Linux baseline).
#
# Usage: bench/tests/run-audio-wait-bench.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-audio-wait-bench

"$CXX" -std=c++17 -O2 \
    "$ROOT/bench/tests/audio_wait_bench.cpp" \
    -o "$OUT"

"$OUT"