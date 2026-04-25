cmake_minimum_required(VERSION 3.22)

project(X4SVSim
  VERSION 0.1.0
  DESCRIPTION "Hybrid SystemVerilog simulator MVP kernel"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(x4sv_core
  src/Parser.cpp
  src/Rtl.cpp
  src/Scheduler.cpp
  src/Simulator.cpp
  src/SvSubsetParser.cpp
  src/VcdWriter.cpp
  src/Value.cpp)

target_include_directories(x4sv_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
  target_compile_options(x4sv_core PRIVATE /W4)
else()
  target_compile_options(x4sv_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(x4svsim src/main.cpp)
target_link_libraries(x4svsim PRIVATE x4sv_core)

add_executable(x4sv_tests tests/test_core.cpp)
target_link_libraries(x4sv_tests PRIVATE x4sv_core)

enable_testing()
add_test(NAME x4sv_core_tests COMMAND x4sv_tests)
