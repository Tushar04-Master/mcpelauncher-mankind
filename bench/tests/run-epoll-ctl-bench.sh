#!/bin/sh
# Builds and runs the epoll_ctl throughput micro-benchmark (T3.2a).
#
# Usage: bench/tests/run-epoll-ctl-bench.sh [build-dir] [iterations]
#
# To compare against the pre-T3.2a implementation, stash the epoll-shim change,
# rebuild, run this again, then pop the stash:
#   git -C epoll-shim stash && cmake --build <build> --target epoll-shim && \
#   bench/tests/run-epoll-ctl-bench.sh <build> && \
#   git -C epoll-shim stash pop && cmake --build <build> --target epoll-shim
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
ITER=${2:-200000}
CXX=${CC:-cc}
OUT=${TMPDIR:-/tmp}/mankind-epoll-ctl-bench

if [ ! -f "$BUILD/epoll-shim/src/libepoll-shim.a" ]; then
    echo "epoll-shim was not built in $BUILD - configure and build the project first" >&2
    exit 1
fi

"$CXX" -std=c99 -O2 \
    -I"$ROOT/epoll-shim/include" \
    "$ROOT/bench/tests/epoll_ctl_bench.c" \
    -o "$OUT" \
    "$BUILD/epoll-shim/src/libepoll-shim.a"

"$OUT" "$ITER"