# cmake/CpulpFlags.cmake — compiler flags (07 §2). Owner: A (WP-0).
# Every flag applied here is also recorded in CPULP_RECORDED_* for build_info.json (07 §5).

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  message(WARNING "cpulp is specified and tested for GCC (07 §2); ${CMAKE_CXX_COMPILER_ID} is unverified")
endif()

# ---- forbidden flags (07 §2): checked for every Release-type configuration ----
set(_cpulp_forbidden -ffast-math -Ofast -funsafe-math-optimizations -march=native -mtune=native -mfma -flto)
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CPULP_PRESET_NAME MATCHES "^release-")
  set(_cpulp_flag_text "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE} $ENV{CXXFLAGS}")
  foreach(_f IN LISTS _cpulp_forbidden)
    string(FIND " ${_cpulp_flag_text} " " ${_f}" _pos)
    if(NOT _pos EQUAL -1)
      message(FATAL_ERROR "Forbidden flag '${_f}' found in CMAKE_CXX_FLAGS / CXXFLAGS (07 §2)")
    endif()
  endforeach()
endif()

# ---- per-build-type optimization (07 §2, §3) ----
if(CPULP_SANITIZER STREQUAL "none")
  set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g")
else()
  set(CMAKE_CXX_FLAGS_DEBUG "-O1 -g")          # dev-asan / dev-tsan: Debug (O1)
endif()
if(CPULP_ENABLE_TRACE)
  set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")  # trace: Release (O2)
else()
  set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")  # candidate value, frozen before pilot (D-21)
endif()

set(CPULP_COMPILE_OPTIONS
    -ffp-contract=off -fno-fast-math
    -fno-associative-math -fno-reciprocal-math -fno-unsafe-math-optimizations
    -Wall -Wextra -Wpedantic -Wshadow)
set(CPULP_LINK_OPTIONS "")
set(CPULP_COMPILE_DEFINITIONS _GNU_SOURCE)

if(CPULP_WERROR)
  list(APPEND CPULP_COMPILE_OPTIONS -Werror)
endif()

if(CPULP_ISA STREQUAL "avx2")
  list(APPEND CPULP_COMPILE_OPTIONS -mavx2)   # only -mavx2; never -mfma (07 §2)
elseif(NOT CPULP_ISA STREQUAL "portable")
  message(FATAL_ERROR "CPULP_ISA must be portable or avx2 (got '${CPULP_ISA}')")
endif()

if(CPULP_SANITIZER STREQUAL "asan")
  list(APPEND CPULP_COMPILE_OPTIONS -fsanitize=address,undefined -fno-omit-frame-pointer)
  list(APPEND CPULP_LINK_OPTIONS -fsanitize=address,undefined)
elseif(CPULP_SANITIZER STREQUAL "tsan")
  list(APPEND CPULP_COMPILE_OPTIONS -fsanitize=thread)
  list(APPEND CPULP_LINK_OPTIONS -fsanitize=thread)
elseif(NOT CPULP_SANITIZER STREQUAL "none")
  message(FATAL_ERROR "CPULP_SANITIZER must be none, asan or tsan")
endif()

if(CPULP_ENABLE_TRACE)
  list(APPEND CPULP_COMPILE_DEFINITIONS CPULP_ENABLE_TRACE=1)
endif()
if(CPULP_FAULT_INJECTION)
  list(APPEND CPULP_COMPILE_DEFINITIONS CPULP_FAULT_INJECTION=1)
endif()

add_compile_options(${CPULP_COMPILE_OPTIONS})
add_compile_definitions(${CPULP_COMPILE_DEFINITIONS})
if(CPULP_LINK_OPTIONS)
  add_link_options(${CPULP_LINK_OPTIONS})
endif()
