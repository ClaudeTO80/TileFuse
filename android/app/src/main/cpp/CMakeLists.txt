cmake_minimum_required(VERSION 3.22.1)
project(tilefuse_jni LANGUAGES CXX)

# Dependencies are supplied by the build environment, never by local absolute paths:
#   OpenCV_DIR : directory containing OpenCVConfig.cmake (OpenCV Android SDK, or a host install)
#   PNG_*      : libpng, found through FindPNG (see docs/ANDROID_INTEGRATION.md)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)
find_package(PNG REQUIRED)

set(TF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../")

add_library(tilefuse_core STATIC
    ${TF_ROOT}/core/src/geometry.cpp
    ${TF_ROOT}/core/src/project.cpp
    ${TF_ROOT}/core/src/project_io.cpp
    ${TF_ROOT}/core/src/tile_plan.cpp)
target_include_directories(tilefuse_core PUBLIC ${TF_ROOT}/core/include)
target_compile_features(tilefuse_core PUBLIC cxx_std_17)
set_target_properties(tilefuse_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(tilefuse_render STATIC
    ${TF_ROOT}/render/src/opencv_renderer.cpp
    ${TF_ROOT}/render/src/tile_renderer.cpp
    ${TF_ROOT}/render/src/png_file_sink.cpp
    ${TF_ROOT}/render/src/render_job.cpp)
target_include_directories(tilefuse_render PUBLIC ${TF_ROOT}/render/include)
target_include_directories(tilefuse_render PRIVATE ${TF_ROOT}/render/src)
target_link_libraries(tilefuse_render PUBLIC tilefuse_core ${OpenCV_LIBS} PRIVATE PNG::PNG)
target_compile_features(tilefuse_render PUBLIC cxx_std_17)
set_target_properties(tilefuse_render PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(tilefuse_jni SHARED native_bridge.cpp)
target_link_libraries(tilefuse_jni PRIVATE tilefuse_render)
if(NOT ANDROID)
    # The NDK supplies jni.h itself; host builds (used by tests/jni) need the JDK headers.
    find_package(JNI REQUIRED)
    target_include_directories(tilefuse_jni PRIVATE ${JNI_INCLUDE_DIRS})
endif()
target_compile_features(tilefuse_jni PRIVATE cxx_std_17)
if(ANDROID)
    find_library(android-log-lib log)
    target_link_libraries(tilefuse_jni PRIVATE ${android-log-lib})
endif()
