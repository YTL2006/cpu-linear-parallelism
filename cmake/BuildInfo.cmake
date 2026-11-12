# cmake/BuildInfo.cmake — build identity (07 §5, R1.1 N05; errata C2). Owner: A (WP-0).
#
# - variant_inputs.json: everything that defines build_variant_id (written at generate time).
# - candidate_sources.txt (errata C2): the translation units linked into cpulp_bench, i.e. the
#   scope of source_stub_count. Test-only sources (tests/support, test executables, fixtures)
#   are not in it.
# - build_info target (ALL): runs scripts/build_info.py after cpulp_bench and every test
#   executable are linked (add_dependencies), so `binaries` hashes the final files.

execute_process(COMMAND ${CMAKE_CXX_COMPILER} --version
                OUTPUT_VARIABLE _cpulp_cxx_version_text OUTPUT_STRIP_TRAILING_WHITESPACE)
string(TOUPPER "${CMAKE_BUILD_TYPE}" _cpulp_bt_upper)
# M1-R1 F06: linker identity. The linker the compiler driver invokes (-print-prog-name=ld) and
# its version line; CMAKE_LINKER / CMAKE_AR / CMAKE_RANLIB are recorded as configured.
execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-prog-name=ld
                OUTPUT_VARIABLE _cpulp_ld_prog OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND ${CMAKE_CXX_COMPILER} -Wl,--version
                OUTPUT_VARIABLE _cpulp_ld_version_text ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
string(REGEX REPLACE "\n.*" "" _cpulp_ld_version_line "${_cpulp_ld_version_text}")

function(_cpulp_json_list out)
  set(items "")
  foreach(v IN LISTS ARGN)
    string(REPLACE "\\" "\\\\" v "${v}")
    string(REPLACE "\"" "\\\"" v "${v}")
    list(APPEND items "\"${v}\"")
  endforeach()
  list(JOIN items ", " joined)
  set(${out} "[${joined}]" PARENT_SCOPE)
endfunction()

function(_cpulp_json_str out value)
  string(REPLACE "\\" "\\\\" value "${value}")
  string(REPLACE "\"" "\\\"" value "${value}")
  string(REPLACE "\n" "\\n" value "${value}")
  set(${out} "\"${value}\"" PARENT_SCOPE)
endfunction()

_cpulp_json_list(_j_opts ${CPULP_COMPILE_OPTIONS})
_cpulp_json_list(_j_defs ${CPULP_COMPILE_DEFINITIONS})
_cpulp_json_list(_j_link ${CPULP_LINK_OPTIONS})
_cpulp_json_str(_j_cxx_path "${CMAKE_CXX_COMPILER}")
_cpulp_json_str(_j_cxx_ver_text "${_cpulp_cxx_version_text}")
_cpulp_json_str(_j_cxx_flags "${CMAKE_CXX_FLAGS}")
_cpulp_json_str(_j_cxx_flags_bt "${CMAKE_CXX_FLAGS_${_cpulp_bt_upper}}")
_cpulp_json_str(_j_exe_ld "${CMAKE_EXE_LINKER_FLAGS}")
_cpulp_json_str(_j_exe_ld_bt "${CMAKE_EXE_LINKER_FLAGS_${_cpulp_bt_upper}}")
_cpulp_json_str(_j_static_ld "${CMAKE_STATIC_LINKER_FLAGS}")
_cpulp_json_str(_j_static_ld_bt "${CMAKE_STATIC_LINKER_FLAGS_${_cpulp_bt_upper}}")
_cpulp_json_str(_j_ld_prog "${_cpulp_ld_prog}")
_cpulp_json_str(_j_ld_ver "${_cpulp_ld_version_line}")
_cpulp_json_str(_j_cmake_linker "${CMAKE_LINKER}")
_cpulp_json_str(_j_cmake_ar "${CMAKE_AR}")
_cpulp_json_str(_j_cmake_ranlib "${CMAKE_RANLIB}")
if(CPULP_ENABLE_TRACE)
  set(_j_trace true)
else()
  set(_j_trace false)
endif()
if(CPULP_FAULT_INJECTION)
  set(_j_fi true)
else()
  set(_j_fi false)
endif()

file(WRITE "${CMAKE_BINARY_DIR}/variant_inputs.json" "{
  \"compiler\": { \"path\": ${_j_cxx_path}, \"id\": \"${CMAKE_CXX_COMPILER_ID}\", \"version\": \"${CMAKE_CXX_COMPILER_VERSION}\", \"version_text\": ${_j_cxx_ver_text} },
  \"cmake\": { \"version\": \"${CMAKE_VERSION}\", \"generator\": \"${CMAKE_GENERATOR}\", \"preset\": \"${CPULP_PRESET_NAME}\", \"build_type\": \"${CMAKE_BUILD_TYPE}\" },
  \"options\": { \"CPULP_ISA\": \"${CPULP_ISA}\", \"CPULP_SANITIZER\": \"${CPULP_SANITIZER}\", \"CPULP_ENABLE_TRACE\": ${_j_trace}, \"CPULP_FAULT_INJECTION\": ${_j_fi}, \"CPULP_WERROR\": \"${CPULP_WERROR}\" },
  \"flags\": { \"cxx_flags\": ${_j_cxx_flags}, \"cxx_flags_build_type\": ${_j_cxx_flags_bt}, \"compile_options\": ${_j_opts}, \"defines\": ${_j_defs}, \"link_options\": ${_j_link}, \"cxx_standard\": \"17\", \"cxx_extensions\": false },
  \"link\": { \"exe_linker_flags\": ${_j_exe_ld}, \"exe_linker_flags_build_type\": ${_j_exe_ld_bt}, \"static_linker_flags\": ${_j_static_ld}, \"static_linker_flags_build_type\": ${_j_static_ld_bt}, \"driver_ld\": ${_j_ld_prog}, \"ld_version\": ${_j_ld_ver}, \"cmake_linker\": ${_j_cmake_linker}, \"cmake_ar\": ${_j_cmake_ar}, \"cmake_ranlib\": ${_j_cmake_ranlib} }
}
")
# M1-R1 F06: target-level link inputs of cpulp_bench (link options and libraries, including the
# whole-archive wrapping), evaluated at generate time; build_info.py adds them to the
# build_variant_id input as "link.cpulp_bench_target".
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/variant_link_target.txt" CONTENT
"LINK_OPTIONS=$<JOIN:$<TARGET_PROPERTY:cpulp_bench,LINK_OPTIONS>,|>
LINK_LIBRARIES=$<JOIN:$<TARGET_PROPERTY:cpulp_bench,LINK_LIBRARIES>,|>
")

# ---- errata C2: candidate link closure ----
set(_cpulp_candidate_targets cpulp_core cpulp_kernels cpulp_quant cpulp_runtime cpulp_operator
    cpulp_test_reference cpulp_bench_lib cpulp_bench)
set(_cpulp_cand_lines "")
foreach(t IN LISTS _cpulp_candidate_targets)
  string(APPEND _cpulp_cand_lines "$<JOIN:$<TARGET_PROPERTY:${t},SOURCES>,\n>\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/candidate_sources.txt" CONTENT "${_cpulp_cand_lines}")

# ---- build_info.json after every link ----
get_property(_cpulp_test_exes GLOBAL PROPERTY CPULP_TEST_EXECUTABLES)
add_custom_target(build_info ALL
  COMMAND ${Python3_EXECUTABLE} -B "${PROJECT_SOURCE_DIR}/scripts/build_info.py"
          --source-root "${PROJECT_SOURCE_DIR}"
          --build-dir "${CMAKE_BINARY_DIR}"
          --variant-inputs "${CMAKE_BINARY_DIR}/variant_inputs.json"
          --candidate-sources "${CMAKE_BINARY_DIR}/candidate_sources.txt"
          --variant-link-target "${CMAKE_BINARY_DIR}/variant_link_target.txt"
          --out "${CMAKE_BINARY_DIR}/build_info.json"
  COMMENT "Writing build_info.json (source_rev, build_variant_id, binaries SHA-256, stub_count)"
  VERBATIM)
add_dependencies(build_info cpulp_bench ${_cpulp_test_exes})
