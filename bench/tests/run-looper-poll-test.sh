#!/bin/sh
# Builds and runs the looper poll test (T1.6b).
#
# Usage: bench/tests/run-looper-poll-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-looper-poll-test

"$CXX" -std=c++17 -O2 \
    -I"$ROOT/android-support-headers/include" \
    "$ROOT/bench/tests/looper_poll_test.cpp" \
    -o "$OUT"

"$OUT"
