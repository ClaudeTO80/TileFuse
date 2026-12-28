# TileFuse

Android panorama and photo-collage editor with a portable C++17 processing core.

Android package: `com.tilefuse.app`. Native library: `tilefuse_jni`. C++ namespace: `tf`.

## Current status: 0.6.0 increment (in progress)

The portable core, the OpenCV renderers and the JNI bridge are working and tested on desktop.
The Android app can import photos and preview a layout, but it does not yet export through the
native renderer, and no Android build has been verified. See [TODO.md](TODO.md) for the full
status of every item.

What is implemented and verified:

- **Core (C++17, no third-party dependencies):** project model, geometry and transforms, JSON
  serialisation with schema validation, snapshot undo/redo with bounded history, tile planning.
- **Full-frame renderer (OpenCV):** alpha compositing, per-layer transforms and crop, adaptive
  preview, with a 12 MP safety limit on output.
- **Tiled renderer (OpenCV + libpng):** renders in tiles, decodes each source once, and streams PNG
  rows to disk. One `MemoryBudget` caps the decoder, source cache, row band, per-tile working set and
  encoder; a budget that cannot be met fails before any output file is created. On a 12 MP test composition the peak RSS fell from
  953 MB (full-frame) to 217 MB (tiled). Output matches the full-frame renderer within 1 LSB, and both
  agree with an independent reference renderer within 0.5 LSB on rotated, scaled, homography and
  negative-offset layers. Sources are decoded whole (full-image policy); region decoding is not
  implemented. `tilefuse_decoder_probe` checks which partial-access paths work in this build
  (row-by-row PNG, truncated input, reduced JPEG, TIFF pages); see `docs/RENDERING.md`.
- **Automatic registration (OpenCV):** ORB features, ratio test, RANSAC affine or homography.
- **JNI bridge:** version, project validation, and render jobs with progress, cancellation and
  diagnostics. Exercised from a real JVM on the host.

What is not done yet: Android Gradle/NDK build, OpenCV for Android, export and preview from the
UI, the editor's coordinate model, global multi-image optimisation, blending, seam finding,
JPEG output, and any device test. These are listed in the TODO.

## Repository layout

```
core/       Portable C++17 core: project model, geometry, JSON I/O, history, tile planner
render/     OpenCV full-frame renderer, tiled renderer, memory budget, PNG output sink, render jobs
vision/     OpenCV feature-based registrar (ORB + RANSAC)
android/    Gradle project and the JNI bridge (android/app/src/main/cpp)
tests/jni/  Host JVM test driver for the JNI bridge
docs/       Technical design, rendering, persistence, Android integration, roadmap, release notes
```

## Build the portable core

```bash
cmake -S . -B build -DTF_BUILD_TESTS=ON -DTF_BUILD_VISION=OFF -DTF_BUILD_RENDER=OFF
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

Test checks are evaluated in every configuration, including Release.

## Build the OpenCV modules

Requirements: OpenCV 4.x with `core`, `imgproc`, `features2d`, `calib3d`, `imgcodecs`, and libpng.

```bash
cmake -S . -B build -DTF_BUILD_TESTS=ON -DTF_BUILD_VISION=ON -DTF_BUILD_RENDER=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The tests in `render/tests` generate their fixtures at run time; no images are stored in the
repository. `tilefuse_tiled_bench full|tiled <dir>` is a manual memory benchmark and is not part
of `ctest`.

## Test the JNI bridge on the host

Requires CMake, a C++17 compiler, OpenCV and libpng development files, and a JDK.

```bash
./tests/jni/run_host_test.sh
```

This builds `libtilefuse_jni` for the host and runs a Java driver against it. The driver is a
mirror of the Kotlin `NativePanorama` declarations, so the JNI symbols bind the same way they do
on Android. See [tests/jni/README.md](tests/jni/README.md).

## Android

The Android project uses Kotlin and Jetpack Compose and builds the native library from
`android/app/src/main/cpp`. Native dependencies are supplied by the build environment, never by
local paths:

- `-Ptilefuse.openCvDir=/path/to/OpenCV/sdk/native/jni` points CMake at OpenCV for Android.
- `-Ptilefuse.depsPrefix=/path/to/prefix` points CMake at libpng and zlib for Android.
  `scripts/build-android-deps.sh` builds them.
- The Gradle wrapper is not committed yet; use Gradle 8.10.2 or Android Studio.

Only `arm64-v8a` is configured. The Android build has not been verified in this repository yet.
The steps, versions and CI jobs are in [docs/BUILD.md](docs/BUILD.md). See also
[docs/ANDROID_INTEGRATION.md](docs/ANDROID_INTEGRATION.md).

## Project persistence

`serializeProject(project)` produces schema-1 JSON and `deserializeProject(json)` returns a
validated `PanoramaProject`. The Android layer is responsible for writing the JSON atomically,
keeping URI permissions, and resolving source images.

## Undo/redo

`ProjectHistory` stores lightweight project snapshots, not image pixels. Commit once per completed
user action or gesture; do not commit every pointer-move event.

## Preview and final rendering

- Preview uses adaptive scaling and never upscales the composition.
- Final rendering reads the original source files at composition resolution.
- The tiled renderer takes `TiledRenderOptions::memory` (a `MemoryBudget`: total, per-tile and encoder
  bytes). The source cache receives what remains. `TiledRenderResult::memory` reports the plan.
- The full-frame renderer keeps a 12 MP guard. Use `TileRenderer` with `PngFileSink` for larger
  exports. Do not raise the full-frame limit; it is set by memory use, not by correctness.

See [docs/RENDERING.md](docs/RENDERING.md) for the pipeline, measurements and limits.

## Documentation

- [docs/TECHNICAL_DESIGN.md](docs/TECHNICAL_DESIGN.md)
- [docs/RENDERING.md](docs/RENDERING.md)
- [docs/PERSISTENCE_AND_HISTORY.md](docs/PERSISTENCE_AND_HISTORY.md)
- [docs/BUILD.md](docs/BUILD.md)
- [docs/ANDROID_INTEGRATION.md](docs/ANDROID_INTEGRATION.md)
- [docs/ROADMAP.md](docs/ROADMAP.md)
- [TODO.md](TODO.md)
- [CLAUDE.md](CLAUDE.md): working rules for contributors and coding agents

## Licence

MIT. See [LICENSE](LICENSE).
