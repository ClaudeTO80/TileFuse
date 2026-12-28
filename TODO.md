# TileFuse (TileFuse) — Technical TODO

**Baseline:** `0.6.0` (increment in progress)
**Updated:** 28 December 2026

## How to read this file

- `[x]` **Done**: the code is present **and** a build, test or reproducible check in this repository covers it. The note after the item states what was checked.
- `[ ]` **Open**: not done, or only partially done. A note says what is missing.
- A release gate is met only when every item in its section is `[x]`.

> **Status rule:** an item is complete only when the code is present, it compiles in the configuration concerned, and it has a test or a reproducible check. A class or configuration that exists but is not exercised does not count as a completed feature.

## Confirmed decisions

- Alignment is hybrid: automatic registration first, then manual correction.
- Projection is adaptive: affine, perspective and cylindrical.
- The image engine is OpenCV, written in C++17.
- The Android app uses Kotlin and Jetpack Compose.
- Preview is adaptive to canvas size, zoom and display density.
- Export always uses the originals, at full resolution, with controlled memory.
- Layout can be horizontal, vertical or free-form mixed.

## 0. Known state of the 0.6.0 baseline

### Verified in this increment

- [x] CMake configuration of the core; builds with GCC 13.3 and Clang 18, Debug and Release, without OpenCV or NDK.
- [x] Core test suite (`tilefuse_core_tests`) uses an always-on `CHECK` macro. Before this change, `assert` was disabled by `NDEBUG` in Release, so the suite passed without checking anything. A deliberately wrong expectation now fails in Release.
- [x] Tile planner tests: coverage, bounds and overlap, exhaustive on small canvases.
- [x] JSON round-trip and rejection of unsupported schema versions.
- [x] Vision and render modules compile against OpenCV 4.6.0 (GCC 13.3 and Clang 18).
- [x] Native version string is `0.6.0` and is checked against `PROJECT_VERSION` by the core test.
- [x] Render tests compare full-frame and tiled output with an independent double-precision reference, which mirrors OpenCV's 1/32 px sample quantisation. Rotation, scale, homography, negative offsets and tile borders agree within 0.5 LSB (`render/tests/render_tests.cpp`).
- [x] Fractional crop edges: the canvas bounds use pixel-aligned (floor/ceil) edges, the same rule that selects the pixels. Before this fix the output was shifted by half a pixel. Regression tests in `core_tests` and `render_tests`.

### Still unverified or not implemented

- [ ] Build with GCC 14.2 (the earlier report named this compiler; it was not reproduced here).
- [ ] Gradle/NDK build from a clean checkout.
- [ ] Integrated OpenCV Android build (the NDK build is not reproducible without the Android SDK).
- [ ] End-to-end test on an emulator or device.
- [ ] Test with the two initial coastal photographs (they are not in the repository).

### Functional base to preserve

The core is a C++17 library with the project model, geometry and transforms, JSON serialisation, snapshot undo/redo, the tile planner, the full-frame OpenCV renderer, the tiled renderer with a streamed PNG writer, and the JNI bridge (render jobs, validation, version). Do not rewrite working components without a reason.

---

# P0 — Baseline audit and reproducible builds

## P0.1 Repository audit

- [x] Extract 0.6.0 and inventory directories, sources, headers, CMake targets, Android modules, tests and documentation. (Done during this increment; the inventory is not saved as a file.)
- [ ] Compare code with the TODO and classify each item `DONE`, `PARTIAL`, `NOT IMPLEMENTED`, `NOT VERIFIED`. (This file does that for the items it covers; a full pass over every header is still open.)
- [ ] Find unreferenced files, duplicate targets, missing sources, declared-but-undefined APIs and TODO/FIXME markers. (Known: `core/src/project.cpp` is a placeholder.)
- [ ] Verify that examples compile against the installed public API. (There are no examples yet.)
- [ ] Review namespaces, naming, ownership, error handling and C++17 conventions.
- [ ] Update README, changelog and TODO from the real verification results. (README and TODO updated; there is no changelog yet.)

## P0.2 CMake and dependencies

- [x] Separate options for core, tests, vision, renderer, JNI and the Android app. (Root options `TF_BUILD_TESTS`, `TF_BUILD_VISION`, `TF_BUILD_RENDER`; the JNI build is a separate CMake project.)
- [x] The core alone does not require OpenCV or the NDK. (Verified by building the core alone.)
- [x] `find_package(OpenCV)` is centralised and requests only the components used. (Root: `core imgproc` plus `features2d calib3d` for vision and `imgcodecs` for render. The Android project requests `core imgproc imgcodecs`.)
- [ ] Use target properties everywhere, with no global dependencies. (Partly: the render module links per target, but still uses `${OpenCV_LIBS}` and `${OpenCV_INCLUDE_DIRS}`; OpenCV imported targets such as `opencv_core` would be cleaner.)
- [ ] Define coherent static/shared options, and verify export and install rules.
- [ ] Verify the install tree and consumption from an external project through `find_package`.
- [x] Debug and Release builds verified for the core, vision and render modules.
- [x] GCC and Clang verified (GCC 13.3, Clang 18).
- [ ] Add MSVC if the chosen OpenCV toolchain supports it.
- [ ] Fix minimum versions of CMake, compilers, OpenCV, AGP, Gradle, JDK, SDK and NDK. (Only CMake 3.20 for the root and 3.22.1 for the Android CMake are set.)
- [ ] Enable strict warnings and the available sanitizers (ASan/UBSan). (`-Wall -Wextra -Wpedantic` is enabled and clean for core and render; sanitizers have not been run.)
- [ ] Verify clean builds with no cache and no implicit local paths. (The Android CMake uses relative paths and an `OpenCV_DIR` property; not yet verified from a clean checkout.)

## P0.3 Contracts and robustness

- [ ] Define a common error model: codes, messages and context. (Today: diagnostic strings.)
- [ ] Validate sizes, coordinates, crop, scale, rotation, matrices, alpha and non-finite values. (Partly: `isValidImage`, `isValidCrop` and the serialiser validate these; not every entry point.)
- [ ] Prevent overflow in `width * height * channels * bytesPerChannel`. (Pixel counts use 64-bit arithmetic; the byte budget calculation is not fully checked.)
- [ ] Define configurable limits for pixels, dimensions, memory and temporary space. (Pixel limits and the source-cache budget exist; memory and disk limits do not.)
- [ ] Specify coordinate conventions: origin, Y axis, pixel centre vs edge, units and transform order. (Partly documented in `docs/RENDERING.md`. Found during P1.6: `ImageTransform` offsets are the centre of the source, and crop edges are snapped with floor/ceil; the second is now applied to the canvas bounds and documented.)
- [ ] Document the order of crop, transform, alpha, z-order and blending.
- [ ] Define the behaviour of edges outside the canvas and of transparent versus opaque backgrounds. (Transparent and opaque backgrounds are supported; the full specification is open.)
- [ ] Document thread-safety of the public API. (`RenderJob` is documented; the rest is not.)

---

# P1 — Tiled renderer and memory-limited export

**Main technical priority.** The tiled path must not allocate a full-canvas `cv::Mat` or any equivalent buffer holding the whole panorama.

## P1.1 TileRenderer contract

- [x] Define the `TileRenderer` API with project, sources, options and sink. (`TileRenderer::render(project, sink, options)`.)
- [x] Reuse exactly the geometric rules of the full-frame renderer. (Shared helpers in `render/src/render_common.hpp`.)
- [x] Define `Tile`, `TileRect`, `ProcessingRect` and `halo` with explicit coordinates. (`core/include/tilefuse/tile_plan.hpp`.)
- [x] Separate the output rectangle from the expanded processing rectangle. (Verified by the tile planner tests and by equivalence tests with halo 0 and 3.)
- [x] Handle partial tiles on the right and bottom edges. (Canvas sizes 2501×1801 etc. in the tile planner tests; the render scenario uses non-divisible tile sizes.)
- [x] Configure tile size and a per-tile memory budget. (`MemoryBudget::perTileBytes`, checked before output opens and per layer during the render; `testPlannerRejectsInfeasibleBudgets`, `testInfeasibleBudgetCreatesNoOutput`.)
- [ ] Handle invalid tile size, empty canvas and extreme dimensions. (Invalid tile size and empty canvas are reported; extreme dimensions are only partly checked.)
- [x] Cancellation and progress callback, independent of the UI. (Cancellation via the progress callback returning false; checked by `testCancellationRemovesPartialOutput` and by `RenderJob` tests.)

## P1.2 Rendering each tile

- [x] Compute the layers that intersect a tile using conservative transformed bounding boxes. (`PreparedLayer` bounding box with a 2 px margin; layers that cannot reach the tile are skipped.)
- [x] Skip layers that do not intersect the requested area. (Same check as above.)
- [x] Apply the crop according to the geometric contract. (Tile renderer and full renderer give the same pixels; see equivalence tests.)
- [x] Compute local source-to-tile transforms without changing the global geometry. (`sourceRegionFor` and the translation composition in `tile_renderer.cpp`.)
- [x] Handle affine transforms, homographies and negative coordinates. (Homography from the registration matrix and a layer at offset Y = −30 are in the equivalence scenario.)
- [x] Handle borders and interpolation without artificial seams. (Equivalence with the full-frame output, maximum difference 0 LSB across tile sizes 7–1024.)
- [x] Handle alpha, opacity, z-order and background. (`testOpacityAndBackgrounds` and `testZOrderDecidesOverlap` check exact values for full-frame and tiled renders, over transparent and opaque backgrounds.)
- [ ] Define the behaviour for EXIF orientation.
- [ ] Avoid repeated and non-deterministic colour conversions. (The conversion is performed once per decoded source; no formal determinism proof.)
- [ ] Support cancellation inside decode, warp and compositing. (Cancellation works at row-band granularity only.)

## P1.3 Sources and cache

- [ ] Define an abstract `ImageSource` for desktop paths, Android URIs, file descriptors, streams and in-memory fixtures. (Only file paths are supported, through `cv::imread`.)
- [x] Implement an LRU cache with a byte budget. (`SourceCache`, default 256 MiB, checked by the benchmark with four sources.)
- [x] Define the decode policy: full image, region, scanline or tile. (Decision: full image for 0.6.0, recorded in `docs/RENDERING.md` "Decode policy (P1.3)". Scanline is verified for PNG only and not used; region and tile are not implemented. The decision is proposed and needs maintainer confirmation.)
- [ ] Verify which decoders allow partial access; do not assume `imread` is region-based. (Partly verified by `tilefuse_decoder_probe` (`render/tests/decoder_probe_tests.cpp`), OpenCV 4.6.0 on this machine: PNG row-by-row through libpng matches the whole decode exactly; multi-page TIFF pages read alone via `imreadmulti`; reduced JPEG gives ceil dimensions. Not verified: region crop for any format, interlaced and 16-bit PNG, WebP, BMP, HEIF.)
- [x] Document the limit when the decoder needs the full image. (`docs/RENDERING.md`, "Remaining limits".)
- [ ] Keep at most one decoded source at a time when possible. (The cache keeps several sources within its budget instead.)
- [x] Avoid keeping all full-resolution sources in RAM. (Bounded by `sourceCacheBytes`.)
- [ ] Handle eviction, reopening, I/O errors and inaccessible sources. (Eviction and error reporting exist; there is no reopen or retry policy. Truncated PNG input is checked by `tilefuse_decoder_probe`: `imread` returns empty, and the row reader fails after 95 of 192 rows. Inaccessible sources are covered by `testMissingSourceFailsCleanly`.)
- [ ] Keep preview proxies separate from the originals. (No preview proxies exist yet.)
- [x] Ensure export uses originals and never proxies. (There are no proxies; the export path reads only `sourceUri`.)

## P1.4 OutputSink and progressive writer

- [x] Define `OutputSink` with `begin`, `writeRows`, `finish` and `abort`. (`render/include/tilefuse/output_sink.hpp`.)
- [x] Enforce row order. (Rows are appended top to bottom; overflowing or incomplete output is rejected by `PngFileSink`, checked by `testPngSinkRejectsIncompleteOrOverflowingRows`.)
- [x] Implement a progressive PNG writer without a full-canvas buffer. (`PngFileSink`, libpng, one row at a time.)
- [ ] Implement a progressive JPEG writer or identify a scanline-capable encoder.
- [x] Verify the backend. (`cv::imwrite` on a full matrix is not used by the tiled path; the PNG path is streamed by libpng.)
- [ ] If needed, introduce a dedicated encoder, after evaluating its licence and maintenance. (libpng is used; its licence has not been written up in the docs yet.)
- [x] Write to a temporary file and rename atomically on completion. (`<path>.partial` renamed by `finish()`; POSIX replaces atomically, Windows fails if the target exists.)
- [x] On error or cancellation, close the encoder and remove the incomplete file. (Checked by the cancellation and sink-failure tests.)
- [ ] Handle insufficient disk space and denied permissions. (Errors are reported; not tested with a real full disk or denied permission.)
- [x] Expose progress. (`RenderJob::progressPerMille`, exposed to Kotlin through `nativeRenderJobProgress`.)
- [ ] Expose the phase (decode, transform, blend, encode).
- [ ] Define JPEG quality, subsampling, colour profile and PNG compression.
- [ ] Decide how EXIF, ICC and orientation are handled in the output.

## P1.5 Determinism and memory

- [x] Define a stable order of operations, independent of scheduling. (Single-threaded, band by band; layers sorted by z-order.)
- [x] Verify that tile sizes do not change the result beyond the declared tolerance. (Tile sizes 7, 64, 100, 1024 with halo 0 and 3: maximum difference 0 LSB; the test accepts 1 LSB.)
- [x] Measure RSS and peak RAM in a reproducible scenario. (`tilefuse_tiled_bench`: 953 MB full-frame vs 217 MB tiled for 12 MP.)
- [ ] Record tile size, images, resolutions, times, throughput and peak RAM in a log. (The benchmark prints time and peak RSS; no log, no throughput.)
- [ ] Benchmark outputs of tens and hundreds of megapixels. (Only 12 MP has been measured.)
- [ ] Test several large images, wide overlaps and layers outside the canvas. (Four 2000×1500 layers on a 12 MP canvas; wide overlaps and off-canvas layers are only partly covered.)
- [x] Define a RAM budget and the behaviour when it is insufficient. (`MemoryBudget` and `planTiledMemory`; an infeasible budget fails with a diagnostic and creates no file. Tested by `testPlannerAccountingIsExact`, `testInfeasibleBudgetCreatesNoOutput`.)
- [ ] Include decoder, cache, tiles, pyramids and encoder in the budget. (Decoder, cache, tiles and encoder are included, and the cache boundary is tested by `testSourceCacheBoundary`. Pyramids do not exist yet; add them with P5.3.)
- [x] Document that a full-image decoder can still need memory proportional to the source. (`docs/RENDERING.md`.)

## P1.6 Renderer tests

- [x] Generate redistributable synthetic fixtures: gradients, checkerboard, edges, alpha and high-frequency patterns. (`render/tests/test_support.hpp` generates them at test time; no image files are stored in the repository.)
- [x] Test a single layer and multiple compositions. (`testIdentityAndCropAreExact` covers one layer; `testOpacityAndBackgrounds`, `testZOrderDecidesOverlap` and the reference scenarios cover several.)
- [x] Test crop, X/Y offset, scale, rotation, homography, z-order and opacity against expected values. (Identity, integer and fractional crops, z-order and opacity are checked against closed-form values. Rotation, scale, homography and negative offsets are checked against an independent reference, within 0.5 LSB.)
- [x] Test transparent and opaque backgrounds. (`testOpacityAndBackgrounds` checks both explicitly; the reference scenarios run with each.)
- [x] Compare full-frame and tiled output pixel by pixel. (`testTiledMatchesFullFrame`.)
- [x] Define tolerance per channel and metric (maximum error). (1 LSB per channel, documented in the test and in `docs/RENDERING.md`.)
- [x] Test tile sizes, sizes not divisible by tile, and tiles smaller than the source. (Tile 7 against a 320×240 source.)
- [x] Test tile borders and negative coordinates explicitly. (`testNegativeOffsetsAndTileBorders`: negative fractional offsets with tile sizes 1, 5 and 16 at halo 0, and 16 at halo 3, against the reference.)
- [x] Test cancellation, sink errors, decoder errors and incomplete output. (`testCancellationRemovesPartialOutput`, `testSinkFailureLeavesNothing`, `testMissingSourceFailsCleanly`, `testPngSinkRejectsIncompleteOrOverflowingRows`.)
- [x] Test a large synthetic panorama without allocating the full canvas. (Benchmark only; it does not assert. Peak memory is measured, not proven to be free of full-canvas allocations.)

---

# P2 — Android, NDK and end-to-end JNI

## P2.1 Android build

- [ ] Verify the Gradle build from a clean checkout.
- [ ] Pin AGP, Gradle wrapper, JDK, compileSdk, minSdk and NDK. (AGP 8.7.3, Kotlin 2.0.21, compileSdk 35, minSdk 26 and NDK 27.0.12077973 are pinned; CI uses Gradle 8.10.2 without a committed wrapper; JDK 17 in CI. The wrapper itself is still missing: it could not be generated here because `services.gradle.org` is blocked.)
- [x] Configure the ABI: `arm64-v8a` (`ndk.abiFilters`). `x86_64` for emulators is not yet configured.
- [ ] Verify native library packaging and transitive dependencies.
- [ ] Integrate OpenCV Android without local paths. (`-Ptilefuse.openCvDir=...` wiring exists; CI downloads OpenCV Android SDK 4.10.0 and passes it in. Not yet run on GitHub and not built here.)
- [ ] Provide libpng and zlib for Android without local paths. (`scripts/build-android-deps.sh` builds both for arm64-v8a; `TF_DEPS_PREFIX` makes CMake use only that prefix. The prefix lookup was tested on the host with a fake prefix; the Android build of the script has not been run. Its tarballs are not yet pinned by checksum.)
- [ ] Verify OpenCV and encoder licences and redistribution. (libpng is required for Android and is not provided by the NDK; this must be supplied by the build environment.)
- [ ] Configure debug symbols and native crash diagnostics.
- [ ] Verify APK/AAB and installation.

## P2.2 Image import and URIs

- [x] Multiple selection through the Storage Access Framework. (`ActivityResultContracts.OpenMultipleDocuments`, Photo Picker not used.)
- [x] Keep persistent URI permissions when available. (`takePersistableUriPermission` inside `runCatching`.)
- [x] Do not treat `content://` as a filesystem path. (`PanoramaExporter` copies each source through `ContentResolver` into a private cache before the native call.)
- [x] Define the `ContentResolver` to native bridge through a controlled temporary cache. (`PanoramaExporter.rewriteSources`; the cache is removed after each export.)
- [ ] Support JPEG, PNG and HEIC/HEIF according to actual support. (The render path uses OpenCV `imread`; HEIC support on Android is not verified.)
- [x] Read dimensions and metadata without a full decode when not needed. (`inJustDecodeBounds` in `MainActivity`.)
- [ ] Handle EXIF orientation.
- [ ] Handle providers that revoke access, removed files and invalid URIs.
- [ ] Remove orphaned temporary caches left by a crash. (Each export removes its own cache; crash leftovers are not swept.)

## P2.3 JNI API

- [ ] Define an API to create or open a project, add sources, change transforms and read state. (Only validation and rendering exist; the project is still managed in Kotlin.)
- [ ] Expose rendering for preview and export. (Export is exposed; preview is not.)
- [x] Expose progress with a job handle. (`nativeRenderJobProgress`; polling, not a callback.)
- [x] Expose cooperative cancellation and final state. (`nativeCancelRenderJob`, `nativeRenderJobDiagnostic`.)
- [x] Map C++ exceptions to controlled errors; no exception crosses JNI. (Every entry point catches; checked by the JVM test.)
- [x] Manage native handle lifetime and prevent use-after-free. (Registry of `shared_ptr<RenderJob>`; release during a running job is tested.)
- [x] Handle concurrency and destruction while a job is active. (`nativeReleaseRenderJob` while rendering: the render completes; tested.)
- [ ] Avoid unnecessary JSON copies and large pixel buffers. (The JSON is copied once for parsing; not optimised.)
- [ ] Document ownership of strings, buffers, file descriptors and callbacks. (Partly documented in the code.)
- [x] Test malformed inputs and JNI errors. (`tests/jni/src/.../JniBridgeTest.java`: invalid JSON, null arguments, released handle, cancellation, release during render; all checks pass on a host JVM.)

## P2.4 Concurrency and lifecycle

- [x] Do not run rendering or I/O on the main thread. (`PanoramaExporter` uses `Dispatchers.IO`; the UI does not call the exporter yet.)
- [ ] Use dedicated coroutines and dispatchers with lifecycle-aware cancellation in the UI. (The exporter propagates cancellation to native code; no UI screen uses it yet.)
- [ ] Define policies for background jobs and process death.
- [ ] Avoid callbacks into Activities or Composables that are no longer active.
- [ ] Handle screen rotation and Activity recreation.
- [ ] Handle background/foreground transitions and interrupted exports.
- [ ] Evaluate WorkManager for long exports that must outlive the UI.
- [x] Propagate cancellation from Kotlin to C++. (`invokeOnCompletion` calls `nativeCancelRenderJob`; compiled host-side only, not run on a device.)

## P2.5 Projects and storage

- [ ] Save project JSON to app storage.
- [ ] Manage sources through persistent URIs or controlled copies.
- [ ] Implement opening, autosave and recovery after abnormal closure.
- [ ] Handle missing or inaccessible sources.
- [ ] Version the schema and implement migrations. (Schema version 1 is checked; migrations do not exist.)
- [ ] Separate preview and export preferences from geometric data.
- [ ] Handle insufficient space and backup/restore.

## P2.6 Android verification

- [ ] NDK build for `arm64-v8a` from a clean environment.
- [ ] NDK build for `x86_64`, if supported.
- [ ] Import tests from different providers.
- [ ] Tests for export cancelled, backgrounded, rotated and process recreated.
- [ ] Memory tests on a device with limited RAM.
- [ ] Insufficient disk space test.
- [ ] Physical device tests, with model and Android version documented.
- [ ] Verify UI responsiveness during preview and export.

---

# P3 — Android editor and user workflow

## P3.1 Canvas and coordinates

- [ ] Canvas with project coordinates independent of screen coordinates. (The current canvas mixes UI scale with layer positions.)
- [ ] Separate viewport pan/zoom from image transforms.
- [ ] Implement fit-to-content, fit-to-width, 100% and point zoom.
- [ ] Implement touch ↔ canvas ↔ image conversion.
- [ ] Prevent viewport zoom from modifying the project.
- [ ] Draw background, bounding box, selection, handles and guides.

## P3.2 Layers

- [ ] Layer list with thumbnails and names. (Layers are selected with previous/next buttons; no list.)
- [ ] Single selection and, if useful, multiple selection.
- [ ] Z-order editing.
- [ ] Visibility on/off and lock/unlock.
- [ ] Rename and remove.
- [ ] Indicate missing or inaccessible sources.
- [ ] Recording state and warnings per layer.

## P3.3 Geometric edits

- [x] Drag for X/Y offset. (`detectDragGestures` in the canvas.)
- [ ] Pinch zoom and rotation gestures. (Rotation exists as a slider only.)
- [ ] Precise numeric fields for offset, scale and rotation. (Sliders only.)
- [ ] Slider with configurable sensitivity.
- [ ] Individual crop with four handles. (Crop is done with four sliders.)
- [ ] Optional aspect-ratio constraint.
- [ ] Reset of a single parameter and reset of the whole transform. (Reset of the whole transform exists.)
- [ ] Perspective correction with points or handles.
- [ ] Values and units consistent with the data model. (The UI units are not mapped to the model; see P2.3.)

## P3.4 Layout

- [ ] Horizontal layout with a non-destructive initial arrangement. (Horizontal chip sets positions; not yet a verified non-destructive command.)
- [ ] Vertical layout with a non-destructive initial arrangement.
- [ ] Truly free mixed layout, not forced to a grid.
- [ ] Automatic arrangement and spacing commands.
- [ ] Reorder layers without losing transforms.
- [ ] Optional edge/centre alignment and even distribution.
- [ ] Canvas and empty-area management.
- [ ] Change layout without silently overwriting edits.

## P3.5 Preview

- [ ] Compute preview resolution from visible canvas, zoom and display density.
- [ ] Apply a configurable maximum.
- [ ] Generate proxies from the originals and keep them cached.
- [ ] Invalidate only the affected images or regions.
- [ ] Use a fast low-quality preview during drag.
- [ ] Regenerate a higher-quality preview on release.
- [ ] Avoid a full render for local edits where possible.
- [ ] Asynchronous rendering and discarding of obsolete results.
- [ ] Associate each job with a project revision.

## P3.6 Undo/redo

- [ ] Connect the core `ProjectHistory` to the UI. (The core class exists and is tested; the UI does not use it.)
- [ ] Define undoable operations: import, delete, reorder, transform, crop, layout and settings.
- [ ] Group continuous gestures into a single action.
- [x] Do not store pixel snapshots. (Core history stores project snapshots only.)
- [ ] Limit memory and number of operations in the UI.
- [ ] Keep UI state consistent when undo/redo is unavailable.

## P3.7 Export UI

- [ ] Dialog with format, quality, size and colour profile.
- [ ] Show estimated output size and required space.
- [ ] Choose transparency or background.
- [ ] Progress per phase and cancellation.
- [ ] Understandable errors and output destination.
- [ ] Save through MediaStore or SAF, depending on the Android version.
- [ ] Handle file names and collisions.

---

# P4 — Hybrid automatic registration

## P4.1 Feature detection and matching

- [x] Verify and compile the existing vision module against OpenCV 4.6.0.
- [x] Choose ORB as the base feature algorithm (`cv::ORB`); SIFT is not used.
- [x] Configurable parameters for feature count and thresholds. (`RegistrationOptions`.)
- [ ] BF/FLANN matching consistent with descriptors. (Brute-force Hamming matching only.)
- [x] Ratio test. (`ratioThreshold`.)
- [ ] Mutual consistency checks where appropriate.
- [ ] Filter matches that are badly distributed or concentrated in a small region.
- [ ] Handle sky, water, repetitive surfaces and moving subjects.
- [ ] Match on downscaled images while mapping back to original coordinates.

## P4.2 Geometric estimation

- [x] Estimate affine (partial) and homography with RANSAC. (`estimateAffinePartial2D`, `findHomography`.)
- [x] Compare models and choose the simplest compatible one. (Affine is chosen when it explains at least 92 % of the homography inliers.)
- [ ] Check degenerate cases, singular matrices and excessive perspective.
- [x] Report inlier ratio. (`inlierRatio`.)
- [ ] Report mean/median reprojection error and spatial distribution of inliers.
- [ ] Estimate useful overlap and confidence.
- [x] Reject insufficient alignments with a reason. (`diagnostic`: "Not enough reliable feature matches", "RANSAC rejected too many matches", and so on.)
- [ ] Define and test thresholds. (Defaults are set; they are not tested against a dataset.)
- [ ] Verify the module on pairs with real overlap and on pairs with no matches. (Checked manually with a synthetic textured pair: translation (30, 10) estimated to within 0.03 px. Not in the test suite; no real photographs.)

## P4.3 Multi-image graph

- [ ] Build a graph with edges for reliable matches.
- [ ] Search candidate pairs beyond consecutive images.
- [ ] Identify disconnected components and unconnected images.
- [ ] Detect inconsistent edges and loop closures.
- [ ] Visualise relationships and edge quality for diagnostics.
- [ ] Support multi-row/column layouts and imperfect capture order.

## P4.4 Global optimisation

- [ ] Define the root or reference image.
- [ ] Implement global adjustment / bundle adjustment.
- [ ] Minimise reprojection error weighted by confidence.
- [ ] Handle robust loss and outliers.
- [ ] Limit drift and preserve loop closures.
- [ ] Stabilise global scale and rotation; resolve gauge freedom.
- [ ] Test convergence and degenerate cases.
- [ ] Fall back to manual composition if optimisation fails.

## P4.5 Adaptive projection

- [ ] Define measurable criteria for affine, perspective and cylindrical.
- [ ] Estimate field of view, coverage and expected distortion.
- [ ] Select the model from the scene and match quality.
- [ ] Define consistent conversions between source and panorama coordinates.
- [ ] Handle centre and scale of the cylindrical projection.
- [ ] Show the proposed projection and allow manual override.
- [ ] Compare previews across projections.
- [ ] Test planar scenes, landscapes, wide panoramas and captures with parallax.

## P4.6 Hybrid mode

- [ ] Keep `estimatedTransform`, `manualCorrection` and `effectiveTransform` separate. (Partly: the estimate is stored in `ImageTransform::registration` and the user transform (offset, scale, rotation) is separate; there is no explicit manual-correction state, and the effective transform is computed on the fly.)
- [ ] Define the mathematical composition and transform order.
- [ ] Accept, reject or modify the automatic proposal.
- [ ] Realign without overwriting manual corrections without consent.
- [ ] Reset to the automatic estimate and restore the previous state.
- [ ] Show quality and warnings per image.
- [ ] Partial graph recomputation after adding or removing images.

---

# P5 — Photographic fusion

## P5.1 Exposure and colour

- [ ] Estimate exposure differences in overlaps.
- [ ] Implement per-image exposure compensation.
- [ ] Avoid unstable corrections in areas with motion or conflicting colours.
- [ ] Handle white balance and colour differences.
- [ ] Define the working colour space and gamma/linearisation handling.
- [ ] Handle ICC profiles where possible.
- [ ] Expose correction strength and mode.

## P5.2 Seam finding

- [ ] Implement seam finding in overlaps.
- [ ] Define a cost based on colour difference, gradient and content.
- [ ] Avoid important subjects where detectable.
- [ ] Show seams in the preview.
- [ ] Allow manual choice and movement of seams.
- [ ] Save seams and masks, or regenerate them deterministically.
- [ ] Handle absent or insufficient overlap.

## P5.3 Blending

- [ ] Implement feather and multi-band blending.
- [ ] Define pyramid levels and parameters as a function of resolution and overlap.
- [ ] Integrate blending with correct tile halo.
- [ ] Avoid discontinuities between tiles and mask edges.
- [ ] Measure pyramid memory.
- [ ] Fall back to simple blending under a low RAM budget.
- [ ] Test output against synthetic compositions.

## P5.4 Ghosting and parallax

- [ ] Detect or flag overlaps with conflicting content.
- [ ] Handle moving objects: people, cars, boats, waves, leaves.
- [ ] Choose a dominant source in an overlapping zone.
- [ ] Allow brush and eraser masks.
- [ ] Evaluate local or parallax-aware correction after the baseline.
- [ ] Document limits for very different viewpoints.

## P5.5 Auto-crop

- [ ] Compute the valid area from the masks.
- [ ] Implement the largest useful rectangle.
- [ ] Offer manual rectangular crop.
- [ ] Handle irregular borders and transparency.
- [ ] Allow a colour or transparent background.
- [ ] Update preview and export size when the crop changes.

---

# P6 — Tests, quality and performance

## P6.1 Dataset

- [ ] Use the two initial coastal photographs as a local test. (Not in the repository.)
- [x] Do not include private originals in the public repository. (No user photographs are stored.)
- [ ] Verify size, EXIF, orientation, overlap and match quality on the real pair.
- [ ] Measure estimated transforms and residuals.
- [ ] Verify manual and automatic composition.
- [ ] Verify seams, exposure, ghosting and crop.
- [x] Add synthetic fixtures generated at test time. (Render tests; the JVM test generates its PNG sources.)
- [ ] Add small redistributable photographs with a clear licence.

## P6.2 Automated tests

- [x] Unit tests for geometry, crop, transforms and coordinates. (`core_tests`, with the always-on `CHECK`.)
- [x] JSON round-trip and schema rejection tests. (`core_tests`.)
- [ ] Schema migration tests. (There are no migrations yet.)
- [x] Undo/redo tests. (`core_tests`, `ProjectHistory`.)
- [x] Tile planner and TileRenderer tests. (`core_tests`, `tilefuse_render_tests`.)
- [x] Writer tests for incomplete and overflowing output. (`testPngSinkRejectsIncompleteOrOverflowingRows`.)
- [ ] Corrupt input file tests. (Missing files are tested; corrupt or truncated images are not.)
- [ ] Vision tests with good, weak and absent matches. (Not in the suite; see P4.2.)
- [ ] Graph tests with disconnected components and loop closures.
- [ ] Blending tests on known seams and synthetic images.
- [x] JNI tests for valid and invalid input, and for cancellation. (`tests/jni/run_host_test.sh`, a host JVM test. It is not part of CI.)
- [ ] UI tests for import, edit, save, restore and export.

## P6.3 Benchmarks

- [ ] Measure import, preview, feature detection, matching, optimisation, blending and export. (Only render and export are measured.)
- [x] Measure peak CPU RAM. (`tilefuse_tiled_bench`, 12 MP.)
- [ ] Measure GPU memory if a GPU path is used. (No GPU path.)
- [ ] Benchmarks by number of images, resolution, overlap and tile size.
- [ ] Define low, mid and high-end reference Android devices.
- [ ] Document results and regressions between releases.

## P6.4 Continuous integration

- [ ] Linux GCC pipeline for the core. (`core` job, g++ × Debug/Release, in `.github/workflows/ci.yml`. Locally verified for GCC 13.3 Debug only; not yet run on GitHub.)
- [ ] Linux Clang pipeline for the core. (`core` job, clang++ × Debug/Release. Not run yet.)
- [ ] OpenCV renderer pipeline with reproducible dependencies. (`desktop` job uses the Ubuntu OpenCV 4.6 package, which is not pinned by version in the workflow. Locally verified with vision and render on.)
- [ ] Android NDK `arm64-v8a` pipeline. (`android` job builds debug and unsigned release APKs and uploads them. Not yet run on GitHub.)
- [ ] Optional `x86_64` emulator pipeline.
- [ ] JNI bridge on a host JVM. (`jni-host` job runs `tests/jni/run_host_test.sh`; passes locally.)
- [ ] Publish logs, test reports and artefacts.
- [ ] Add static analysis and formatting where compatible.

## P6.5 Documentation and distribution

- [ ] Document architecture and module responsibilities. (`docs/TECHNICAL_DESIGN.md`, not yet current.)
- [ ] Document desktop and Android builds from a clean environment. (Desktop: README. Android: not yet.)
- [ ] Document dependencies, codecs and licences. (libpng and OpenCV are named; licences are not written up.)
- [ ] Document the project format and migrations.
- [ ] Document decoder, writer and memory limits. (Partly: `docs/RENDERING.md`.)
- [ ] Prepare debug and release APKs.
- [ ] Define signing, versioning and the release procedure.
- [ ] Prepare a user guide.
- [ ] Prepare exportable diagnostics without private photographs.

---

# P7 — Later extensions

- [ ] EXIF acquisition metadata and orientation.
- [ ] RAW/DNG after standard formats are stable.
- [ ] GPU acceleration after CPU benchmarks.
- [ ] OpenGL ES/Vulkan for preview, only if justified.
- [ ] Spherical / equirectangular projection as a future extension.
- [ ] TIFF and other high-bit-depth formats.
- [ ] 16-bit / HDR after the 8-bit pipeline is stable.
- [ ] Presets and layout templates.
- [ ] Automatic image ordering by overlap.
- [ ] Batch processing.

---

# Release sequence and acceptance criteria

## 0.7.0 — Real tiled renderer

- [x] Audit of the source and real OpenCV build. (GCC 13.3, Clang 18, OpenCV 4.6.0.)
- [x] TileRenderer with geometry, crop, z-order and alpha.
- [x] OutputSink and at least one truly progressive writer. (PNG.)
- [x] Tiled versus full-frame comparison on synthetic fixtures.
- [x] Peak memory test and measurement. (Benchmark, not a CTest assertion.)
- [x] Documented decoder limits.

**Gate:** no full-canvas buffer in the tiled path; output verified against the reference; memory measured.
**Status:** the gate's technical conditions are met in the working tree. The version number in `CMakeLists.txt` is still 0.6.0 and is not yet bumped.

## 0.8.0 — Android native pipeline

- [ ] Reproducible Gradle/NDK build. (Gradle files written; not built.)
- [ ] OpenCV Android integrated.
- [ ] Photo Picker/SAF import and `content://` support. (SAF import and copy-to-cache exist; not tested on a device.)
- [x] JNI for export, progress, cancel and errors. (Verified on a host JVM.)
- [ ] JNI preview.
- [ ] Test on `arm64-v8a`.

**Gate:** import of a photograph and preview/final rendering on device, with the export saved correctly.
**Status:** not met. The export path is verified on a host JVM only.

## 0.9.0 — Usable editor

- [ ] Canvas, viewport and layers.
- [ ] Gestures and numeric controls.
- [ ] Individual and final crop.
- [ ] Horizontal, vertical and mixed layouts.
- [ ] Undo/redo in the UI.
- [ ] Save and restore.

**Gate:** full manual workflow import → compose → edit → save → reopen → export.

## 0.10.0 — Automatic registration

- [ ] Robust matching.
- [ ] Multi-image graph.
- [ ] Global optimisation.
- [ ] Adaptive projection.
- [ ] Non-destructive manual corrections.

**Gate:** alignment verified on synthetic fixtures and real photographs, with metrics and fallback.

## 0.11.0 — Blending

- [ ] Exposure compensation.
- [ ] Seam finding.
- [ ] Tiled multi-band blending.
- [ ] Ghosting and parallax handling.
- [ ] Auto-crop.

**Gate:** seams and exposure differences reduced, with no artefacts introduced by tile borders.

## 1.0.0 — First stable release

- [ ] Complete CI.
- [ ] End-to-end tests on devices.
- [ ] User and developer documentation.
- [ ] Licences and dependencies verified.
- [ ] Release APK/AAB.
- [ ] Versioned project format with tested migrations.
- [ ] No known blocking bugs in the main workflow.

---

# Technical risks

1. **Non-streaming writer:** an encoder that needs the full matrix removes the benefit of tiling. *Mitigated for PNG; open for JPEG.*
2. **Full-image decoder:** small tiles do not stop `imread` from loading the whole source. *Documented; the cache budget bounds it.*
3. **Seams between tiles:** warp, interpolation, masks and blending need consistent coordinates and halo. *Equivalence tests cover the current geometry; blending is not implemented.*
4. **Parallax:** homography and cylindrical warps do not correct arbitrary viewpoint differences.
5. **Multi-image drift:** chaining pairwise transforms is not enough; global optimisation is required.
6. **Android URIs:** `content://` is not a filesystem path. *Handled by copying into a cache for export.*
7. **Android lifecycle:** jobs and native callbacks must cancel or continue in a controlled way. *Cancellation is propagated; the UI is not yet connected.*
8. **Stale preview:** concurrent jobs can finish out of order; each preview must be tied to a project revision.
9. **Project schema:** paths, URIs, metadata and transforms must be versioned and migratable.
10. **Memory budget:** tiles, sources, caches, pyramids and encoders must share one explicit budget. *The renderer's budget covers the decoder, source cache, band, per-tile working set and encoder (P1.5). Pyramids are not yet present.*

# Definition of Done (common)

An item may be marked `[x]` only when:

- [ ] API/contract is documented.
- [x] Implementation is present.
- [x] Clean build of the relevant configuration passes.
- [x] Relevant automated tests exist and pass.
- [ ] Errors and limits are handled and documented.
- [ ] README, TODO and changelog are updated.
- [ ] No known regression in earlier features.

Where a box above is unchecked, the corresponding item is not Done even if its code exists.

**Immediate next activity:** connect the JNI export to the editor UI (project model mapping from the Compose state, progress and cancel in the UI), then verify the Gradle/NDK build with OpenCV Android and libpng. Do not extend the advanced editor until the render and export path is verified on a device.
