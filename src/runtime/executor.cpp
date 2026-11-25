// src/runtime/executor.cpp — WP-C2a (owner C): make_executor, ExecutorBase state machine,
// pre-check order (kWrongThread -> lifecycle -> kBusy -> job/plan), and owner-thread binding.
#include "cpulp/executor.hpp"

#include "core/trace.hpp"
#include "runtime/executor_impl.hpp"

namespace cpulp {
namespace {

class ScopedRunFlag {
 public:
  explicit ScopedRunFlag(std::atomic<bool>& flag) noexcept : flag_(flag) {
    flag_.store(true, std::memory_order_release);
  }
  ~ScopedRunFlag() { flag_.store(false, std::memory_order_release); }

  ScopedRunFlag(const ScopedRunFlag&) = delete;
  ScopedRunFlag& operator=(const ScopedRunFlag&) = delete;

 private:
  std::atomic<bool>& flag_;
};

bool valid_affinity_policy(AffinityPolicy policy) noexcept {
  return policy == AffinityPolicy::kPinAndVerify || policy == AffinityPolicy::kNoPinDiagnostic;
}

}  // namespace

namespace detail {

Status ExecutorBase::start(const CallerPlacement& placement) noexcept {
  if (has_owner_.load(std::memory_order_acquire)) {
    if (!::pthread_equal(::pthread_self(), owner_)) {
      return Status{ErrorCode::kWrongThread, 0, "executor.start.wrong_thread_existing"};
    }
  }

  const ExecutorState cur = state_.load(std::memory_order_acquire);
  if (cur == ExecutorState::kReady) {
    return Status{ErrorCode::kBusy, 0, "executor.start.already_ready"};
  }
  if (cur == ExecutorState::kStopped) {
    return Status{ErrorCode::kExecutorStopped, 0, "executor.start.already_stopped"};
  }
  if (cur == ExecutorState::kPoisoned) {
    return Status{ErrorCode::kPoisoned, 0, "executor.start.poisoned"};
  }

  // cur == ExecutorState::kCreated; any validation or do_start failure transitions to kStopped
  // without recording an owner (02 C4.2).
  if (!placement.acquired()) {
    state_.store(ExecutorState::kStopped, std::memory_order_release);
    return Status{ErrorCode::kInvalidArgument, 0, "executor.start.placement_not_acquired"};
  }
  if (!::pthread_equal(::pthread_self(), placement.owner_thread())) {
    state_.store(ExecutorState::kStopped, std::memory_order_release);
    return Status{ErrorCode::kWrongThread, 0, "executor.start.wrong_thread"};
  }
  if (placement.map().size < config_.capacity) {
    state_.store(ExecutorState::kStopped, std::memory_order_release);
    return Status{ErrorCode::kAffinityInvalidMap, 0, "executor.start.map_too_short"};
  }
  if (config_.affinity == AffinityPolicy::kPinAndVerify) {
    const Status map_st =
        validate_cpu_map(placement.map(), placement.original_allowed(), config_.capacity);
    if (!map_st.ok()) {
      state_.store(ExecutorState::kStopped, std::memory_order_release);
      return map_st;
    }
  }

  CPULP_TRACE("executor_start_begin");
  const Status st = do_start(placement);
  if (!st.ok()) {
    state_.store(ExecutorState::kStopped, std::memory_order_release);
    return st;
  }

  owner_ = placement.owner_thread();
  has_owner_.store(true, std::memory_order_release);
  state_.store(ExecutorState::kReady, std::memory_order_release);
  CPULP_TRACE("executor_start_end");
  return Status{};
}

Status ExecutorBase::run(const ComputeJob& job, ExecutionInfo* info) noexcept {
  return run_impl(job, info, /*skip_validate_job=*/false);
}

#if defined(CPULP_FAULT_INJECTION)
Status ExecutorBase::run_prevalidated_for_test(const ComputeJob& job,
                                               ExecutionInfo* info) noexcept {
  return run_impl(job, info, /*skip_validate_job=*/true);
}
#endif

Status ExecutorBase::run_impl(const ComputeJob& job, ExecutionInfo* info,
                              bool skip_validate_job) noexcept {
  // 02 C4.2 frozen pre-check order:
  // 1) Owner check (only after start() succeeded and recorded owner_)
  if (has_owner_.load(std::memory_order_acquire)) {
    if (!::pthread_equal(::pthread_self(), owner_)) {
      return Status{ErrorCode::kWrongThread, 0, "executor.run.wrong_thread"};
    }
  }

  // 2) Lifecycle state check
  const ExecutorState cur = state_.load(std::memory_order_acquire);
  if (cur == ExecutorState::kCreated) {
    return Status{ErrorCode::kExecutorNotStarted, 0, "executor.run.not_started"};
  }
  if (cur == ExecutorState::kStopped) {
    return Status{ErrorCode::kExecutorStopped, 0, "executor.run.stopped"};
  }
  if (cur == ExecutorState::kPoisoned) {
    return Status{ErrorCode::kPoisoned, 0, "executor.run.poisoned"};
  }

  // 3) Same-owner re-entrancy check
  if (in_run_.load(std::memory_order_acquire)) {
    return Status{ErrorCode::kBusy, 0, "executor.run.busy"};
  }

  // 4) Job / plan / capacity validation
  if (!skip_validate_job) {
    const Status job_st = validate_job(job);
    if (!job_st.ok()) {
      return job_st;
    }
  } else {
    if (job.fn == nullptr || job.plan == nullptr) {
      return Status{ErrorCode::kInvalidArgument, 0, "executor.run.prevalidated_null"};
    }
    if (job.kind != JobKind::kEmpty && job.ctx == nullptr) {
      return Status{ErrorCode::kInvalidArgument, 0, "executor.run.prevalidated_ctx"};
    }
    if (job.plan->active_p == 0 || job.plan->active_p > kMaxParticipants) {
      return Status{ErrorCode::kInvalidPlan, 0, "executor.run.prevalidated_active_p"};
    }
  }

  if (job.plan->active_p == 0 || job.plan->active_p > config_.capacity) {
    return Status{ErrorCode::kInvalidPlan, 0, "executor.run.active_p_exceeds_capacity"};
  }
  if (config_.kind == ExecutorKind::kDirect && job.plan->active_p != 1) {
    return Status{ErrorCode::kInvalidPlan, 0, "executor.run.direct_active_p"};
  }

  ScopedRunFlag run_guard(in_run_);
  if (info != nullptr) {
    *info = ExecutionInfo{};
    info->requested_p = job.plan->requested_p;
    info->active_p = job.plan->active_p;
  }

  const Status st = do_run(job, info);
  if (info != nullptr && info->status.ok() && !st.ok()) {
    info->status = st;
  }
  return st;
}

Status ExecutorBase::stop() noexcept {
  if (has_owner_.load(std::memory_order_acquire)) {
    if (!::pthread_equal(::pthread_self(), owner_)) {
      return Status{ErrorCode::kWrongThread, 0, "executor.stop.wrong_thread"};
    }
  }

  const ExecutorState cur = state_.load(std::memory_order_acquire);
  if (cur == ExecutorState::kCreated || cur == ExecutorState::kStopped) {
    return Status{};
  }
  if (cur == ExecutorState::kPoisoned) {
    fail_stop(Status{ErrorCode::kPoisoned, 0, "executor.stop.poisoned"});
  }
  if (in_run_.load(std::memory_order_acquire)) {
    return Status{ErrorCode::kBusy, 0, "executor.stop.busy"};
  }

  CPULP_TRACE("executor_stop_begin");
  const Status st = do_stop();
  if (!st.ok()) {
    state_.store(ExecutorState::kPoisoned, std::memory_order_release);
    fail_stop(st);
  }
  state_.store(ExecutorState::kStopped, std::memory_order_release);
  CPULP_TRACE("executor_stop_end");
  return Status{};
}

}  // namespace detail

Status make_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept {
  if (out == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, "make_executor.out_null"};
  }
  if (!valid_affinity_policy(config.affinity)) {
    return Status{ErrorCode::kInvalidArgument, 0, "make_executor.affinity_policy"};
  }
  if (config.capacity == 0 || config.capacity > kMaxParticipants) {
    return Status{ErrorCode::kInvalidArgument, 0, "make_executor.capacity"};
  }

  switch (config.kind) {
    case ExecutorKind::kDirect:
      if (config.capacity != 1) {
        return Status{ErrorCode::kInvalidArgument, 0, "make_executor.direct_capacity"};
      }
      return detail::create_direct_executor(config, out);
    case ExecutorKind::kSpawn:
      return detail::create_spawn_executor(config, out);
    case ExecutorKind::kPool:
      return detail::create_pool_executor(config, out);
  }
  return Status{ErrorCode::kInvalidArgument, 0, "make_executor.kind"};
}

}  // namespace cpulp
