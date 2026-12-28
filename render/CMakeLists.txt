find_package(PNG REQUIRED)

add_library(tilefuse_render
  src/opencv_renderer.cpp
  src/tile_renderer.cpp
  src/memory_budget.cpp
  src/png_file_sink.cpp
  src/render_job.cpp)
target_include_directories(tilefuse_render PUBLIC include)
target_include_directories(tilefuse_render PRIVATE src)
target_link_libraries(tilefuse_render PUBLIC tilefuse_core ${OpenCV_LIBS} PRIVATE PNG::PNG)
target_include_directories(tilefuse_render SYSTEM PUBLIC ${OpenCV_INCLUDE_DIRS})
target_compile_features(tilefuse_render PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(tilefuse_render PRIVATE /W4)
else()
  target_compile_options(tilefuse_render PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TF_BUILD_TESTS)
  add_executable(tilefuse_render_tests tests/render_tests.cpp)
  target_include_directories(tilefuse_render_tests PRIVATE tests)
  target_link_libraries(tilefuse_render_tests PRIVATE tilefuse_render)
  add_test(NAME tilefuse_render_tests COMMAND tilefuse_render_tests)

  # P1.3: probes which decode paths work in this build (scanline PNG, truncated input, reduced JPEG, TIFF pages).
  add_executable(tilefuse_decoder_probe tests/decoder_probe_tests.cpp)
  target_include_directories(tilefuse_decoder_probe PRIVATE tests)
  target_link_libraries(tilefuse_decoder_probe PRIVATE tilefuse_render PNG::PNG)
  add_test(NAME tilefuse_decoder_probe COMMAND tilefuse_decoder_probe)

  # Benchmark, not registered with CTest: it writes ~50 MB of fixtures and reports memory.
  add_executable(tilefuse_tiled_bench tests/tiled_memory_bench.cpp)
  target_include_directories(tilefuse_tiled_bench PRIVATE tests)
  target_link_libraries(tilefuse_tiled_bench PRIVATE tilefuse_render)
endif()
