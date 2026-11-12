# src/runtime — affinity (C1), executor base/Direct/helper/empty job (C2a), Spawn (C2b), Pool (C3).
# fault_injection.cpp is compiled only with CPULP_FAULT_INJECTION=ON (05 §5.1).
add_library(cpulp_runtime STATIC
  ${CMAKE_CURRENT_SOURCE_DIR}/affinity_linux.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/executor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/worker_start.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/direct.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/spawn.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/pool.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/empty_job.cpp)
if(CPULP_FAULT_INJECTION)
  target_sources(cpulp_runtime PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/fault_injection.cpp)
endif()
target_link_libraries(cpulp_runtime PUBLIC cpulp_core Threads::Threads)
