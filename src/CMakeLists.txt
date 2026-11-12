# src/CMakeLists.txt — library targets (07 §1). Owner: A (WP-0). Each module has its own file.
add_subdirectory(core)
add_subdirectory(kernels)
add_subdirectory(quant)
add_subdirectory(runtime)
add_subdirectory(operator)

add_library(cpulp INTERFACE)
target_link_libraries(cpulp INTERFACE cpulp_core cpulp_kernels cpulp_quant cpulp_runtime cpulp_operator)

add_subdirectory(bench)
