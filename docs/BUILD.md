# Build and CI

This document describes how TileFuse is compiled and packaged, both locally and in
GitHub Actions (`.github/workflows/ci.yml`). It states which steps have been run and
which have not.

## 1. Portable core (no OpenCV, no NDK)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DTF_BUILD_VISION=OFF -DTF_BUILD_RENDER=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Requires CMake 3.20 or later and a C++17 compiler. Verified locally with GCC 13.3 and Clang 18
(Debug and Release, for the core tests).

## 2. Desktop modules (OpenCV and libpng)

On Ubuntu 24.04:

```bash
sudo apt-get install -y libopencv-dev libpng-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DTF_BUILD_VISION=ON -DTF_BUILD_RENDER=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The test suite runs the full-frame and tiled renderers and checks that they match.
The `tilefuse_tiled_bench` target is not a test; run it manually to measure memory.

## 3. JNI bridge on a host JVM

```bash
bash tests/jni/run_host_test.sh
```

This configures `android/app/src/main/cpp` for the host, compiles the Java mirror of
`NativePanorama`, and runs `JniBridgeTest`. It needs JDK 17 or later and the same OpenCV and libpng
packages as step 2. The test passes when it prints `ALL JNI CHECKS PASSED`.

## 4. Android APK

### Requirements

| Component | Version | Source |
|---|---|---|
| JDK | 17 | any distribution |
| Android SDK | platform 35, build-tools 35.0.0 | `sdkmanager` |
| Android NDK | 27.0.12077973 (pinned in `android/app/build.gradle.kts`) | `sdkmanager` |
| CMake (Android SDK) | 3.22.1 (the version named in `externalNativeBuild`) | `sdkmanager` |
| Gradle | 8.10.2 | installed locally, or `gradle/actions/setup-gradle` in CI |
| AGP / Kotlin | 8.7.3 / 2.0.21 | pinned in the Gradle build files |
| OpenCV Android SDK | 4.10.0 | `opencv-4.10.0-android-sdk.zip` from the OpenCV releases |
| libpng / zlib | 1.6.43 / 1.3.1 | built by `scripts/build-android-deps.sh` |

No Gradle wrapper is committed. The wrapper task needs `services.gradle.org`, which some
networks block. Use Gradle 8.10.2, or open `android/` in Android Studio, which can use the same version.

### Steps

```bash
# 1. Dependencies for arm64-v8a (needs the NDK; writes to build-android-deps/prefix by default)
export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/27.0.12077973"   # or any NDK r27 install
scripts/build-android-deps.sh

# 2. OpenCV Android SDK, unpacked somewhere outside the repository
OPENCV_JNI=/path/to/OpenCV-android-sdk/sdk/native/jni

# 3. APKs
cd android
gradle --no-daemon :app:assembleDebug :app:assembleRelease \
  -Ptilefuse.openCvDir="$OPENCV_JNI" \
  -Ptilefuse.depsPrefix="$(cd .. && pwd)/build-android-deps/prefix"
```

Outputs:

- `android/app/build/outputs/apk/debug/*.apk` — debug build, signed with the debug key.
- `android/app/build/outputs/apk/release/*.apk` — release build, **unsigned**. It must be signed before distribution.

### What the build checks and what it does not

- `TF_DEPS_PREFIX` makes CMake search for libpng and zlib only in the given prefix. Without it, CMake
  uses the system copy, which is wrong for Android. Do not omit it for APK builds.
- The NDK toolchain re-roots `find_library` results under its sysroot. The prefix lookup passes
  `NO_CMAKE_FIND_ROOT_PATH` to avoid that.
- Not verified yet: the Android build itself (no NDK or Android SDK in the development
  environment), OpenCV Android linking, device or emulator runs, and Kotlin compilation.
  The CI `android` job is the first place these run.

## 5. CI jobs

| Job | Runner | What it runs |
|---|---|---|
| `core` | ubuntu-24.04 | core build and tests, g++ and clang++, Debug and Release |
| `desktop` | ubuntu-24.04 | OpenCV and render modules, tests |
| `jni-host` | ubuntu-24.04 | `tests/jni/run_host_test.sh` |
| `android` | ubuntu-24.04 | SDK and NDK install, OpenCV Android download, deps build, `assembleDebug` and `assembleRelease`; uploads both APKs as artifacts |

Triggers: push, pull request, manual dispatch. Permissions: `contents: read`. Concurrent runs for the
same ref are cancelled.

Known gaps:

- The workflow has not yet run on GitHub. Its first run is the real test of the Android job.
- Tarball URLs for zlib and libpng and the OpenCV zip are not checked against pinned SHA-256
  values yet.
- The Ubuntu OpenCV package is not pinned by version in the `desktop` and `jni-host` jobs.
