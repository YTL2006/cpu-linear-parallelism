# src/kernels — fp32_region.cpp (B3), i8_region.cpp (A2).
add_library(cpulp_kernels STATIC
  ${CMAKE_CURRENT_SOURCE_DIR}/fp32_region.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/i8_region.cpp)
target_link_libraries(cpulp_kernels PUBLIC cpulp_core)
