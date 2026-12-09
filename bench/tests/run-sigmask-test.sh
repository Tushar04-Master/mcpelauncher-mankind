#!/bin/sh
# Builds and runs the libc-shim signal mask test (T1.7a).
#
# Usage: bench/tests/run-sigmask-test.sh [build-dir]
#
# The build dir must contain the project build (see tasks.md for the configure
# command).  The test links against the libc-shim static library and drives the
# shim through its public symbol table, i.e. the same way the game resolves
# libc symbols.
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CC=${CC:-$TOOLS/bin/cc}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-sigmask-test

if [ ! -f "$BUILD/libc-shim/liblibc-shim.a" ]; then
    echo "libc-shim was not built in $BUILD - configure and build the project first" >&2
    exit 1
fi

"$CXX" -std=c++17 -O2 \
    -I"$ROOT/libc-shim/include" \
    "$ROOT/bench/tests/sigmask_test.cpp" \
    -o "$OUT" \
    "$BUILD/libc-shim/liblibc-shim.a" \
    "$BUILD/logger/liblogger.a" \
    -lpthread

"$OUT"
