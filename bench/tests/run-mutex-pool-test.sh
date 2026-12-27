#!/bin/sh
# Builds and runs the libc-shim sync payload slab pool test (T1.5b).
#
# The pool itself is macOS only; on other platforms the semantics checks
# still run and the pool-statistics checks turn into skips.
#
# Usage: bench/tests/run-mutex-pool-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
CXX=${CXX:-c++}
OUT=${TMPDIR:-/tmp}/mankind-mutex-pool-test

if [ ! -f "$BUILD/libc-shim/liblibc-shim.a" ]; then
    echo "libc-shim was not built in $BUILD - configure and build the project first" >&2
    exit 1
fi

# NOTE: libc-shim/src is deliberately NOT on the include path - its errno.h
# would shadow the system <errno.h>. The test includes pthreads.h by relative
# path instead.
"$CXX" -std=c++17 -O2 \
    -I"$ROOT/libc-shim/include" \
    "$ROOT/bench/tests/mutex_pool_test.cpp" \
    -o "$OUT" \
    "$BUILD/libc-shim/liblibc-shim.a" \
    "$BUILD/logger/liblogger.a" \
    -lpthread

"$OUT"