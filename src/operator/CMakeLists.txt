# src/operator — linear_operator.cpp (A3).
add_library(cpulp_operator STATIC ${CMAKE_CURRENT_SOURCE_DIR}/linear_operator.cpp)
target_link_libraries(cpulp_operator PUBLIC cpulp_kernels cpulp_quant cpulp_runtime)
