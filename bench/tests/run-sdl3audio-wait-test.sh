#!/bin/sh
# Builds and runs the audio queue wait test (T1.6c).
#
# Usage: bench/tests/run-sdl3audio-wait-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-sdl3audio-wait-test

"$CXX" -std=c++17 -O2 \
    "$ROOT/bench/tests/sdl3audio_wait_test.cpp" \
    -o "$OUT"

"$OUT"
