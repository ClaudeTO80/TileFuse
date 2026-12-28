# Panorama Forge — technical design

## Product decisions

- Alignment: hybrid. Automatic registration proposes transforms; the user can refine them.
- Projection: adaptive. Affine and perspective registration are estimated from image content; cylindrical projection is a separate panorama-warping stage.
- Vision: OpenCV in the C++ layer.
- Android UI: Kotlin + Jetpack Compose.
- Portable core: C++17, with no Android or OpenCV dependency.

## Module boundaries

- `core`: project data, validation, geometry and transform composition.
- `vision`: OpenCV feature extraction, matching and registration.
- `blending` (planned): masks, exposure compensation, seam finding and blending.
- `renderer` (planned): preview and full-resolution rasterization.
- Android app: import, interactive editing, project lifecycle and export.
- JNI: narrow bridge between Kotlin and native operations; Android types must not leak into the core.

## Coordinate conventions

- Source image coordinates use pixel units, origin at the top-left.
- Crop values are normalized source coordinates in `[0,1]`; right and bottom are exclusive.
- `offsetX/offsetY` locate the source image centre in canvas coordinates.
- Scale must be finite and strictly positive. Rotation is in degrees, clockwise in the screen coordinate convention.
- Registration maps source coordinates into the registration reference frame. User transforms are applied after registration.
- Opacity is constrained to `[0,1]`.

## Non-destructive transform model

`PanoramaImage.transform.registration` stores the estimated transform. User offset, scale and rotation remain separate. The effective matrix is `userTransform * registration`. Re-running registration can therefore replace the estimate without overwriting user-authored controls. The current Android editor is a manual preview/editor prototype; its controls are not yet serialized into the C++ project model.

## Preview versus export

The editor decodes downsampled bitmaps for responsive interaction. Original document URIs are retained and should be reopened for full-resolution export. Preview pixels must never be treated as source assets. A future renderer will process large outputs in tiles to constrain peak memory.

## Current 0.2 implementation boundary

Implemented: portable transform/crop validation and geometry helpers, Android multi-select import, preview composition, drag positioning, scale, rotation, per-image crop sliders, and horizontal/vertical/mixed placement.

Not yet implemented: project persistence, undo/redo, final-canvas crop, native full-resolution composition, exposure compensation, seam finding, blending, and Android JNI calls into the OpenCV registrar. OpenCV is optional in the desktop CMake build and is not yet wired into the Android packaging.
