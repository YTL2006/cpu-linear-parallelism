// src/runtime/pool.cpp — WP-C3 (owner C): persistent blocking pool (blocking_condvar_v1,
// pool_percv_v1), destructor policy per 02 C4.2 (R1.1 N01).
#include "runtime/executor_impl.hpp"

#include <pthread.h>

#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>

#include "core/trace.hpp"
#include "runtime/worker_start.hpp"

namespace cpulp::detail {
namespace {

class PoolExecutor;

struct alignas(64) WorkerSlot {
  pthread_cond_t work_cv{};
  bool cv_inited = false;
  pthread_t thread{};
  bool thread_created = false;
  std::size_t worker_index = 0;  // 1 <= r < capacity
  PoolExecutor* pool = nullptr;
#if defined(CPULP_FAULT_INJECTION)
  mutable std::atomic<std::size_t> job_access_count{0};
#endif
};

class PoolExecutor final : public ExecutorBase {
 public:
  explicit PoolExecutor(const ExecutorConfig& config) noexcept : ExecutorBase(config) {}

  ~PoolExecutor() override {
    const ExecutorState s = state();
    if (s == ExecutorState::kReady) {
      fail_stop(Status{ErrorCode::kPoisoned, 0, "executor destroyed while Ready"});
    }
    if (s == ExecutorState::kPoisoned) {
      fail_stop(Status{ErrorCode::kPoisoned, 0, "executor destroyed while Poisoned"});
    }
    destroy_sync_primitives();
  }

  const char* wait_policy() const noexcept override { return "blocking_condvar_v1"; }
  const char* sync_impl_id() const noexcept override { return "pool_percv_v1"; }

#if defined(CPULP_FAULT_INJECTION)
  pthread_t debug_worker_thread_handle(std::size_t r) const noexcept override {
    if (r == 0 || r > num_workers_ || !slots_ || !slots_[r - 1].thread_created) {
      return pthread_t{};
    }
    return slots_[r - 1].thread;
  }

  std::size_t debug_worker_job_access_count(std::size_t r) const noexcept override {
    if (r == 0 || r > num_workers_ || !slots_) {
      return 0;
    }
    return slots_[r - 1].job_access_count.load(std::memory_order_acquire);
  }

  void debug_reset_worker_job_access_counts() const noexcept override {
    if (!slots_) {
      return;
    }
    for (std::size_t i = 0; i < num_workers_; ++i) {
      slots_[i].job_access_count.store(0, std::memory_order_release);
    }
  }
#endif

 protected:
  Status do_start(const CallerPlacement& placement) noexcept override {
    WorkerAffinityReport& report = mutable_worker_report();
    report = WorkerAffinityReport{};
    report.worker_requested_cpu.fill(-1);
    report.worker_observed_cpu.fill(-1);

    if (const int rc = ::pthread_mutex_init(&mu_, nullptr); rc != 0) {
      return Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.start.mutex_init"};
    }
    mu_inited_ = true;

    if (const int rc = ::pthread_cond_init(&done_cv_, nullptr); rc != 0) {
      destroy_sync_primitives();
      return Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.start.done_cond_init"};
    }
    done_cv_inited_ = true;

    generation_ = 0;
    active_p_ = 0;
    remaining_ = 0;
    shutdown_ = false;
    current_job_ = nullptr;

    num_workers_ = capacity() - 1;
    report.workers = num_workers_;
    if (num_workers_ == 0) {
      return Status{};
    }

    slots_.reset(new (std::nothrow) WorkerSlot[num_workers_]);
    if (!slots_) {
      num_workers_ = 0;
      destroy_sync_primitives();
      return Status{ErrorCode::kAllocationFailed, 0, "pool.start.slots_alloc"};
    }

    for (std::size_t i = 0; i < num_workers_; ++i) {
      const std::size_t r = i + 1;
      slots_[i].worker_index = r;
      slots_[i].pool = this;
      report.worker_requested_cpu[r] = placement.map().cpu[r];
      report.worker_observed_cpu[r] = -1;
      if (const int rc = ::pthread_cond_init(&slots_[i].work_cv, nullptr); rc != 0) {
        destroy_sync_primitives();
        return Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.start.work_cond_init"};
      }
      slots_[i].cv_inited = true;
    }

    for (std::size_t i = 0; i < num_workers_; ++i) {
      const std::size_t r = i + 1;
      WorkerStartRequest req{};
      req.entry = &PoolExecutor::worker_loop;
      req.arg = &slots_[i];
      req.cpu = placement.map().cpu[r];
      req.allowed = &placement.original_allowed();
      req.affinity = config().affinity;
      req.observed_cpu_out = &report.worker_observed_cpu[r];

      const Status st = start_pinned_worker(req, &slots_[i].thread);
      if (!st.ok()) {
        shutdown_and_join_workers(i);
        destroy_sync_primitives();
        return st;
      }
      slots_[i].thread_created = true;
    }

    return Status{};
  }

  Status do_run(const ComputeJob& job, ExecutionInfo* info) noexcept override {
    const std::size_t ap = job.plan->active_p;

    if (const int rc = ::pthread_mutex_lock(&mu_); rc != 0) {
      set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.lock"});
    }

    if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
      if (const int rc = ::pthread_mutex_unlock(&mu_); rc != 0) {
        set_poisoned();
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.unlock_exhausted"});
      }
      return Status{ErrorCode::kGenerationExhausted, 0, "pool.run.generation_exhausted"};
    }

    const std::uint64_t gen = ++generation_;

    if (ap == 1) {
      // Single active participant fast path: do not publish job or wake workers.
      active_p_ = 1;
      current_job_ = nullptr;
      remaining_ = 0;
      if (const int rc = ::pthread_mutex_unlock(&mu_); rc != 0) {
        set_poisoned();
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.unlock_fast"});
      }

      CPULP_TRACE("dispatch");
      CPULP_TRACE("caller_region_begin");
      job.fn(job.ctx, job.plan->regions[0]);
      CPULP_TRACE("caller_region_end");
      CPULP_TRACE("completion");

      if (info != nullptr) {
        info->threads_created = 0;
        info->threads_joined = 0;
        info->generation = gen;
      }
      return Status{};
    }

    current_job_ = &job;
    active_p_ = ap;
    remaining_ = ap - 1;
    for (std::size_t r = 1; r < ap; ++r) {
      if (const int rc = ::pthread_cond_signal(&slots_[r - 1].work_cv); rc != 0) {
        set_poisoned();
        (void)::pthread_mutex_unlock(&mu_);
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.signal_worker"});
      }
    }
    if (const int rc = ::pthread_mutex_unlock(&mu_); rc != 0) {
      set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.unlock_dispatch"});
    }

    CPULP_TRACE("dispatch");
    CPULP_TRACE("caller_region_begin");
    job.fn(job.ctx, job.plan->regions[0]);
    CPULP_TRACE("caller_region_end");

    if (const int rc = ::pthread_mutex_lock(&mu_); rc != 0) {
      set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.lock_wait"});
    }
    while (remaining_ != 0) {
      if (const int rc = ::pthread_cond_wait(&done_cv_, &mu_); rc != 0) {
        set_poisoned();
        (void)::pthread_mutex_unlock(&mu_);
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.wait_done"});
      }
    }
    current_job_ = nullptr;
    active_p_ = 0;
    if (const int rc = ::pthread_mutex_unlock(&mu_); rc != 0) {
      set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.run.unlock_done"});
    }
    CPULP_TRACE("completion");

    if (info != nullptr) {
      info->threads_created = 0;
      info->threads_joined = 0;
      info->generation = gen;
    }
    return Status{};
  }

  Status do_stop() noexcept override {
    shutdown_and_join_workers(num_workers_);
    destroy_sync_primitives();
    return Status{};
  }

 private:
  // The sole accessor where active workers read job.ctx and job.plan (05 §5.1).
  // Must only be called with mu_ held after verifying worker_index < active_p_.
  ComputeJob read_active_job_locked(const WorkerSlot& slot) const noexcept {
#if defined(CPULP_FAULT_INJECTION)
    slot.job_access_count.fetch_add(1, std::memory_order_relaxed);
#else
    (void)slot;
#endif
    return *current_job_;
  }

  static void* worker_loop(void* raw) noexcept {
    auto* slot = static_cast<WorkerSlot*>(raw);
    PoolExecutor* pool = slot->pool;
    const std::size_t r = slot->worker_index;
    std::uint64_t seen_gen = 0;

    if (const int rc = ::pthread_mutex_lock(&pool->mu_); rc != 0) {
      pool->set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.worker.lock"});
    }

    while (true) {
      while (!pool->shutdown_ &&
             (pool->generation_ == seen_gen || r >= pool->active_p_)) {
        if (pool->generation_ != seen_gen && r >= pool->active_p_) {
          // Inactive on this generation: advance seen_gen without touching current_job_.
          seen_gen = pool->generation_;
        }
        if (const int rc = ::pthread_cond_wait(&slot->work_cv, &pool->mu_); rc != 0) {
          pool->set_poisoned();
          (void)::pthread_mutex_unlock(&pool->mu_);
          fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.worker.wait"});
        }
      }

      if (pool->shutdown_) {
        break;
      }

      seen_gen = pool->generation_;
      const ComputeJob local_job = pool->read_active_job_locked(*slot);
      const Region local_region = local_job.plan->regions[r];

      if (const int rc = ::pthread_mutex_unlock(&pool->mu_); rc != 0) {
        pool->set_poisoned();
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.worker.unlock_work"});
      }

      local_job.fn(local_job.ctx, local_region);

      if (const int rc = ::pthread_mutex_lock(&pool->mu_); rc != 0) {
        pool->set_poisoned();
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.worker.relock"});
      }
      --pool->remaining_;
      if (pool->remaining_ == 0) {
        if (const int rc = ::pthread_cond_signal(&pool->done_cv_); rc != 0) {
          pool->set_poisoned();
          (void)::pthread_mutex_unlock(&pool->mu_);
          fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.worker.signal_done"});
        }
      }
    }

    if (const int rc = ::pthread_mutex_unlock(&pool->mu_); rc != 0) {
      pool->set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.worker.unlock_exit"});
    }
    return nullptr;
  }

  void shutdown_and_join_workers(std::size_t count) noexcept {
    if (!mu_inited_) {
      return;
    }
    if (const int rc = ::pthread_mutex_lock(&mu_); rc != 0) {
      set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.stop.lock"});
    }
    shutdown_ = true;
    for (std::size_t i = 0; i < count; ++i) {
      if (slots_[i].cv_inited) {
        if (const int rc = ::pthread_cond_signal(&slots_[i].work_cv); rc != 0) {
          set_poisoned();
          (void)::pthread_mutex_unlock(&mu_);
          fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.stop.signal"});
        }
      }
    }
    if (const int rc = ::pthread_mutex_unlock(&mu_); rc != 0) {
      set_poisoned();
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.stop.unlock"});
    }

    for (std::size_t i = 0; i < count; ++i) {
      if (slots_[i].thread_created) {
        if (const int rc = ::pthread_join(slots_[i].thread, nullptr); rc != 0) {
          set_poisoned();
          fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.stop.join"});
        }
        slots_[i].thread_created = false;
      }
    }
  }

  void destroy_sync_primitives() noexcept {
    if (slots_) {
      for (std::size_t i = 0; i < num_workers_; ++i) {
        if (slots_[i].cv_inited) {
          if (const int rc = ::pthread_cond_destroy(&slots_[i].work_cv); rc != 0) {
            fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.destroy.work_cond"});
          }
          slots_[i].cv_inited = false;
        }
      }
      slots_.reset();
    }
    num_workers_ = 0;
    if (done_cv_inited_) {
      if (const int rc = ::pthread_cond_destroy(&done_cv_); rc != 0) {
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.destroy.done_cond"});
      }
      done_cv_inited_ = false;
    }
    if (mu_inited_) {
      if (const int rc = ::pthread_mutex_destroy(&mu_); rc != 0) {
        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "pool.destroy.mutex"});
      }
      mu_inited_ = false;
    }
  }

  pthread_mutex_t mu_{};
  bool mu_inited_ = false;
  pthread_cond_t done_cv_{};
  bool done_cv_inited_ = false;

  std::unique_ptr<WorkerSlot[]> slots_;
  std::size_t num_workers_ = 0;

  // Protected by mu_:
  std::uint64_t generation_ = 0;
  std::size_t active_p_ = 0;
  std::size_t remaining_ = 0;
  bool shutdown_ = false;
  const ComputeJob* current_job_ = nullptr;
};

}  // namespace

Status create_pool_executor(const ExecutorConfig& config,
                            std::unique_ptr<Executor>* out) noexcept {
  if (out == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, "pool.create.out_null"};
  }
  std::unique_ptr<PoolExecutor> exec(new (std::nothrow) PoolExecutor(config));
  if (!exec) {
    return Status{ErrorCode::kAllocationFailed, 0, "pool.create.alloc"};
  }
  *out = std::move(exec);
  return Status{};
}

}  // namespace cpulp::detail
