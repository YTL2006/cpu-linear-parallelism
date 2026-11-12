// src/runtime/affinity_linux.cpp — WP-C1 (owner C). SKELETON: every function is a stub.
#include "cpulp/affinity.hpp"

namespace cpulp {

Status get_current_thread_affinity(CpuSet*) noexcept {
  CPULP_STATUS_STUB("WP-C1 get_current_thread_affinity");
}

Status set_current_thread_affinity(const CpuSet&) noexcept {
  CPULP_STATUS_STUB("WP-C1 set_current_thread_affinity");
}

Status pin_current_thread_and_verify(int, CpuSet*) noexcept {
  CPULP_STATUS_STUB("WP-C1 pin_current_thread_and_verify");
}

Status validate_cpu_map(const CpuMap&, const CpuSet&, std::size_t) noexcept {
  CPULP_STATUS_STUB("WP-C1 validate_cpu_map");
}

Status parse_cpu_map(const char*, CpuMap*) noexcept {
  CPULP_STATUS_STUB("WP-C1 parse_cpu_map");
}

Status format_cpu_set(const CpuSet&, char*, std::size_t) noexcept {
  CPULP_STATUS_STUB("WP-C1 format_cpu_set");
}

bool cpu_set_equals_single(const CpuSet&, int) noexcept {
  CPULP_STUB("WP-C1 cpu_set_equals_single");
}

// R1.1 N01 destructor policy is part of WP-C1; the stub must not silently succeed.
CallerPlacement::~CallerPlacement() {
  CPULP_STUB("WP-C1 CallerPlacement::~CallerPlacement");
}

Status CallerPlacement::acquire(const CpuMap&, std::size_t) noexcept {
  CPULP_STATUS_STUB("WP-C1 CallerPlacement::acquire");
}

Status CallerPlacement::release() noexcept {
  CPULP_STATUS_STUB("WP-C1 CallerPlacement::release");
}

bool CallerPlacement::acquired() const noexcept {
  CPULP_STUB("WP-C1 CallerPlacement::acquired");
}

const CpuSet& CallerPlacement::original_allowed() const noexcept {
  CPULP_STUB("WP-C1 CallerPlacement::original_allowed");
}

const CpuMap& CallerPlacement::map() const noexcept {
  CPULP_STUB("WP-C1 CallerPlacement::map");
}

pthread_t CallerPlacement::owner_thread() const noexcept {
  CPULP_STUB("WP-C1 CallerPlacement::owner_thread");
}

int CallerPlacement::caller_observed_cpu() const noexcept {
  CPULP_STUB("WP-C1 CallerPlacement::caller_observed_cpu");
}

}  // namespace cpulp
