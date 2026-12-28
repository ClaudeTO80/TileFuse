# JNI host test

`run_host_test.sh` builds `android/app/src/main/cpp` for the host and runs
`com.panoramaforge.app.JniBridgeTest` in a JVM against the resulting `libpanorama_jni`.

Files:

- `src/com/panoramaforge/app/NativePanorama.java` — a Java mirror of the Kotlin `object
  NativePanorama` externals. The class name and method signatures must match
  `android/app/src/main/java/com/panoramaforge/app/NativePanorama.kt`. If you change one, change
  the other. The mirror exists because the host has no Kotlin compiler; the JNI ABI is the same.
- `src/com/panoramaforge/app/JniBridgeTest.java` — the test driver. It writes its own PNG fixtures
  with `ImageIO`, prints `ok:` or `FAIL:` per check and exits non-zero on any failure.

Requirements: CMake 3.22+, a C++17 compiler, OpenCV and libpng development files, a JDK 17+.

```bash
./tests/jni/run_host_test.sh              # builds into build-jni-host/
BUILD_DIR=/tmp/jni ./tests/jni/run_host_test.sh
```

The test is not part of `ctest` and is not run in CI yet.
