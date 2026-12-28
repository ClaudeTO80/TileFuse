#!/bin/sh
# Builds the JNI library for the host and runs the Java driver against it.
# Requires: cmake, a C++17 compiler, OpenCV dev files, libpng dev files, a JDK.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${BUILD_DIR:-$ROOT/build-jni-host}
OUT=$BUILD/javatest
cmake -S "$ROOT/android/app/src/main/cpp" -B "$BUILD" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$BUILD" -j"$(nproc 2>/dev/null || echo 2)"
rm -rf "$OUT" && mkdir -p "$OUT"
javac -d "$OUT" "$ROOT"/tests/jni/src/com/panoramaforge/app/*.java
java -Djava.library.path="$BUILD" -cp "$OUT" com.panoramaforge.app.JniBridgeTest
