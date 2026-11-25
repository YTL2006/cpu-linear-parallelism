// src/runtime/executor_impl.hpp — internal (not public API). Owner: C (WP-C2a).
// Provides ExecutorBase (state machine, owner binding, API C4.2 pre-check order, and
// test observation seam) plus per-strategy factories for Direct (C2a), Spawn (C2b), Pool (C3).
#pragma once

#include <pthread.h>

#include <atomic>
#include <cstddef>
#include <memory>

#include "cpulp/executor.hpp"

namespace cpulp::detail {

enum class ExecutorState : std::uint8_t {
  kCreated = 0,
  kReady,
  kStopped,
  kPoisoned
};

class ExecutorBase : public Executor {
 public:
  explicit ExecutorBase(const ExecutorConfig& config) noexcept : config_(config) {}
  ~ExecutorBase() override = default;

  ExecutorBase(const ExecutorBase&) = delete;
  ExecutorBase& operator=(const ExecutorBase&) = delete;

  ExecutorKind kind() const noexcept final { return config_.kind; }
  std::size_t capacity() const noexcept final { return config_.capacity; }
  const WorkerAffinityReport& worker_affinity_report() const noexcept final {
    return worker_report_;
  }

  Status start(const CallerPlacement& placement) noexcept final;
  Status run(const ComputeJob& job, ExecutionInfo* info) noexcept final;
  Status stop() noexcept final;

#if defined(CPULP_FAULT_INJECTION)
  // Observation hooks (05 §5.1) overridden by PoolExecutor.
  virtual pthread_t debug_worker_thread_handle(std::size_t) const noexcept { return pthread_t{}; }
  virtual std::size_t debug_worker_job_access_count(std::size_t) const noexcept { return 0; }
  virtual void debug_reset_worker_job_access_counts() const noexcept {}

  // Test-only seam allowing runtime self-tests to exercise Direct/Pool before
  // validate_job / validate_plan are implemented. Compiled out when CPULP_FAULT_INJECTION=OFF.
  Status run_prevalidated_for_test(const ComputeJob& job, ExecutionInfo* info) noexcept;
#endif

 protected:
  virtual Status do_start(const CallerPlacement& placement) noexcept = 0;
  virtual Status do_run(const ComputeJob& job, ExecutionInfo* info) noexcept = 0;
  virtual Status do_stop() noexcept = 0;

  const ExecutorConfig& config() const noexcept { return config_; }
  ExecutorState state() const noexcept { return state_.load(std::memory_order_acquire); }
  bool is_in_run() const noexcept { return in_run_.load(std::memory_order_acquire); }
  void set_poisoned() noexcept { state_.store(ExecutorState::kPoisoned, std::memory_order_release); }
  WorkerAffinityReport& mutable_worker_report() noexcept { return worker_report_; }

 private:
  Status run_impl(const ComputeJob& job, ExecutionInfo* info, bool skip_validate_job) noexcept;

  ExecutorConfig config_;
  std::atomic<ExecutorState> state_{ExecutorState::kCreated};
  std::atomic<bool> has_owner_{false};
  pthread_t owner_{};
  std::atomic<bool> in_run_{false};
  WorkerAffinityReport worker_report_{};
};

Status create_direct_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;  // WP-C2a
Status create_spawn_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;   // WP-C2b
Status create_pool_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;    // WP-C3

}  // namespace cpulp::detail
