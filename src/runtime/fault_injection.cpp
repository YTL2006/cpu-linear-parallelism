// src/runtime/fault_injection.cpp — WP-C2a (owner C). Test builds only. SKELETON: stubs.
#include "runtime/fault_injection.hpp"

#if !defined(CPULP_FAULT_INJECTION)
#error "fault_injection.cpp must only be compiled with CPULP_FAULT_INJECTION=ON"
#endif

namespace cpulp::testing {

void set_fault_plan(const FaultPlan&) noexcept { CPULP_STUB("WP-C2a set_fault_plan"); }

void clear_fault_plan() noexcept { CPULP_STUB("WP-C2a clear_fault_plan"); }

std::size_t live_worker_threads() noexcept { CPULP_STUB("WP-C2a live_worker_threads"); }

pthread_t worker_thread_handle(const Executor&, std::size_t) noexcept {
  CPULP_STUB("WP-C2a worker_thread_handle");
}

std::size_t worker_job_access_count(const Executor&, std::size_t) noexcept {
  CPULP_STUB("WP-C2a worker_job_access_count");
}

void reset_worker_job_access_counts(const Executor&) noexcept {
  CPULP_STUB("WP-C2a reset_worker_job_access_counts");
}

}  // namespace cpulp::testing
