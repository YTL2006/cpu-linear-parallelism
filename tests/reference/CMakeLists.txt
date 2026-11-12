# tests/reference — independent oracles: fp64_gemm (A4), int64_gemm / quant_reference /
# fp32_tolerance (B4). Linked into the test executables and into cpulp_bench (04 §2.4 runner
# validation), hence part of the candidate stub scope (errata C2).
add_library(cpulp_test_reference STATIC
  ${CMAKE_CURRENT_SOURCE_DIR}/fp64_gemm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/int64_gemm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/quant_reference.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/fp32_tolerance.cpp)
target_include_directories(cpulp_test_reference PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cpulp_test_reference PUBLIC cpulp_core)
