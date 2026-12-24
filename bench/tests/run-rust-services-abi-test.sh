#!/bin/sh
# Builds and runs the Rust service layer C ABI test (T3.3a).
#
# The static library and the cbindgen header are produced by the CMake build
# (see the root CMakeLists.txt), so the build directory is required.
#
# Usage: bench/tests/run-rust-services-abi-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-rust-services-abi-test

LIB="$BUILD/rust/x86_64-unknown-linux-gnu/release/libmcpelauncher_services.a"
INCLUDE="$BUILD/rust/include"
if [ ! -f "$LIB" ]; then
    echo "missing $LIB - configure the build with -DMANKIND_RUST_SERVICES=ON and build it first" >&2
    exit 1
fi

"$CXX" -std=c++20 -O2 -I"$INCLUDE" \
    "$ROOT/bench/tests/rust_services_abi_test.cpp" \
    "$LIB" \
    -lpthread -ldl -lm \
    -o "$OUT"

"$OUT"