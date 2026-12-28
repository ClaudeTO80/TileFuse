# Persistence, history and tiled rendering foundation

## Project persistence (schema 1)

`serializeProject` and `deserializeProject` in `tilefuse/project_io.hpp` provide a portable JSON format without a third-party dependency. The format stores project identity, layout and projection preferences, final crop, source URIs, source dimensions, per-layer transforms, registration matrices, crop rectangles, z-order, opacity and visibility.

The reader rejects unsupported schema versions, duplicate layer IDs, missing required fields, invalid numeric values, malformed matrices/crops and invalid layer geometry. JSON string parsing supports standard escapes and UTF-16 surrogate pairs in `\\uXXXX` escapes. The C++ API returns a diagnostic instead of throwing parse errors to callers.

The serialization API deliberately does not own file paths or Android content permissions. The Android layer must persist URI permission grants and ensure source URIs remain resolvable when a project is reopened.

## Undo / redo

`ProjectHistory` stores metadata snapshots only; source image pixels are never copied. `commit` records a user-visible edit, clears the redo branch, and enforces a configurable history capacity. A new drag gesture should produce one commit at gesture end rather than one commit per pointer event. Continuous preview updates should not be committed individually.

## Tiled-render planning

`makeTilePlan` divides a large canvas into non-overlapping output rectangles and optionally expanded processing rectangles. Filters that need neighboring pixels (for example multi-band blending) should process the expanded rectangle and copy only the output rectangle into the destination. This increment provides deterministic tile geometry and tests; it does not yet replace the current OpenCV full-frame renderer with a streaming tile sink.

## Memory policy

The preview remains capped by its configured maximum dimension. Final output must use original source files. Before removing the current full-frame pixel guard, the OpenCV renderer must be converted to tile streaming so that the full output canvas and float accumulation buffer are not simultaneously resident in memory.
