cmake_minimum_required(VERSION 3.22.1)
project(panorama_jni LANGUAGES CXX)

# Dependencies are supplied by the build environment, never by local absolute paths:
#   OpenCV_DIR : directory containing OpenCVConfig.cmake (OpenCV Android SDK, or a host install)
#   PNG_*      : libpng, found through FindPNG (see docs/ANDROID_INTEGRATION.md)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)
find_package(PNG REQUIRED)

set(PF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../")

add_library(panorama_core STATIC
    ${PF_ROOT}/core/src/geometry.cpp
    ${PF_ROOT}/core/src/project.cpp
    ${PF_ROOT}/core/src/project_io.cpp
    ${PF_ROOT}/core/src/tile_plan.cpp)
target_include_directories(panorama_core PUBLIC ${PF_ROOT}/core/include)
target_compile_features(panorama_core PUBLIC cxx_std_17)
set_target_properties(panorama_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(panorama_render STATIC
    ${PF_ROOT}/render/src/opencv_renderer.cpp
    ${PF_ROOT}/render/src/tile_renderer.cpp
    ${PF_ROOT}/render/src/png_file_sink.cpp
    ${PF_ROOT}/render/src/render_job.cpp)
target_include_directories(panorama_render PUBLIC ${PF_ROOT}/render/include)
target_include_directories(panorama_render PRIVATE ${PF_ROOT}/render/src)
target_link_libraries(panorama_render PUBLIC panorama_core ${OpenCV_LIBS} PRIVATE PNG::PNG)
target_compile_features(panorama_render PUBLIC cxx_std_17)
set_target_properties(panorama_render PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(panorama_jni SHARED native_bridge.cpp)
target_link_libraries(panorama_jni PRIVATE panorama_render)
if(NOT ANDROID)
    # The NDK supplies jni.h itself; host builds (used by tests/jni) need the JDK headers.
    find_package(JNI REQUIRED)
    target_include_directories(panorama_jni PRIVATE ${JNI_INCLUDE_DIRS})
endif()
target_compile_features(panorama_jni PRIVATE cxx_std_17)
if(ANDROID)
    find_library(android-log-lib log)
    target_link_libraries(panorama_jni PRIVATE ${android-log-lib})
endif()
