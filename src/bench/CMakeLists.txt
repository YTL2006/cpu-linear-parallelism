# src/bench — runner (Starter, A) + sequence.cpp (C5).
add_library(cpulp_bench_lib STATIC
  ${CMAKE_CURRENT_SOURCE_DIR}/artifacts.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/block_plan.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/config_table.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/csv_enums.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/inputs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/json_util.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/manifest.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/numerical_evidence.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/placement.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/raw_writer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/scopes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sequence.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sha256.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/timing.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/validation.cpp)
# 04 §2.4 / §2.7: the runner validates against the independent oracles in tests/reference.
target_link_libraries(cpulp_bench_lib PUBLIC cpulp cpulp_test_reference)
target_compile_definitions(cpulp_bench_lib PUBLIC CPULP_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

add_executable(cpulp_bench ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp)
# Whole-archive link of the candidate libraries (errata C2): every candidate translation unit is
# present in the binary, so binary_stub_markers reflects all of them, not only the objects that
# happen to be referenced at the skeleton stage.
target_link_libraries(cpulp_bench PRIVATE
  "-Wl,--whole-archive"
  cpulp_core cpulp_kernels cpulp_quant cpulp_runtime cpulp_operator cpulp_test_reference cpulp_bench_lib
  "-Wl,--no-whole-archive"
  cpulp_bench_lib Threads::Threads)
