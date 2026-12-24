#!/bin/sh
# Builds and runs the Rust asset pipeline C ABI test (T3.3c).
#
# The static library and the cbindgen header are produced by the CMake build
# (see the root CMakeLists.txt), so the build directory is required.
#
# The fixture zip is written with python, so the reader is exercised against an
# independent writer rather than the same crate it was packed with.
#
# Usage: bench/tests/run-rust-assets-test.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-rust-assets-test
WORK=$(mktemp -d "${TMPDIR:-/tmp}/mankind-rust-assets.XXXXXX")

LIB="$BUILD/rust/x86_64-unknown-linux-gnu/release/libmcpelauncher_assets.a"
INCLUDE="$BUILD/rust/include"
if [ ! -f "$LIB" ]; then
    echo "missing $LIB - configure the build with -DMANKIND_RUST_SERVICES=ON and build it first" >&2
    exit 1
fi

# The fixture: 32 files, some nested, plus an XAPK with a base APK, a split APK
# and an OBB file - all written with the zipfile module.
python3 - "$WORK" <<'PYEOF'
import os, sys, zipfile
work = sys.argv[1]
apk = os.path.join(work, "test.apk")
with zipfile.ZipFile(apk, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("AndroidManifest.xml", b"manifest")
    z.writestr("res/drawable/icon.png", b"\x89PNG\r\n\x1a\n" + b"x" * 512)
    for i in range(29):
        z.writestr("assets/nested/deep/file.bin".replace("file", "f%d" % i),
                   bytes([i % 256]) * (1024 if i % 3 else 256))
    for i in range(1, 32):
        z.writestr("assets/file%02d.bin" % i, bytes([i % 256]) * 4096)
# An XAPK: a zip of a base APK, a split APK and an OBB file.
base = os.path.join(work, "base.apk")
with zipfile.ZipFile(base, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("AndroidManifest.xml", b"base manifest")
    z.writestr("assets/base.txt", b"base")
split = os.path.join(work, "split_config.arm64_v8a.apk")
with zipfile.ZipFile(split, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("assets/split.txt", b"split")
    z.writestr("lib/arm64-v8a/libnative.so", b"native")
xapk = os.path.join(work, "game.xapk")
with zipfile.ZipFile(xapk, "w", zipfile.ZIP_DEFLATED) as z:
    z.write(base, "base.apk")
    z.write(split, "split_config.arm64_v8a.apk")
    z.writestr("Android/obb/com.mojang/main.obb", b"obb payload")
with open(os.path.join(work, "notazip.bin"), "wb") as f:
    f.write(b"this is not a zip")
print("fixture in " + work)
PYEOF

"$CXX" -std=c++20 -O2 -I"$INCLUDE" \
    "$ROOT/bench/tests/rust_assets_test.cpp" \
    "$LIB" \
    -lpthread -ldl -lm \
    -o "$OUT"

"$OUT" "$WORK"