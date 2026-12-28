add_library(tilefuse_core
  src/project.cpp
  src/project_io.cpp
  src/tile_plan.cpp
  src/geometry.cpp
)
target_include_directories(tilefuse_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(tilefuse_core PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(tilefuse_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(tilefuse_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
set_target_properties(tilefuse_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(TF_BUILD_TESTS)
  enable_testing()
  add_executable(tilefuse_core_tests tests/core_tests.cpp)
  target_link_libraries(tilefuse_core_tests PRIVATE tilefuse_core)
  target_compile_definitions(tilefuse_core_tests PRIVATE TF_EXPECTED_VERSION="${PROJECT_VERSION}")
  add_test(NAME tilefuse_core_tests COMMAND tilefuse_core_tests)
endif()
