#!/bin/sh
# Builds and runs the JNI class-lookup benchmark (T3.1b, libjnivm share).
#
# Usage: bench/tests/run-jnivm-classlookup-bench.sh [build-dir]
set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${1:-$ROOT/build}
TOOLS=${MCPELAUNCHER_TOOLCHAIN:-/run/media/anuvab/EXTRA/.toolchain}
CXX=${CXX:-$TOOLS/bin/c++}
OUT=${TMPDIR:-/tmp}/mankind-jnivm-classlookup

# The macros and include paths must match the ones the libraries were built
# with (libjnivm/CMakeLists.txt), otherwise the translation unit and the
# libraries disagree about the size of the classes.
"$CXX" -std=c++20 -O2 \
    -DEnableJNIVMGC -DHAVE_LOGGER \
    -DJNIVM_FAKE_JNI_MINECRAFT_LINUX_COMPAT -DJNIVM_FAKE_JNI_SYNTAX=0 \
    -DJNI_DEBUG -DJNI_RETURN_NON_ZERO \
    -I"$ROOT/libjnivm/include" \
    -I"$ROOT/logger/include" \
    "$ROOT/bench/tests/jnivm_classlookup_bench.cpp" \
    "$BUILD/libjnivm/libjnivm.a" \
    "$BUILD/libjnivm/libfake-jni.a" \
    "$BUILD/libjnivm/libbaron.a" \
    "$BUILD/logger/liblogger.a" \
    -lpthread -ldl \
    -o "$OUT"

"$OUT"