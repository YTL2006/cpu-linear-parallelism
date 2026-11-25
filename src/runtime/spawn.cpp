#include "runtime/executor_impl.hpp"
#include "core/trace.hpp"
#include "runtime/worker_start.hpp"

#include <array>
#include <new>
#include <utility>

namespace cpulp::detail {

class SpawnExecutor final : public ExecutorBase {
 public:
    explicit SpawnExecutor(const ExecutorConfig& config) noexcept
        : ExecutorBase(config) {}

    ~SpawnExecutor() override {
        const ExecutorState s = state();

        if(s == ExecutorState::kReady) {
            fail_stop(Status{
                ErrorCode::kPoisoned,
                0,
                "executor destroyed while Ready"
            });
        }

        if(s == ExecutorState::kPoisoned) {
            fail_stop(Status{
                ErrorCode::kPoisoned,
                0,
                "executor destroyed while Poisoned"
            });
        }
    }

    const char* wait_policy() const noexcept override {
        return "spawn_start_barrier_v1+join";
    }

    const char* sync_impl_id() const noexcept override {
        return "none";
    }

 protected:
    Status do_start(const CallerPlacement& placement) noexcept override {
        cpu_map_ = placement.map();
        allowed_ = placement.original_allowed();

        WorkerAffinityReport& report = mutable_worker_report();
        report = WorkerAffinityReport{};
        report.worker_requested_cpu.fill(-1);
        report.worker_observed_cpu.fill(-1);

        int rc = pthread_mutex_init(&gate_mu_, nullptr);
        if(rc != 0) {
            return Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.start.mutex_init"};
        }

        rc = pthread_cond_init(&gate_cv_, nullptr);
        if(rc != 0) {
            const int cleanup_rc = pthread_mutex_destroy(&gate_mu_);
            if(cleanup_rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, cleanup_rc,
                                "spawn.start.mutex_destroy"});
            }

            return Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.start.cond_init"};
        }

        gate_ready_ = true;
        gate_open_ = false;
        gate_abort_ = false;

        return Status{};
    }

    Status do_run(const ComputeJob& job, ExecutionInfo* info) noexcept override {
        const std::size_t ap = job.plan->active_p;

        WorkerAffinityReport& report = mutable_worker_report();
        report.workers = 0;
        report.worker_requested_cpu.fill(-1);
        report.worker_observed_cpu.fill(-1);

        if(ap == 1) {
            CPULP_TRACE("dispatch");

            CPULP_TRACE("caller_region_begin");
            job.fn(job.ctx, job.plan->regions[0]);
            CPULP_TRACE("caller_region_end");

            CPULP_TRACE("completion");

            if(info != nullptr) {
                info->threads_created = 0;
                info->threads_joined = 0;
                info->generation = 0;
            }

            return Status{};
        }

        if(ap >= 2) {
            int rc = pthread_mutex_lock(&gate_mu_);
            if(rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.run.reset_lock"});
            }

            gate_open_ = false;
            gate_abort_ = false;

            rc = pthread_mutex_unlock(&gate_mu_);
            if(rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.run.reset_unlock"});
            }

            std::array<WorkerArgs, kMaxParticipants> args{};
            std::array<pthread_t, kMaxParticipants> threads{};

            std::size_t created = 0;

            for(std::size_t r = 1; r < ap; ++r) {
                args[r] = WorkerArgs{this, &job, r};

                WorkerStartRequest req{};
                req.entry = &SpawnExecutor::worker_entry;
                req.arg = &args[r];
                req.cpu = cpu_map_.cpu[r];
                req.allowed = &allowed_;
                req.affinity = config().affinity;
                req.observed_cpu_out = &report.worker_observed_cpu[r];

                Status st = start_pinned_worker(req, &threads[r]);

                if(!st.ok()) {
                    rc = pthread_mutex_lock(&gate_mu_);
                    if(rc != 0) {
                        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc,
                                        "spawn.run.abort_lock"});
                    }

                    gate_abort_ = true;

                    rc = pthread_cond_broadcast(&gate_cv_);
                    if(rc != 0) {
                        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc,
                                        "spawn.run.abort_broadcast"});
                    }

                    rc = pthread_mutex_unlock(&gate_mu_);
                    if(rc != 0) {
                        fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc,
                                        "spawn.run.abort_unlock"});
                    }

                    for(std::size_t j = 1; j <= created; ++j) {
                        rc = pthread_join(threads[j], nullptr);
                        if(rc != 0) {
                            fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc,
                                            "spawn.run.abort_join"});
                        }
                    }

                    // Thread counts are reported for successful runs.
                    // Failed startup may include threads joined by the helper.
                    if(info != nullptr) {
                        info->threads_created = 0;
                        info->threads_joined = 0;
                        info->generation = 0;
                    }

                    return st;
                }

                report.worker_requested_cpu[r] = cpu_map_.cpu[r];

                ++created;
                report.workers = created;
            }

            CPULP_TRACE("dispatch");

            rc = pthread_mutex_lock(&gate_mu_);
            if(rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.run.lock"});
            }

            gate_open_ = true;

            rc = pthread_cond_broadcast(&gate_cv_);
            if(rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.run.broadcast"});
            }

            rc = pthread_mutex_unlock(&gate_mu_);
            if(rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.run.unlock"});
            }

            CPULP_TRACE("caller_region_begin");
            job.fn(job.ctx, job.plan->regions[0]);
            CPULP_TRACE("caller_region_end");

            for(std::size_t r = 1; r < ap; ++r) {
                rc = pthread_join(threads[r], nullptr);

                if(rc != 0) {
                    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc,
                                    "spawn.run.join"});
                }
            }

            CPULP_TRACE("completion");

            if(info != nullptr) {
                info->threads_created = created;
                info->threads_joined = created;
                info->generation = 0;
            }

            return Status{};
        }

        return Status{
            ErrorCode::kInvalidPlan,
            0,
            "spawn.run.invalid_active_p"
        };
    }

    Status do_stop() noexcept override {
        if(!gate_ready_) {
            return Status{};
        }

        int rc = pthread_cond_destroy(&gate_cv_);
        if(rc != 0) {
            return Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.stop.cond_destroy"};
        }

        rc = pthread_mutex_destroy(&gate_mu_);
        if(rc != 0) {
            return Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.stop.mutex_destroy"};
        }

        gate_ready_ = false;
        return Status{};
    }
 private:
    CpuMap cpu_map_{};
    CpuSet allowed_{};

    struct WorkerArgs {
        SpawnExecutor* exec = nullptr;
        const ComputeJob* job = nullptr;
        std::size_t r = 0;
    };

    pthread_mutex_t gate_mu_{};
    pthread_cond_t gate_cv_{};

    bool gate_open_ = false;
    bool gate_abort_ = false;
    bool gate_ready_ = false;

    static void* worker_entry(void* raw) noexcept {
        WorkerArgs* args = static_cast<WorkerArgs*>(raw);
        SpawnExecutor* exec = args->exec;

        int rc = pthread_mutex_lock(&exec->gate_mu_);
        if(rc != 0) {
            fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.worker.lock"});
        }

        while(!exec->gate_open_ && !exec->gate_abort_) {
            rc = pthread_cond_wait(&exec->gate_cv_, &exec->gate_mu_);
            if(rc != 0) {
                fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.worker.wait"});
            }
        }

        const bool aborted = exec->gate_abort_;

        rc = pthread_mutex_unlock(&exec->gate_mu_);
        if(rc != 0) {
            fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "spawn.worker.unlock"});
        }

        if(!aborted) {
            args->job->fn(args->job->ctx, args->job->plan->regions[args->r]);
        }

        return nullptr;
    }
};

Status create_spawn_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept {
    if(out == nullptr) {
        return Status{ErrorCode::kInvalidArgument, 0, "spawn.create.out_null"};
    }

    std::unique_ptr<SpawnExecutor> exec(
        new (std::nothrow) SpawnExecutor(config)
    );

    if(!exec) {
        return Status{ErrorCode::kAllocationFailed, 0, "spawn.create.alloc"};
    }

    *out = std::move(exec);
    return Status{};
}

}  // namespace cpulp::detail
