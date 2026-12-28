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
- Each source is decoded whole once per cache residency and converted to BGRA8. For each tile, only the sub-rectangle of that cached source that can reach the tile is sampled (bounding box of the inverse-mapped tile, with a 3 px margin). Non-overlapping layers are skipped.
- Output is written in row bands of tile height. The largest buffer is one band (`width x tileSize x 4` bytes), not the full canvas.
- `PngFileSink` writes RGBA PNG row by row through libpng. It writes to `<path>.partial` and renames only after a complete, successfully closed file. Cancellation and errors remove the partial file.
- Memory: one `MemoryBudget` (see below) caps everything the renderer holds at the same time. The decoded-source cache gets the remainder.

Measured on a synthetic 4000x3000 (12 MP) composition of four 2000x1500 layers, Linux, GCC 13.3, OpenCV 4.6.0:

| Mode | Peak RSS | Time |
|---|---|---|
| `OpenCvRenderer` full-frame (render only) | 953 MB | ~2.4 s |
| `TileRenderer` to PNG (tile 1024) | 217 MB | ~0.9 s |

The 217 MB includes the decoded sources (about 48 MB here) and the process baseline (about 41 MB). The tiled figure still grows with the number of distinct sources, up to the cache budget.

Equivalence: `tilefuse_render_tests` compares tiled output with full-frame output for tile sizes 7, 64, 100 and 1024, with and without halo, on a scenario with rotation, scale, crop, homography, opacity, z-order and final crop. Measured maximum difference is 0 LSB; the test accepts up to 1 LSB.

Independent reference: the same tests also compare both renderers with a double-precision reference written in the test (no `cv::warpPerspective`). The reference mirrors OpenCV's 1/32 px sample quantisation (`INTER_BITS = 5`); without that mirror the rotated layers differ by about 5 LSB on high-contrast edges. With it, the difference is 0.5 LSB (rounding).

## Memory budget (P1.5)

`TiledRenderOptions::memory` is a `MemoryBudget` with three fields:

- `totalBytes` (default 512 MiB): hard cap for the whole render.
- `perTileBytes` (default 128 MiB): cap for the temporaries of one tile.
- `sinkReserveBytes` (default 16 MiB): allowance for the encoder.

`planTiledMemory` (`render/src/memory_budget.cpp`) splits the total into worst-case reservations, all computed before the output file is opened:

| Part | Bound |
|---|---|
| Encoder | `sinkReserveBytes` |
| Output band and its RGBA copy | `2 x outW x tileHeight x 4` |
| Decode transient (raw image plus BGRA copy) | `2 x largest source (BGRA bytes)` |
| Per-tile working set | `perTileBytes` |
| Decoded-source cache | total minus the four parts above |

The plan is infeasible, and the render fails with a diagnostic and creates no file, when:

- the fixed parts exceed `totalBytes`;
- the cache would be smaller than the largest decoded source;
- the tile's float temporaries (`32 x processingArea + 36 x outputArea` bytes) exceed `perTileBytes`.

During the render, each layer's source region is also checked: `tileFixed + 52 x regionArea` must fit in `perTileBytes`, otherwise the render stops and removes the partial output. The per-source admission check in the cache is a defensive invariant: the plan already guarantees that the cache can hold the largest source, so it cannot trigger through the public API.

Overflowing estimates saturate instead of wrapping, so an absurd size is reported as infeasible.

`TiledRenderResult::memory` returns the plan, and `peakSourceCacheBytes` returns the cache high-water mark. `tilefuse_tiled_bench tiled` prints the breakdown.

On the 12 MP benchmark (tile 1024) the plan reserves 512 MB, but the source cache reaches only about 46 MB and peak RSS is 217 MB. The total is a ceiling, not the expected use.

Not yet in the budget: pyramids and preview proxies. They do not exist yet and must be added to `planTiledMemory` when they are introduced (P5.3, P3.5).

## Decode policy (P1.3)

Decision for 0.6.0: **full image**. Each source is decoded whole by `cv::imread` when it enters the cache. This is the only policy the renderer implements. The other three options are recorded here for the next step.

| Policy | Status | Evidence |
|---|---|---|
| Full image (`cv::imread`) | Implemented; used by both renderers | Every render test; `tilefuse_decoder_probe` checks that `imread` returns the complete image or nothing |
| Scanline (row by row) | Available for non-interlaced 8-bit RGBA PNG through libpng; not used by the renderer | `tilefuse_decoder_probe`: rows read in chunks of 7 match the whole decode exactly; reading 50 rows and stopping is safe |
| Region (crop decode) | Not available. OpenCV 4.6 has no region API, and libjpeg crop-decode is not linked | Not verified for any format |
| Tile | Not implemented | — |

Notes on the verified paths:

- **Scanline PNG does not skip work.** libpng must decompress rows in order, so reaching row *k* costs the decode of rows 0 to *k*. The saving is in memory: one row plus libpng's window, not the full BGRA copy. This has not been measured for memory or time.
- **Truncated input fails in both paths.** A PNG cut to half its size makes `cv::imread` return an empty image. The row reader returned 95 of 192 rows before reporting an error.
- **Reduced JPEG decode** (`IMREAD_REDUCED_COLOR_2`) returns ceil(w/2) x ceil(h/2) for odd sizes. It lowers the decoded size but is not region access.
- **Multi-page TIFF** pages can be read on their own with `cv::imreadmulti`. This is page-level access, not region access. It is verified only for this build's TIFF codec.
- **Not verified:** interlaced PNG, 16-bit PNG, JPEG crop-decode, other formats (WebP, BMP, HEIF). A decoder is not treated as region-capable until a probe demonstrates it.

Changing the policy to scanline or region requires a budget change (the decode transient of `planTiledMemory`) and a new equivalence test against the whole-image path.

## Remaining limits

- **Decoder is full-image.** OpenCV `imread` decodes the whole source each time a source enters the cache. Region-based decoding is not implemented; the decode transient is reserved in the budget. See "Decode policy" above.
- **PNG only.** There is no progressive JPEG writer. `imwrite` on a full matrix is not streaming and must not be used for final export.
- **Not exposed to Android.** The JNI bridge does not call the renderer yet. No `content://` handling.
- **Halo is unused.** Filters that need neighbouring pixels are not implemented; the halo is carried in the plan only.
- **Cancellation is cooperative at band granularity**, not inside decode or warp.
- **Benchmark is not a CTest.** `tilefuse_tiled_bench full|tiled <dir>` is built with the tests and must be run manually.
