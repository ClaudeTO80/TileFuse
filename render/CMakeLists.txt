find_package(PNG REQUIRED)

add_library(panorama_render
  src/opencv_renderer.cpp
  src/tile_renderer.cpp
  src/png_file_sink.cpp
  src/render_job.cpp)
target_include_directories(panorama_render PUBLIC include)
target_include_directories(panorama_render PRIVATE src)
target_link_libraries(panorama_render PUBLIC panorama_core ${OpenCV_LIBS} PRIVATE PNG::PNG)
target_include_directories(panorama_render SYSTEM PUBLIC ${OpenCV_INCLUDE_DIRS})
target_compile_features(panorama_render PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(panorama_render PRIVATE /W4)
else()
  target_compile_options(panorama_render PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(PF_BUILD_TESTS)
  add_executable(panorama_render_tests tests/render_tests.cpp)
  target_include_directories(panorama_render_tests PRIVATE tests)
  target_link_libraries(panorama_render_tests PRIVATE panorama_render)
  add_test(NAME panorama_render_tests COMMAND panorama_render_tests)

  # Benchmark, not registered with CTest: it writes ~50 MB of fixtures and reports memory.
  add_executable(panorama_tiled_bench tests/tiled_memory_bench.cpp)
  target_include_directories(panorama_tiled_bench PRIVATE tests)
  target_link_libraries(panorama_tiled_bench PRIVATE panorama_render)
endif()
