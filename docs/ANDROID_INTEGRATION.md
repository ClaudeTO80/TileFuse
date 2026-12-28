# Android native integration

The Android app loads one native library, `tilefuse_jni`, built from `android/app/src/main/cpp`.
It links the portable core, the full-frame and tiled OpenCV renderers, and the PNG sink.

## Kotlin entry points

`NativePanorama` (Kotlin `object`) declares these externals. They are implemented in
`native_bridge.cpp`.

| Function | Purpose |
|---|---|
| `nativeVersion()` | Native core version string (`TileFuse native core 0.6.0`). |
| `nativeValidateProjectJson(json)` | Validates a schema-1 project. Returns false on any error. |
| `nativeCreateRenderJob()` | Returns a job handle, or 0 if creation failed. |
| `nativeRunTiledPng(job, json, outputPath, tileSize)` | **Blocking.** Renders to a PNG. Call from a background dispatcher only. |
| `nativeCancelRenderJob(job)` | Asks the running job to stop at the next row band. Safe from any thread. |
| `nativeRenderJobProgress(job)` | Progress in [0, 1]; -1 for an unknown or released handle. |
| `nativeRenderJobDiagnostic(job)` | Last message: success, failure reason, or cancellation. |
| `nativeReleaseRenderJob(job)` | Releases the handle. A render that is still running finishes safely. |

## Rules enforced by the bridge

- No C++ exception crosses the JNI boundary. Every entry point catches and reports.
- Jobs live in a registry guarded by a mutex. A running job is kept alive by its `shared_ptr`,
  so releasing the handle during a render is safe.
- Strings are copied out of the JVM and released before rendering starts.

## Source images and content URIs

The native layer reads files by path. `PanoramaExporter` (Kotlin) therefore:

1. Copies each `content://` source, through `ContentResolver`, into a private cache directory.
2. Rewrites `sourceUri` in the project JSON to the cache path.
3. Calls `nativeRunTiledPng` on `Dispatchers.IO`.
4. Cancels the native job if the coroutine is cancelled.
5. Releases the handle and deletes the cache directory, whatever the outcome.

The output file appears only when the PNG is complete (the sink writes `<name>.partial` first).

## Build

```bash
cd android
# The Gradle wrapper is not committed yet (see TODO, P2.1). Use Android Studio or Gradle 8.10.2.
gradle :app:assembleDebug \
  -Ptilefuse.openCvDir=/path/to/OpenCV-android-sdk/sdk/native/jni \
  -Ptilefuse.depsPrefix=/path/to/prefix
```

The full procedure, with versions, CI jobs and what is still unverified, is in
[BUILD.md](BUILD.md).

Requirements that the build environment must supply:

- OpenCV for Android, with `OpenCVConfig.cmake` reachable through `tilefuse.openCvDir`.
- libpng and zlib for Android in `tilefuse.depsPrefix` (`<prefix>/include`, `<prefix>/lib`).
  `scripts/build-android-deps.sh` produces them. The NDK does not provide libpng.
- NDK 27.0.12077973, JDK 17 and Gradle 8.10.2. The NDK version is pinned in `app/build.gradle.kts`.

Status: the Kotlin and CMake files are written and reviewed. The Gradle/NDK build has **not**
been run in this repository. The native bridge is verified on a host JVM only (see below).

## Host verification of the JNI bridge

`tests/jni/run_host_test.sh` builds the same `CMakeLists.txt` for the host and runs
`JniBridgeTest` in a JVM. It checks version, validation, export output size, progress, invalid
input, null arguments, released handles, cancellation of a large export, and release while a
render is running.
