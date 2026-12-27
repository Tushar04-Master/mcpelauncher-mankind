#!/bin/sh
# Builds and runs the epoll-shim state-table test (T3.2a).
#
# Usage: bench/tests/run-epoll-shim-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
CXX=${CC:-cc}
OUT=${TMPDIR:-/tmp}/mankind-epoll-shim-test

if [ ! -f "$BUILD/epoll-shim/src/libepoll-shim.a" ]; then
    echo "epoll-shim was not built in $BUILD - configure and build the project first" >&2
    exit 1
fi

# macOS has no native <sys/epoll.h>, so the shim's header is the only one
# found; the test drives the shim's epoll_create/ctl/wait directly.
"$CXX" -std=c99 -O2 \
    -I"$ROOT/epoll-shim/include" \
    "$ROOT/bench/tests/epoll_shim_test.c" \
    -o "$OUT" \
    "$BUILD/epoll-shim/src/libepoll-shim.a"

"$OUT"