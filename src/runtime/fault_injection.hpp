// src/runtime/fault_injection.hpp — internal test-only interface (05 §5.1). Owner: C (WP-C2a).
// Compiled only when CPULP_FAULT_INJECTION=ON; formal builds must not contain it.
#pragma once

#include <pthread.h>

#include <cstddef>

#include "cpulp/executor.hpp"

namespace cpulp::testing {

struct FaultPlan {
  // 1-based attempt counter reset on each set_fault_plan() call:
  //   1 = fail 1st pthread_create / worker pin, k = fail k-th, -1 (or <= 0) = disabled.
  int fail_thread_create_at = -1;   // k-th pthread_create returns EAGAIN (-1 = off)
  int fail_worker_pin_at = -1;      // r-th worker pin fails (-1 = off)
  // One-shot: consumed on the first CallerPlacement::release() after set_fault_plan().
  bool fail_caller_restore = false;
  bool fail_aligned_alloc = false;  // Matrix::allocate posix_memalign failure (E0-U-MAT-10)
};
void set_fault_plan(const FaultPlan& plan) noexcept;
void clear_fault_plan() noexcept;
// Counts all currently live threads created via cpulp::detail::start_pinned_worker (Pool and Spawn).
std::size_t live_worker_threads() noexcept;   // executor-created threads still alive

// Observation hooks (E0-I-COVER-04)
pthread_t worker_thread_handle(const Executor& executor, std::size_t r) noexcept;
std::size_t worker_job_access_count(const Executor& executor, std::size_t r) noexcept;
void reset_worker_job_access_counts(const Executor& executor) noexcept;

}  // namespace cpulp::testing
