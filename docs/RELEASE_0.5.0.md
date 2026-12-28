# Panorama Forge 0.5.0

## Changes
- Android JNI now links `geometry`, project model, JSON project I/O, and tile planning from the portable C++17 core.
- Added `nativeValidateProjectJson` for native schema/model validation from Kotlin.
- Updated native version string to 0.5.0.
- Expanded tile planner tests to verify exact output-area coverage, bounds, and processing-region containment across multiple canvas sizes.

## Verification
- GCC 14.2 Release configure/build: passed.
- CTest: 1/1 passed.
- Android Gradle/NDK build: not run in this environment.
- OpenCV renderer build: not run; OpenCV development package is not available in this environment.

## Known limitations
- Tiled rendering is not implemented yet. The tile planner only computes tile geometry.
- JNI does not render images yet; it exposes version and project JSON validation.
- Android editor state is not yet serialized to the native project model.
