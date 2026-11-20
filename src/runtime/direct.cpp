// src/runtime/direct.cpp — WP-C2a (owner C): Direct executor (capacity 1, synchronous caller).
#include "runtime/executor_impl.hpp"

#include <new>

#include "core/trace.hpp"

namespace cpulp::detail {
namespace {

class DirectExecutor final : public ExecutorBase {
 public:
  explicit DirectExecutor(const ExecutorConfig& config) noexcept : ExecutorBase(config) {}

  ~DirectExecutor() override {
    if (is_in_run() || state() == ExecutorState::kPoisoned) {
      fail_stop(Status{ErrorCode::kPoisoned, 0, "direct executor destroyed while active"});
    }
  }

  const char* wait_policy() const noexcept override { return "none"; }
  const char* sync_impl_id() const noexcept override { return "none"; }

 protected:
  Status do_start(const CallerPlacement&) noexcept override {
    mutable_worker_report() = WorkerAffinityReport{};
    return Status{};
  }

  Status do_run(const ComputeJob& job, ExecutionInfo* info) noexcept override {
    CPULP_TRACE("dispatch");
    CPULP_TRACE("caller_region_begin");
    job.fn(job.ctx, job.plan->regions[0]);
    CPULP_TRACE("caller_region_end");
    CPULP_TRACE("completion");
    if (info != nullptr) {
      info->threads_created = 0;
      info->threads_joined = 0;
      info->generation = 0;
    }
    return Status{};
  }

  Status do_stop() noexcept override { return Status{}; }
};

}  // namespace

Status create_direct_executor(const ExecutorConfig& config,
                              std::unique_ptr<Executor>* out) noexcept {
  if (out == nullptr || config.capacity != 1) {
    return Status{ErrorCode::kInvalidArgument, 0, "direct.create.args"};
  }
  std::unique_ptr<DirectExecutor> exec(new (std::nothrow) DirectExecutor(config));
  if (!exec) {
    return Status{ErrorCode::kAllocationFailed, 0, "direct.create.alloc"};
  }
  *out = std::move(exec);
  return Status{};
}

}  // namespace cpulp::detail
