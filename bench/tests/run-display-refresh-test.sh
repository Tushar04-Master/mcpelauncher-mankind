#!/bin/sh
# Builds and runs the SwappyGL display refresh period test (T2.2b).
#
# Usage: bench/tests/run-display-refresh-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-display-refresh-test

# SDL3 is linked statically, so the test needs it plus the libraries SDL uses.
SDL3="$BUILD/sdl3/libSDL3.a"
if [ ! -f "$SDL3" ]; then
    echo "missing $SDL3 - configure a build directory first" >&2
    exit 1
fi

"$CXX" -std=c++17 -O2 \
    -I"$ROOT/sdl3/include" \
    "$ROOT/bench/tests/display_refresh_test.cpp" \
    "$SDL3" \
    -lpthread -ldl -lm \
    -o "$OUT"

"$OUT"