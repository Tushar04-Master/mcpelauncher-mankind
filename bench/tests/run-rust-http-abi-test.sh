#!/bin/sh
# Builds and runs the mcpelauncher-http C ABI test (T3.3b).
#
# The crate is built on demand (it is deliberately not a default workspace
# member nor wired into the client build until the caller migration lands), so
# this script builds it with cargo first if the staticlib is missing, then
# compiles the C++ test against the cbindgen header and links the staticlib.
#
# Usage: bench/tests/run-rust-http-abi-test.sh [target-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TARGET=${1:-$ROOT/target}
TRIPLE=$(rustc -vV 2>/dev/null | sed -n 's/^host: //p')
[ -z "$TRIPLE" ] && TRIPLE=aarch64-apple-darwin
CXX=${CXX:-c++}
OUT=${TMPDIR:-/tmp}/mankind-rust-http-abi-test

INCLUDE="$TARGET/include"

# cargo puts the staticlib in <target>/<triple>/release when built with
# --target (as the CMake wiring does) and in <target>/release otherwise. Find
# whichever exists, building on demand if neither does.
find_lib() {
    for cand in "$TARGET/$TRIPLE/release/libmcpelauncher_http.a" \
                "$TARGET/release/libmcpelauncher_http.a"; do
        [ -f "$cand" ] && { echo "$cand"; return; }
    done
}

LIB=$(find_lib)
if [ -z "$LIB" ]; then
    echo "mcpelauncher-http staticlib not found - building it with cargo..." >&2
    (cd "$ROOT" && cargo build --release -p mcpelauncher-http)
    LIB=$(find_lib)
fi
if [ -z "$LIB" ] || [ ! -f "$INCLUDE/mcpelauncher_http.h" ]; then
    echo "missing $LIB or $INCLUDE/mcpelauncher_http.h - the cargo build should generate both" >&2
    exit 1
fi
echo "  (using $LIB)"

# rustls/ring pull in the macOS security frameworks; reqwest's tokio runtime
# needs pthread/dl. Same shape as the mcpelauncher-services ABI test, plus the
# frameworks the TLS stack links against.
"$CXX" -std=c++20 -O2 -I"$INCLUDE" \
    "$ROOT/bench/tests/rust_http_abi_test.cpp" \
    "$LIB" \
    -lpthread -ldl -lm \
    -framework Security -framework CoreFoundation -framework SystemConfiguration \
    -o "$OUT"

"$OUT"