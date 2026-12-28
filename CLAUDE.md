# CLAUDE.md — working rules for TileFuse

This file tells coding agents and contributors how to work in this repository. It describes what
exists today and what must stay true. When this file and the code disagree, the code is the fact
and this file is the bug: fix the file in the same change.

Language: the user writes to the maintainer in Italian. Code, comments, commit messages, docs
and this file are in English.

## 1. What the project is

TileFuse is an Android panorama and photo-collage editor with a portable C++17 processing core.

- Android package `com.tilefuse.app` (Kotlin, Jetpack Compose). Native library `tilefuse_jni`.
- C++ namespace `tf`.
- Version `0.6.0` (increment in progress). The version lives in the top-level `CMakeLists.txt`
  (`project(TileFuse VERSION 0.6.0 ...)`) and in `core/include/tilefuse/version.hpp`
  (`tf::kVersion`). They must match. `core_tests` fails if they do not.
- Licence: MIT.

Modules, by responsibility:

| Path | Responsibility | Depends on |
|---|---|---|
| `core/` | Project model, geometry, transform composition, JSON I/O with schema validation, snapshot history, tile planner | nothing (standard library only) |
| `vision/` | ORB features, ratio test, RANSAC affine/homography (`Registrar`) | OpenCV `core imgproc features2d calib3d` |
| `render/` | Full-frame renderer, tiled renderer, memory budget, PNG sink, render jobs | `core`, OpenCV `core imgproc imgcodecs`, libpng |
| `android/app/src/main/cpp/` | JNI bridge (`native_bridge.cpp`) | `core`, `render` |
| `android/app/src/main/java/...` | Kotlin UI, exporter, `NativePanorama` externals | JNI only |
| `tests/jni/` | Host JVM test of the JNI bridge | JDK 17+, OpenCV, libpng |
| `scripts/` | `build-android-deps.sh` builds libpng and zlib for arm64-v8a | NDK |
| `docs/` | Design, rendering, persistence, build, Android integration, roadmap, release notes | — |

Dependency direction is strict: `core` depends on nothing; `render` and `vision` depend on
`core`; Android types never enter `core`, `render` or `vision`.

## 2. Current state (honest snapshot)

Verified on desktop and in CI configuration:

- `core` builds with GCC 13.3 and Clang 18, Debug and Release, without OpenCV or NDK.
- `render` and `vision` build against OpenCV 4.6.0.
- Tiled renderer matches the full-frame renderer within 1 LSB per channel. Both match an
  independent double-precision reference within 0.5 LSB.
- Memory benchmark, 12 MP synthetic composition, tile 1024: full-frame peak RSS 953 MB, tiled
  217 MB.
- Memory budget (P1.5): planned before any output file is opened; infeasible budgets fail cleanly.
- JNI bridge: exercised on a host JVM (`tests/jni/run_host_test.sh`).

Not verified (do not claim otherwise):

- Gradle/NDK build from a clean checkout. The Gradle wrapper is not committed.
- OpenCV for Android build, and libpng/zlib for Android from `scripts/build-android-deps.sh`.
- Any run on a device or emulator. No UI test exists.
- GitHub Actions results for the jobs in `.github/workflows/ci.yml` (only the local equivalents
  have been run).
- JPEG output. Only PNG is streamed.
- Real photographs. The two initial coastal photographs are not in the repository.

The authoritative status of every item is `TODO.md`. The current priority is in its last
section, "Immediate next activity".

## 3. Repository layout

```
CMakeLists.txt            root: options TF_BUILD_TESTS (ON), TF_BUILD_VISION (OFF), TF_BUILD_RENDER (OFF)
core/
  include/tilefuse/       types, geometry, project_io, project_history, tile_plan, version
  src/                    project.cpp (placeholder), project_io.cpp, tile_plan.cpp, geometry.cpp
  tests/core_tests.cpp    CHECK-based tests, always evaluated
vision/
  include/tilefuse/registrar.hpp
  src/opencv_registrar.cpp
render/
  include/tilefuse/       renderer, tile_renderer, render_job, output_sink, png_file_sink,
                          memory_budget
  src/                    opencv_renderer.cpp, tile_renderer.cpp, render_common.hpp (shared
                          geometry and colour rules), render_job.cpp, png_file_sink.cpp,
                          memory_budget.cpp
  tests/                  render_tests.cpp, test_support.hpp (synthetic fixtures),
                          tiled_memory_bench.cpp (manual benchmark, not in ctest)
android/                  Gradle project (Kotlin, Compose), AGP 8.7.3, Kotlin 2.0.21, compileSdk 35,
                          minSdk 26, NDK 27.0.12077973, arm64-v8a only
tests/jni/                run_host_test.sh, Java mirror of NativePanorama, JniBridgeTest
scripts/                  build-android-deps.sh
docs/                     TECHNICAL_DESIGN, RENDERING, PERSISTENCE_AND_HISTORY, BUILD,
                          ANDROID_INTEGRATION, ROADMAP, RELEASE_0.5.0
.github/workflows/ci.yml  jobs: core (gcc/clang × Debug/Release), desktop (OpenCV + libpng),
                          jni-host, android (APK arm64-v8a)
```

`core/src/project.cpp` is a placeholder. Do not treat it as implemented.

## 4. Build and test commands

Run these from the repository root. Use `build*/` directories; they are git-ignored.

Portable core (no OpenCV, no NDK):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DTF_BUILD_VISION=OFF -DTF_BUILD_RENDER=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Desktop modules (Ubuntu 24.04: `sudo apt-get install -y libopencv-dev libpng-dev`):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DTF_BUILD_VISION=ON -DTF_BUILD_RENDER=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Memory benchmark (manual, writes about 50 MB of fixtures into the given directory):

```bash
./build/render/tilefuse_tiled_bench full  /tmp/tf-bench
./build/render/tilefuse_tiled_bench tiled /tmp/tf-bench
```

JNI host test (needs JDK 17+, OpenCV, libpng):

```bash
./tests/jni/run_host_test.sh          # builds into build-jni-host/
```

Pass condition: the JNI test prints `ALL JNI CHECKS PASSED`.

Always run a check and read its output before you report a result. A test binary that prints
nothing and exits 0 is not evidence. A green `ctest` is only evidence for what it covers.

## 5. Coding rules

### Language and style

- C++17 (`target_compile_features(... cxx_std_17)`). Do not use C++20 or later features in
  `core`, `render` or `vision` without changing the decision in `TODO.md` ("Confirmed decisions").
- Namespace `tf`. Internal helpers that are shared between translation units live in `tf::detail`
  (see `render/src/render_common.hpp`). Keep anonymous namespaces for file-local helpers.
- Public headers go in `include/tilefuse/`. Headers that are only needed inside a module stay in
  `src/`.
- Comments are in English. Public API declarations use Doxygen-style blocks (`/** @brief ... */`,
  `@param`, `@return`). Keep internal comments short and say *why*, not what the code does.
- No `#include` paths that point into a developer's machine. Dependencies come from
  `find_package` or from build properties supplied by the environment (`TF_DEPS_PREFIX`,
  `tilefuse.openCvDir`, `tilefuse.depsPrefix`).
- Keep `-Wall -Wextra -Wpedantic` clean for `core` and `render`. MSVC uses `/W4`.

### Tests

- Tests use the local `CHECK` macro, which is always evaluated. Do not use `assert` in tests:
  `NDEBUG` disables it in Release, and before 0.6.0 that made the suite pass without checking
  anything.
- Every fix that changes behaviour gets a regression test in the same change.
- Fixtures are generated at test time (`render/tests/test_support.hpp`). Do not commit images.
- Tests that check pixels compare against a stated tolerance and say where it comes from.
  Current tolerances: tiled vs full-frame at most 1 LSB per channel; vs the double-precision
  reference at most 0.5 LSB (`render/tests/render_tests.cpp`, `docs/RENDERING.md`).
- Benchmarks are not `ctest` tests. Keep them out of CI unless they assert something.

### Error handling

- The core and render return result structs with `success` and `diagnostic`. Do not throw across
  module boundaries except inside the render implementation, where exceptions are caught and
  converted to a diagnostic.
- No C++ exception may cross JNI. Every JNI entry point catches exceptions and sets a diagnostic
  on the job (see `native_bridge.cpp`).
- Failure paths must leave no output. Final output is written to `<path>.partial` and renamed only
  after a complete, successfully closed file. Cancellation and errors remove the partial file.
  Tests assert both.

## 6. Invariants that must stay true

0. **Source lists are duplicated.** Render sources are listed in both `render/CMakeLists.txt` and
   `android/app/src/main/cpp/CMakeLists.txt` (the JNI/Android build). A new `.cpp` must be added to
   both. `tests/jni/run_host_test.sh` uses the Android list, so it catches a missing entry; run it
   after adding a source file.

These are load-bearing. A change that breaks one must update the code, the tests, the docs and
`TODO.md` together, and must say so in the PR.

### Rendering

1. **Tiled path: no full-canvas buffer.** `TileRenderer` allocates one output band
   (`outW x tileHeight x 4`), a per-tile processing buffer and the decoded sources within the
   cache budget. Never add a buffer sized by the whole canvas to this path.
2. **Geometry is shared.** Crop, transform, premultiplied compositing and un-premultiply live in
   `render/src/render_common.hpp` and are used by both renderers. Do not re-implement them in one
   renderer only.
3. **Sources are decoded once per cache residency**, whole, by `cv::imread`. Region decoding is
   not implemented. The decode transient is reserved in the memory plan.
4. **Export reads originals, never proxies.** Preview proxies do not exist yet and must never be
   used for export.
5. **Full-frame output is limited to 12 MP** (`RenderOptions::maxOutputPixels`). The limit is set
   by memory use, not by correctness. Do not raise it casually; `docs/RENDERING.md` explains why.
6. **Layer order is z-order, stable.** Upper `zOrder` wins in overlaps. Scheduling does not change
   the result: rows are processed band by band in a fixed order.
7. **Crop edges use floor for left/top and ceil for right/bottom**, both for the layer and for the
   canvas bounds. A fractional crop edge must not shift content by a sub-pixel amount.

### Memory budget (P1.5)

8. **All live allocations of the tiled render are covered by `planTiledMemory`.** The plan
   reserves: encoder (`sinkReserveBytes`), two band buffers (band and RGBA copy), a decode
   transient (2x the largest source), the per-tile cap (`perTileBytes`) and the cache with the
   remainder. The sum equals `totalBytes`.
9. **The plan is checked before `sink.begin`.** An infeasible budget creates no file.
10. **Any new temporary in the tile loop must be counted.** Use `tileFixedBytes` for per-tile
    float temporaries and `layerRegionBytes` for per-layer source-region temporaries. If you add a
    buffer, update those constants, add a test that exercises the new boundary, and update
    `docs/RENDERING.md` (table "Memory budget").
11. **Overflow saturates.** Estimates use saturating arithmetic (`satMul`, `satAdd`); an absurd size
    is reported as infeasible, never wrapped.
12. **Pyramids and preview proxies are not in the budget yet.** When P5.3 or P3.5 introduce them,
    add them to `planTiledMemory` and to the tests in the same change.

### Core, persistence, history

13. **Project JSON is schema version 1** and is validated on read. Unsupported schema versions are
    rejected. No migrations exist yet. A schema change needs a version bump, a migration or a
    rejection path, and round-trip tests.
14. **Undo/redo stores project snapshots, never pixels** (`ProjectHistory`). Commit once per
    completed user action or gesture, not per pointer event.
15. **The core has no Android or OpenCV dependency.** Keep it that way; a change that adds one
    belongs in another module.

### JNI and Android

16. **JNI wrappers are narrow.** Kotlin passes JSON strings and handles; C++ returns controlled
    results. Keep `tests/jni/src/com/tilefuse/app/NativePanorama.java` and
    `android/app/src/main/java/com/tilefuse/app/NativePanorama.kt` in sync. The test mirror is
    there because the host has no Kotlin compiler.
17. **Content URIs are never treated as file paths.** `PanoramaExporter` copies each source
    through `ContentResolver` into a private cache, and removes the cache after each export.
    Crash leftovers are not yet swept (open item, P2.2).
18. **Rendering and I/O never run on the main thread.** Cancellation propagates from Kotlin to
    native code; the UI does not call the exporter yet.

## 7. TODO.md rules

`TODO.md` is the status register. Follow its rules exactly:

- `[x]` means the code is present **and** a build, test or reproducible check in this repository
  covers it. Each completed item carries a note saying what was checked and where the test is.
- `[ ]` means open or partial. When an item is partly done, leave it open and say what is missing.
- Never tick an item because the code exists. "Compiles" is not "verified".
- A release gate is met only when every item in its section is `[x]`. The 0.7.0 gate's own
  criteria are met; its P1 items are not all closed. Do not conflate the two.
- When you complete an item, update its note with the test name and the measured value, if any.
- Update "Updated" at the top of the file, and "Immediate next activity" at the bottom, when the
  priority changes.

## 8. Documentation that must be kept in sync

| If you change | Update |
|---|---|
| Module behaviour, status, or a user-visible limit | `README.md` (status section, bullets) |
| Rendering pipeline, memory budget, limits, benchmark numbers | `docs/RENDERING.md` |
| Build steps, versions, CI jobs | `docs/BUILD.md`, `README.md` |
| Module boundaries or coordinate conventions | `docs/TECHNICAL_DESIGN.md` |
| Any tracked item | `TODO.md` |
| Project format | `docs/PERSISTENCE_AND_HISTORY.md` |
| JNI declarations | both `NativePanorama.kt` and the Java mirror |

Numbers in docs must come from a run you did. If you have not measured it, say it is not
measured.

## 9. Git and pull requests

- Never commit directly to `main`. Create a branch named after the TODO item or the change, for
  example `p1-5-memory-budget` or `p1-6-render-reference-crop-fix`.
- Keep commits focused. A commit message has a short imperative subject (under 72 characters)
  and a body that explains the why and names the tests that cover the change.
- Pull requests merge into `main` with a merge commit, as the history does
  (`Merge pull request #1 from ClaudeTO80/p1-6-render-reference-crop-fix`).
- A PR description states: what changed, which TODO items were ticked and on what evidence,
  which configurations were built and tested, and what was not verified.
- Do not commit build directories, `.partial` files, Gradle caches, `android/local.properties`,
  keystores, or any user photograph. `.gitignore` covers the usual ones; check `git status` before
  each commit.
- Trailers added by the session tooling (`Co-Authored-By`, `Claude-Session`) are kept as the session
  instructs.

## 10. Verification checklist before you report success

1. Build every configuration your change touches, from a clean build directory.
2. Run `ctest` for those configurations and read the output.
3. Check for warnings in the files you changed. Note any you could not fix.
4. For a behavioural change, run the test that covers it and confirm it can fail: a short mutation
   check (remove the guard, expect a failure) is the cheapest proof. Restore the code and confirm
   the suite passes again.
5. For a claim about memory or speed, run the benchmark and quote the numbers from its output.
6. Update `TODO.md`, `README.md` and `docs/` as section 8 requires.
7. In the report, separate what was run and passed from what was not run.

Configurations not run in the current environment must be named as not run. Examples: the
Gradle/NDK build, the Android device tests, GitHub Actions runs.

## 11. Known limits (do not hide them)

- Decoder is full-image (`cv::imread`). Peak memory for a source includes its full decoded size.
- PNG is the only streamed writer. `cv::imwrite` on a full matrix is not streaming and must not be
  used for final export.
- Cancellation is cooperative at row-band granularity, not inside decode or warp.
- Halo is carried in the plan but no filter uses it.
- The renderer loads local paths only; Android content URIs reach native code only through the
  cache copy.
- The JNI bridge exposes export, progress and cancel. Preview is not exposed.
- Blending, seam finding, exposure compensation, global registration and cylindrical projection are
  not implemented. The current compositor is a deterministic layer compositor, not a photographic
  stitcher.
- EXIF orientation is not handled.

## 12. Immediate priorities

From `TODO.md`, "Immediate next activity":

1. Connect the JNI export to the editor UI (project model mapping from Compose state, progress and
   cancel in the UI).
2. Verify the Gradle/NDK build with OpenCV for Android and libpng.

Do not extend the advanced editor until the render and export path is verified on a device.

The open P1 items after P1.5 are, in rough order of importance: region-based or verified decoder
behaviour (P1.3), EXIF orientation (P1.2 and P1.4), I/O failure tests with a real full disk or
denied permission (P1.3 and P1.4), benchmarks at tens and hundreds of megapixels (P1.5),
cancellation inside decode and warp (P1.2), and tile-size validation (P1.1).
