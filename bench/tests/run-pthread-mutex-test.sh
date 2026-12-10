#!/bin/sh
# Builds and runs the libc-shim pthread_mutex test (T1.5a).
#
# Usage: bench/tests/run-pthread-mutex-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-pthread-mutex-test

if [ ! -f "$BUILD/libc-shim/liblibc-shim.a" ]; then
    echo "libc-shim was not built in $BUILD - configure and build the project first" >&2
    exit 1
fi

"$CXX" -std=c++17 -O2 \
    -I"$ROOT/libc-shim/include" \
    "$ROOT/bench/tests/pthread_mutex_test.cpp" \
    -o "$OUT" \
    "$BUILD/libc-shim/liblibc-shim.a" \
    "$BUILD/logger/liblogger.a" \
    -lpthread

"$OUT"
