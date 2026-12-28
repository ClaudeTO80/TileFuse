# Roadmap

## 0.1.0 – Core baseline
- C++17 data model and transform geometry.
- Initial Android project skeleton.

## 0.2.0 – Manual composition foundation
- Basic layer editing and layout modes.
- Per-image offset, scale, rotation and crop controls.

## 0.3.0 – OpenCV renderer foundation
- Layer compositing and adaptive preview resolution.
- Full-resolution render path with a conservative pixel safety limit.

## 0.4.0 – Project workflow foundation
- Versioned JSON project serialization and validation.
- Snapshot-based undo/redo history.
- Tiled output/processing rectangle planner with overlap support.
- Expanded core tests for persistence, history and tile partitioning.

## 0.5.0 – Streaming rendering and Android integration
- Replace full-frame final rendering with tile-by-tile rendering and a streaming output sink.
- Decode original images in bounded batches; avoid retaining all full-resolution sources.
- Integrate JNI renderer and project serialization with Android storage APIs.
- Verify Android build and device behavior.

## 0.6.0 – Automatic registration
- Multi-image feature matching and robust pairwise transforms.
- Graph-based global transform optimization.
- Automatic projection selection (affine, perspective, cylindrical).
- Manual override of automatic estimates.

## 0.7.0 – Photographic blending
- Exposure compensation.
- Seam finding and seam preview.
- Multi-band blending with tile halos.
- Auto crop and irregular boundary handling.

## 0.5.0
- JNI now compiles the complete portable core, including project JSON serialization/deserialization and tile planning.
- Exposed native project JSON validation to Kotlin.
- Updated native version reporting.
- Streaming image rendering remains pending; tile planning alone does not provide bounded-memory export.
