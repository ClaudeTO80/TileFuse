add_library(panorama_core
  src/project.cpp
  src/project_io.cpp
  src/tile_plan.cpp
  src/geometry.cpp
)
target_include_directories(panorama_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(panorama_core PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(panorama_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(panorama_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
set_target_properties(panorama_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(PF_BUILD_TESTS)
  enable_testing()
  add_executable(panorama_core_tests tests/core_tests.cpp)
  target_link_libraries(panorama_core_tests PRIVATE panorama_core)
  target_compile_definitions(panorama_core_tests PRIVATE PF_EXPECTED_VERSION="${PROJECT_VERSION}")
  add_test(NAME panorama_core_tests COMMAND panorama_core_tests)
endif()
