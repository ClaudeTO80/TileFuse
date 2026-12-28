cmake_minimum_required(VERSION 3.22.1)
project(tilefuse_jni LANGUAGES CXX)

# Dependencies are supplied by the build environment, never by local absolute paths:
#   OpenCV_DIR    : directory containing OpenCVConfig.cmake (OpenCV Android SDK, or a host install)
#   TF_DEPS_PREFIX: optional prefix with <prefix>/include and <prefix>/lib holding libpng and zlib
#                   for the target ABI (built by scripts/build-android-deps.sh). When set, PNG and
#                   ZLIB are searched there only, so a host copy is never linked into an APK.
#                   When unset, FindPNG uses the system or NDK-provided copy (host builds).
set(TF_DEPS_PREFIX "" CACHE PATH "Prefix holding libpng and zlib for the target ABI")
if(TF_DEPS_PREFIX)
    # NO_CMAKE_FIND_ROOT_PATH: the NDK toolchain otherwise re-roots absolute search paths
    # under the sysroot, which would hide the prefix.
    set(_tf_find_opts NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)

    find_path(TF_PNG_INCLUDE_DIR png.h PATHS "${TF_DEPS_PREFIX}/include" ${_tf_find_opts} REQUIRED)
    find_library(TF_PNG_LIBRARY NAMES png16 png PATHS "${TF_DEPS_PREFIX}/lib" ${_tf_find_opts} REQUIRED)
    find_path(TF_ZLIB_INCLUDE_DIR zlib.h PATHS "${TF_DEPS_PREFIX}/include" ${_tf_find_opts} REQUIRED)
    find_library(TF_ZLIB_LIBRARY NAMES z PATHS "${TF_DEPS_PREFIX}/lib" ${_tf_find_opts} REQUIRED)

    # FindPNG and FindZLIB honour these cache variables and skip their own search.
    set(PNG_PNG_INCLUDE_DIR "${TF_PNG_INCLUDE_DIR}" CACHE PATH "" FORCE)
    set(PNG_LIBRARY "${TF_PNG_LIBRARY}" CACHE FILEPATH "" FORCE)
    set(ZLIB_INCLUDE_DIR "${TF_ZLIB_INCLUDE_DIR}" CACHE PATH "" FORCE)
    set(ZLIB_LIBRARY "${TF_ZLIB_LIBRARY}" CACHE FILEPATH "" FORCE)
    message(STATUS "TileFuse deps: libpng=${TF_PNG_LIBRARY} zlib=${TF_ZLIB_LIBRARY}")
endif()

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
    ${TF_ROOT}/render/src/memory_budget.cpp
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
