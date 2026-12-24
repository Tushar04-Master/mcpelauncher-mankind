#!/bin/sh
# Builds and runs the async IPC channel C ABI test (T3.3d).
#
# Usage: bench/tests/run-rust-ipc-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-rust-ipc-test
SOCKET=${TMPDIR:-/tmp}/mankind-ipc-test.sock

LIB="$BUILD/rust/x86_64-unknown-linux-gnu/release/libmcpelauncher_ipc.a"
INCLUDE="$BUILD/rust/include"
if [ ! -f "$LIB" ]; then
    echo "missing $LIB - configure the build with -DMANKIND_RUST_SERVICES=ON and build it first" >&2
    exit 1
fi
rm -f "$SOCKET"

"$CXX" -std=c++20 -O2 -I"$INCLUDE" \
    "$ROOT/bench/tests/rust_ipc_test.cpp" \
    "$LIB" \
    -lpthread -ldl \
    -o "$OUT"

"$OUT" "$SOCKET"
