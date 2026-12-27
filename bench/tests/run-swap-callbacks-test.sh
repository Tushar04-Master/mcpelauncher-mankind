#!/bin/sh
# Builds and runs the eglSwapBuffers callback dispatch test (T2.2c).
#
# Usage: bench/tests/run-swap-callbacks-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-swap-callbacks-test

"$CXX" -std=c++17 -O2 \
    -I"$ROOT/android-support-headers/include" \
    "$ROOT/bench/tests/swap_callbacks_test.cpp" \
    -o "$OUT"

"$OUT"