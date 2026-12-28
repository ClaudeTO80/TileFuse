# Rendering pipeline (0.3.0)

## Shared geometry, separate quality

`OpenCvRenderer` consumes the project model and uses the same source-space crop and effective transform in both quality modes. Preview is not a separate geometry path: it is the same composition rendered with a scale factor applied to the output canvas.

- Preview: longest output edge is capped at `previewMaxDimension` (default 2048 px); it never upscales.
- Final: scale is exactly 1.0 and each image is decoded from its original `sourceUri`.
- Output: BGRA8. Transparent background is the default; `RenderOptions::background` accepts BGRA values in the 0..255 range.
- Layer crop: normalized crop edges are snapped to whole pixels with floor (left, top) and ceil (right, bottom). The canvas bounds use the same snapped edges, so a fractional crop edge never shifts the content by a sub-pixel amount.
- Final crop: `PanoramaProject::finalCrop` is normalized to the computed composition bounds and applied after compositing.
- Safety: `maxOutputPixels` defaults to 12 MP. The current float accumulation uses materially more memory than the final 4-byte-per-pixel output, so this limit must not be increased casually.

## Current limitations

The first renderer uses source-over alpha compositing in premultiplied-alpha space. This is a deterministic layer compositor, not yet a seamless photographic stitcher. In overlapping opaque images, the upper `zOrder` image wins. Seam finding, exposure compensation and multi-band blending are subsequent increments. Tiled, streamed rendering is available through `TileRenderer` (see below).

The renderer currently loads local filesystem paths through `cv::imread`; Android `content://` URIs must be resolved through Android's content resolver and supplied to native code as readable file descriptors or cached files. The JNI bridge is not connected yet.

## Build

```bash
cmake -S . -B build -DTF_BUILD_RENDER=ON -DTF_BUILD_TESTS=ON
cmake --build build --config Release
```

OpenCV components required: `core`, `imgproc`, `imgcodecs`, `features2d`, `calib3d`. The renderer also requires libpng (`find_package(PNG)`).

## Tiled renderer (0.6.0 increment)

`TileRenderer` renders a project in output tiles and streams finished rows to an `OutputSink`. It reuses the full-frame rules through `render/src/render_common.hpp` (crop, transform, premultiplied compositing, un-premultiply), so both paths share one definition.

- Tiles come from `makeTilePlan`: non-overlapping output rectangles plus an optional halo for future filters.
- For each tile, only the source region that can reach it is decoded-and-converted (bounding box of the inverse-mapped tile, with a 3 px margin). Non-overlapping layers are skipped.
- Output is written in row bands of tile height. The largest buffer is one band (`width x tileSize x 4` bytes), not the full canvas.
- `PngFileSink` writes RGBA PNG row by row through libpng. It writes to `<path>.partial` and renames only after a complete, successfully closed file. Cancellation and errors remove the partial file.
- Decoded sources are kept in an LRU cache limited by `sourceCacheBytes` (default 256 MiB).

Measured on a synthetic 4000x3000 (12 MP) composition of four 2000x1500 layers, Linux, GCC 13.3, OpenCV 4.6.0:

| Mode | Peak RSS | Time |
|---|---|---|
| `OpenCvRenderer` full-frame (render only) | 953 MB | ~2.4 s |
| `TileRenderer` to PNG (tile 1024) | 217 MB | ~0.9 s |

The 217 MB includes the decoded sources (about 48 MB here) and the process baseline (about 41 MB). The tiled figure still grows with the number of distinct sources, up to the cache budget.

Equivalence: `tilefuse_render_tests` compares tiled output with full-frame output for tile sizes 7, 64, 100 and 1024, with and without halo, on a scenario with rotation, scale, crop, homography, opacity, z-order and final crop. Measured maximum difference is 0 LSB; the test accepts up to 1 LSB.

Independent reference: the same tests also compare both renderers with a double-precision reference written in the test (no `cv::warpPerspective`). The reference mirrors OpenCV's 1/32 px sample quantisation (`INTER_BITS = 5`); without that mirror the rotated layers differ by about 5 LSB on high-contrast edges. With it, the difference is 0.5 LSB (rounding).

## Remaining limits

- **Decoder is full-image.** OpenCV `imread` decodes the whole source each time a source enters the cache. Region-based decoding is not implemented.
- **PNG only.** There is no progressive JPEG writer. `imwrite` on a full matrix is not streaming and must not be used for final export.
- **Not exposed to Android.** The JNI bridge does not call the renderer yet. No `content://` handling.
- **Halo is unused.** Filters that need neighbouring pixels are not implemented; the halo is carried in the plan only.
- **Cancellation is cooperative at band granularity**, not inside decode or warp.
- **Benchmark is not a CTest.** `tilefuse_tiled_bench full|tiled <dir>` is built with the tests and must be run manually.
