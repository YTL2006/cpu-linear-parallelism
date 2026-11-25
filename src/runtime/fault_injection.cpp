// src/runtime/fault_injection.cpp — WP-C2a (owner C). Test builds only (05 §5.1).
#include "runtime/fault_injection.hpp"

#include <atomic>

#include "runtime/executor_impl.hpp"
#include "runtime/fault_injection_internal.hpp"

#if !defined(CPULP_FAULT_INJECTION)
#error "fault_injection.cpp must only be compiled with CPULP_FAULT_INJECTION=ON"
#endif

namespace cpulp {
namespace {

std::atomic<int> g_fail_thread_create_at{-1};
std::atomic<int> g_thread_create_attempts{0};
std::atomic<int> g_fail_worker_pin_at{-1};
std::atomic<int> g_worker_pin_attempts{0};
std::atomic<bool> g_fail_caller_restore{false};
std::atomic<bool> g_fail_aligned_alloc{false};
std::atomic<std::size_t> g_live_worker_threads{0};

}  // namespace

namespace detail {

bool should_fail_thread_create() noexcept {
  const int target = g_fail_thread_create_at.load(std::memory_order_acquire);
  if (target <= 0) {
    return false;
  }
  const int attempt = g_thread_create_attempts.fetch_add(1, std::memory_order_acq_rel) + 1;
  return attempt == target;
}

bool should_fail_worker_pin() noexcept {
  const int target = g_fail_worker_pin_at.load(std::memory_order_acquire);
  if (target <= 0) {
    return false;
  }
  const int attempt = g_worker_pin_attempts.fetch_add(1, std::memory_order_acq_rel) + 1;
  return attempt == target;
}

bool consume_caller_restore_fault() noexcept {
  return g_fail_caller_restore.exchange(false, std::memory_order_acq_rel);
}

bool should_fail_aligned_alloc() noexcept {
  return g_fail_aligned_alloc.load(std::memory_order_acquire);
}

void on_worker_thread_spawn_attempt() noexcept {
  g_live_worker_threads.fetch_add(1, std::memory_order_acq_rel);
}

void on_worker_thread_exit() noexcept {
  g_live_worker_threads.fetch_sub(1, std::memory_order_acq_rel);
}

}  // namespace detail

namespace testing {

void set_fault_plan(const FaultPlan& plan) noexcept {
  g_thread_create_attempts.store(0, std::memory_order_release);
  g_worker_pin_attempts.store(0, std::memory_order_release);
  g_fail_thread_create_at.store(plan.fail_thread_create_at, std::memory_order_release);
  g_fail_worker_pin_at.store(plan.fail_worker_pin_at, std::memory_order_release);
  g_fail_caller_restore.store(plan.fail_caller_restore, std::memory_order_release);
  g_fail_aligned_alloc.store(plan.fail_aligned_alloc, std::memory_order_release);
}

void clear_fault_plan() noexcept { set_fault_plan(FaultPlan{}); }

std::size_t live_worker_threads() noexcept {
  return g_live_worker_threads.load(std::memory_order_acquire);
}

pthread_t worker_thread_handle(const Executor& executor, std::size_t r) noexcept {
  const auto* base = dynamic_cast<const detail::ExecutorBase*>(&executor);
  return base != nullptr ? base->debug_worker_thread_handle(r) : pthread_t{};
}

std::size_t worker_job_access_count(const Executor& executor, std::size_t r) noexcept {
  const auto* base = dynamic_cast<const detail::ExecutorBase*>(&executor);
  return base != nullptr ? base->debug_worker_job_access_count(r) : 0;
}

void reset_worker_job_access_counts(const Executor& executor) noexcept {
  const auto* base = dynamic_cast<const detail::ExecutorBase*>(&executor);
  if (base != nullptr) {
    base->debug_reset_worker_job_access_counts();
  }
}

}  // namespace testing
}  // namespace cpulp
