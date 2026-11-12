# src/quant — quantization.cpp (A1).
add_library(cpulp_quant STATIC ${CMAKE_CURRENT_SOURCE_DIR}/quantization.cpp)
target_link_libraries(cpulp_quant PUBLIC cpulp_core)
