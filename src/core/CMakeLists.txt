# src/core — status (A, Starter), matrix (B1), partition (B2),
# validate_job (A), trace (A, Starter), fault bridge (A).

add_library(cpulp_core STATIC
  ${CMAKE_CURRENT_SOURCE_DIR}/status.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/trace.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/compute_job.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/matrix.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/partition.cpp)

if(CPULP_FAULT_INJECTION)
  target_sources(cpulp_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fault_bridge.cpp)
endif()

target_include_directories(cpulp_core PUBLIC
  ${PROJECT_SOURCE_DIR}/include
  ${PROJECT_SOURCE_DIR}/src)