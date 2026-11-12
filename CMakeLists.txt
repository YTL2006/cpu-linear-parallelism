# Top-level build (07 §1). Owner: A (WP-0). Only options, global flags and add_subdirectory.
cmake_minimum_required(VERSION 3.21)
project(cpu_linear_parallelism LANGUAGES CXX)

set(CPULP_ISA "portable" CACHE STRING "ISA flags for the whole project: portable | avx2")
set_property(CACHE CPULP_ISA PROPERTY STRINGS portable avx2)
set(CPULP_SANITIZER "none" CACHE STRING "none | asan (ASan+UBSan) | tsan")
set_property(CACHE CPULP_SANITIZER PROPERTY STRINGS none asan tsan)
option(CPULP_ENABLE_TRACE "Compile CPULP_TRACE scope events (trace preset only)" OFF)
option(CPULP_FAULT_INJECTION "Compile src/runtime/fault_injection.cpp (test builds only)" OFF)
option(CPULP_WERROR "Treat warnings as errors" OFF)
set(CPULP_PRESET_NAME "custom" CACHE STRING "Preset / variant name recorded in build_info.json and E0 case results")
# Errata C1: E0 case results are written under <CPULP_ARTIFACTS_ROOT>/e0-cases/<preset>/,
# never inside the source checkout. Default: $HOME/cpulp-artifacts.
set(CPULP_ARTIFACTS_ROOT "" CACHE PATH "Absolute artifacts root outside the source checkout")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

include(cmake/CpulpFlags.cmake)

# ---- artifacts root (errata C1; 07 §5.2) ----
if(CPULP_ARTIFACTS_ROOT STREQUAL "")
  if(DEFINED ENV{CPULP_ARTIFACTS_ROOT} AND NOT "$ENV{CPULP_ARTIFACTS_ROOT}" STREQUAL "")
    set(_cpulp_art "$ENV{CPULP_ARTIFACTS_ROOT}")
  else()
    set(_cpulp_art "$ENV{HOME}/cpulp-artifacts")
  endif()
  set(CPULP_ARTIFACTS_ROOT "${_cpulp_art}" CACHE PATH "Absolute artifacts root outside the source checkout" FORCE)
endif()
if(NOT IS_ABSOLUTE "${CPULP_ARTIFACTS_ROOT}")
  message(FATAL_ERROR "CPULP_ARTIFACTS_ROOT must be absolute: '${CPULP_ARTIFACTS_ROOT}'")
endif()
get_filename_component(_cpulp_art_real "${CPULP_ARTIFACTS_ROOT}" REALPATH)
get_filename_component(_cpulp_src_real "${PROJECT_SOURCE_DIR}" REALPATH)
string(FIND "${_cpulp_art_real}/" "${_cpulp_src_real}/" _cpulp_art_in_src)
string(FIND "${_cpulp_src_real}/" "${_cpulp_art_real}/" _cpulp_src_in_art)
if(_cpulp_art_in_src EQUAL 0 OR _cpulp_src_in_art EQUAL 0)
  message(FATAL_ERROR "CPULP_ARTIFACTS_ROOT (${_cpulp_art_real}) must be outside the source checkout "
                      "(${_cpulp_src_real}) and must not contain it (errata C1, 07 §5.2)")
endif()

find_package(Threads REQUIRED)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)

enable_testing()
add_subdirectory(src)
add_subdirectory(tests)

include(cmake/BuildInfo.cmake)
