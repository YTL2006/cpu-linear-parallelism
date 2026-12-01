// tests/integration/spawn_test.cpp — E0-I-AFF-02, E0-S-REPEAT-02, E0-S-FAULT-03 (3 cases) (05).
// Primary implementer: A (WP-C2b Spawn/Join); reviewer: C. Moved from executor_test.cpp and
// runtime_stress_test.cpp; IDs, selectors, labels (integration / stress) and required variants
// are unchanged in tests/e0_registry.tsv. Shared cross-executor cases stay with C.
#include "test_harness.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"

#include "cpulp/affinity.hpp"
#include "guarded_matrix.hpp"
#include "fp64_gemm.hpp"
#include "fp32_tolerance.hpp"
#include "int64_gemm.hpp"
#include "bench/cleanup_guard.hpp"
#include <cstdint>
#include <vector>
#include "runner_placement_fixture.hpp"

#include <memory>
#include <array>
#include <sched.h>
#include <csignal>
#include <cstdlib>
#include <string>
#include <cstring>
#include <sys/wait.h>

#if defined(CPULP_FAULT_INJECTION)
#include "runtime/executor_impl.hpp"
#include "runtime/fault_injection.hpp"
#endif



CPULP_CASE("E0-S-FAULT-03") {
#if !defined(CPULP_FAULT_INJECTION)
    CPULP_TEST_NOT_WRITTEN(
        "E0-S-FAULT-03 requires fault injection"
    );
#else
    using namespace cpulp;

    // Step 1: Save caller affinity and select four allowed CPUs.
    CpuSet original{};

    Status st = get_current_thread_affinity(&original);

    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE && map.size < 4; ++cpu) {
        if(CPU_ISSET(cpu, &original.bits)) {
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < 4) {
        CPULP_TEST_NOT_WRITTEN("requires at least 4 allowed CPUs");
    }

    // Step 2: Use the production partition planner.
    PartitionPlan plan{};

    st = make_plan(
        Shape{8, 3, 6},
        PartitionKind::kM,
        4,
        &plan
    );

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    st = validate_plan(plan);

    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    CPULP_CHECK(plan.requested_p == 4);
    CPULP_CHECK(plan.active_p == 4);

    if(plan.active_p != 4) return;

    // Create the probe before acquiring affinity and starting the
    // executor, so its allocation cannot interrupt executor cleanup.
    test::ProbeJob probe(&plan);

    const ComputeJob job = probe.job();

    st = validate_job(job);

    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    // Step 3: Acquire caller placement and start Spawn.
    CallerPlacement placement{};

    st = placement.acquire(map, 4);

    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    std::unique_ptr<Executor> exec;

    st = make_executor(
        ExecutorConfig{
            ExecutorKind::kSpawn,
            4,
            AffinityPolicy::kPinAndVerify
        },
        &exec
    );

    CPULP_CHECK_OK(st);

    if(!st.ok()) {
        CPULP_CHECK_OK(placement.release());
        return;
    }

    st = exec->start(placement);

    CPULP_CHECK_OK(st);

    if(!st.ok()) {
        CPULP_CHECK_OK(exec->stop());
        CPULP_CHECK_OK(placement.release());
        return;
    }

    CPULP_CHECK(testing::live_worker_threads() == 0);

    // Step 4: Positive control using the production run() API.
    ExecutionInfo info{};

    st = exec->run(job, &info);

    CPULP_CHECK_OK(st);

    if(st.ok()) {
        CPULP_CHECK(probe.all_covered_exactly_once());
        CPULP_CHECK(probe.unmatched_regions() == 0);
        CPULP_CHECK(info.threads_created == 3);
        CPULP_CHECK(info.threads_joined == 3);
        CPULP_CHECK(info.generation == 0);
        CPULP_CHECK(testing::live_worker_threads() == 0);
    }

    // Step 5: Inject failures at every worker startup position.
    if(st.ok()) {
        for(int mode = 0; mode < 2; ++mode) {
            for(int fail_at = 1; fail_at <= 3; ++fail_at) {
                probe.reset();

                testing::FaultPlan fault{};

                const ErrorCode expected =
                    mode == 0
                        ? ErrorCode::kThreadCreateFailed
                        : ErrorCode::kAffinitySetFailed;

                const char* expected_site =
                    mode == 0
                        ? "worker_start.create.injected"
                        : "worker_start.pin.injected";

                if(mode == 0) {
                    fault.fail_thread_create_at = fail_at;
                } else {
                    fault.fail_worker_pin_at = fail_at;
                }

                // Reuse metadata from the previous successful run.
                // A failed run must not retain stale success counters.
                info.generation = 99;

                testing::set_fault_plan(fault);

                const Status run_st = exec->run(job, &info);

                testing::clear_fault_plan();

                // Check the exact injected failure.
                CPULP_EXPECT_CODE(run_st, expected);

                CPULP_CHECK(
                    run_st.site != nullptr &&
                    std::strcmp(run_st.site, expected_site) == 0
                );

                CPULP_CHECK(info.status.code == expected);
                CPULP_CHECK(info.requested_p == 4);
                CPULP_CHECK(info.active_p == 4);
                CPULP_CHECK(info.threads_created == 0);
                CPULP_CHECK(info.threads_joined == 0);
                CPULP_CHECK(info.generation == 0);
                CPULP_CHECK(info.cleanup_status.ok());

                // All started workers must have exited.
                CPULP_CHECK(testing::live_worker_threads() == 0);

                // Neither the caller nor any worker may execute a
                // region when startup fails.
                CPULP_CHECK(probe.unmatched_regions() == 0);

                for(std::size_t r = 0; r < plan.active_p; ++r) {
                    CPULP_CHECK(
                        probe.region(r).executions.load() == 0
                    );
                }

                // Every logical output element must remain untouched.
                for(std::size_t i = 0; i < plan.shape.m; ++i) {
                    for(std::size_t j = 0; j < plan.shape.n; ++j) {
                        CPULP_CHECK(probe.coverage(i, j) == 0);
                    }
                }

                // Check that failure did not change caller affinity.
                CpuSet current{};

                Status affinity_st =
                    get_current_thread_affinity(&current);

                CPULP_CHECK_OK(affinity_st);

                CPULP_CHECK(
                    affinity_st.ok() &&
                    cpu_set_equals_single(current, map.cpu[0])
                );

                // Step 6: Recover using the same executor and job.
                probe.reset();

                const Status retry = exec->run(job, &info);

                CPULP_CHECK_OK(retry);

                if(retry.ok()) {
                    CPULP_CHECK(info.status.ok());
                    CPULP_CHECK(info.cleanup_status.ok());
                    CPULP_CHECK(info.requested_p == 4);
                    CPULP_CHECK(info.active_p == 4);
                    CPULP_CHECK(info.threads_created == 3);
                    CPULP_CHECK(info.threads_joined == 3);
                    CPULP_CHECK(info.generation == 0);

                    CPULP_CHECK(
                        probe.all_covered_exactly_once()
                    );

                    CPULP_CHECK(probe.unmatched_regions() == 0);

                    for(std::size_t r = 0; r < plan.active_p; ++r) {
                        CPULP_CHECK(
                            probe.region(r).executions.load() == 1
                        );

                        CPULP_CHECK(
                            probe.region(r).cpu == map.cpu[r]
                        );
                    }

                    CPULP_CHECK(
                        pthread_equal(
                            probe.region(0).thread,
                            pthread_self()
                        ) != 0
                    );
                }

                CPULP_CHECK(testing::live_worker_threads() == 0);
            }
        }
    }

    // Step 7: Stop before restoring caller affinity.
    testing::clear_fault_plan();

    CPULP_CHECK_OK(exec->stop());

    CPULP_CHECK(testing::live_worker_threads() == 0);

    CpuSet after_stop{};

    st = get_current_thread_affinity(&after_stop);

    CPULP_CHECK_OK(st);

    CPULP_CHECK(
        st.ok() &&
        cpu_set_equals_single(after_stop, map.cpu[0])
    );

    CPULP_CHECK_OK(placement.release());

    CpuSet restored{};

    st = get_current_thread_affinity(&restored);

    CPULP_CHECK_OK(st);

    CPULP_CHECK(
        st.ok() &&
        CPU_EQUAL(&original.bits, &restored.bits)
    );
#endif
}


#if defined(CPULP_FAULT_INJECTION)
static void spawn_destroy_ready_child() {
    using namespace cpulp;

    CpuSet allowed{};

    if(!get_current_thread_affinity(&allowed).ok()) {
        std::_Exit(2);
    }

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if(CPU_ISSET(cpu, &allowed.bits)) {
            map.cpu[0] = cpu;
            map.size = 1;
            break;
        }
    }

    if(map.size != 1) {
        std::_Exit(3);
    }

    CallerPlacement placement{};

    if(!placement.acquire(map, 1).ok()) {
        std::_Exit(4);
    }

    std::unique_ptr<Executor> exec;

    Status st = make_executor(
        ExecutorConfig{
            ExecutorKind::kSpawn,
            1,
            AffinityPolicy::kPinAndVerify
        },
        &exec
    );

    if(!st.ok()) {
        std::_Exit(5);
    }

    if(!exec->start(placement).ok()) {
        std::_Exit(6);
    }

    // Deliberately destroy an executor while Ready.
    exec.reset();

    // Reaching here means the expected fail-stop did not happen.
    std::_Exit(7);

}

CPULP_CASE("SELF-A-SPAWN-DTOR-READY") {
    std::string err;

    const int st = cpulp::test::run_in_child(
        &spawn_destroy_ready_child,
        &err
    );

    CPULP_CHECK(WIFSIGNALED(st));

    if(WIFSIGNALED(st)) {
        CPULP_CHECK(WTERMSIG(st) == SIGABRT);
    }

    CPULP_CHECK(
        err.find("executor destroyed while Ready")
            != std::string::npos
    );
}


CPULP_CASE("SELF-A-SPAWN-P2") {
    using namespace cpulp;

    // Step 1: Find two allowed CPUs.
    CpuSet allowed{};
    CPULP_CHECK_OK(get_current_thread_affinity(&allowed));

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE && map.size < 2; ++cpu) {
        if(CPU_ISSET(cpu, &allowed.bits)) {
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < 2) {
        CPULP_TEST_NOT_WRITTEN("requires at least 2 allowed CPUs");
    }

    // Step 2: Divide a 4x6 output into two regions.
    PartitionPlan plan{};

    plan.shape = Shape{4, 3, 6};
    plan.kind = PartitionKind::kM;
    plan.requested_p = 2;
    plan.active_p = 2;

    plan.regions[0] = {0, 2, 0, 6};
    plan.regions[1] = {2, 4, 0, 6};

    // Step 3: Pin the caller.
    CallerPlacement placement{};

    Status st = placement.acquire(map, 2);
    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    // Step 4: Create and start the Spawn executor.
    std::unique_ptr<Executor> exec;

    st = make_executor(
        ExecutorConfig{ExecutorKind::kSpawn, 2, AffinityPolicy::kPinAndVerify},
        &exec
    );

    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(placement.release());
        return;
    }

    st = exec->start(placement);
    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(exec->stop());
        CPULP_CHECK_OK(placement.release());
        return;
    }

    // Step 5: Execute the test job.
    test::ProbeJob probe(&plan);
    ExecutionInfo info{};

    auto* base = dynamic_cast<detail::ExecutorBase*>(exec.get());

    CPULP_CHECK(base != nullptr);

    if(base != nullptr) {
        st = base->run_prevalidated_for_test(probe.job(), &info);
        CPULP_CHECK_OK(st);

        if(st.ok()) {
            // Both regions must run exactly once.
            CPULP_CHECK(probe.region(0).executions.load() == 1);
            CPULP_CHECK(probe.region(1).executions.load() == 1);

            // Every output element must be covered once.
            CPULP_CHECK(probe.all_covered_exactly_once());
            CPULP_CHECK(probe.unmatched_regions() == 0);

            // Caller and worker must be different threads.
            CPULP_CHECK(
                pthread_equal(probe.region(0).thread,
                              probe.region(1).thread) == 0
            );

            // Verify CPU placement.
            CPULP_CHECK(probe.region(0).cpu == map.cpu[0]);
            CPULP_CHECK(probe.region(1).cpu == map.cpu[1]);

            // Spawn P=2 must create and join one worker.
            CPULP_CHECK(info.threads_created == 1);
            CPULP_CHECK(info.threads_joined == 1);

            const WorkerAffinityReport& report =
                exec->worker_affinity_report();

            CPULP_CHECK(report.workers == 1);
            CPULP_CHECK(report.worker_requested_cpu[1] == map.cpu[1]);
            CPULP_CHECK(report.worker_observed_cpu[1] == map.cpu[1]);
        }
    }

    // Step 6: Stop executor and restore caller affinity.
    CPULP_CHECK_OK(exec->stop());
    CPULP_CHECK_OK(placement.release());

    CPULP_CHECK(testing::live_worker_threads() == 0);
}


CPULP_CASE("SELF-A-SPAWN-FAULT") {
    using namespace cpulp;

    // Step 1: Find four allowed CPUs.
    CpuSet allowed{};
    CPULP_CHECK_OK(get_current_thread_affinity(&allowed));

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE && map.size < 4; ++cpu) {
        if(CPU_ISSET(cpu, &allowed.bits)) {
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < 4) {
        CPULP_TEST_NOT_WRITTEN("requires at least 4 allowed CPUs");
    }

    // Step 2: Divide an 8x6 output into four regions.
    PartitionPlan plan{};

    plan.shape = Shape{8, 3, 6};
    plan.kind = PartitionKind::kM;
    plan.requested_p = 4;
    plan.active_p = 4;

    plan.regions[0] = {0, 2, 0, 6};
    plan.regions[1] = {2, 4, 0, 6};
    plan.regions[2] = {4, 6, 0, 6};
    plan.regions[3] = {6, 8, 0, 6};

    // Step 3: Pin the caller.
    CallerPlacement placement{};

    Status st = placement.acquire(map, 4);
    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    // Step 4: Create and start the Spawn executor.
    std::unique_ptr<Executor> exec;

    st = make_executor(
        ExecutorConfig{ExecutorKind::kSpawn, 4, AffinityPolicy::kPinAndVerify},
        &exec
    );

    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(placement.release());
        return;
    }

    st = exec->start(placement);
    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(exec->stop());
        CPULP_CHECK_OK(placement.release());
        return;
    }


    auto* base = dynamic_cast<detail::ExecutorBase*>(exec.get());

    CPULP_CHECK(base != nullptr);

    if(base != nullptr) {
        // mode 0: fail pthread_create
        // mode 1: fail worker pinning
        for(int mode = 0; mode < 2; ++mode) {
            for(int fail_at = 1; fail_at <= 3; ++fail_at) {
                test::ProbeJob probe(&plan);
                ExecutionInfo info{};

                // Simulate reused execution metadata from a previous run.
                info.threads_created = 3;
                info.threads_joined = 3;
                info.generation = 99;

                testing::FaultPlan fault{};

                if(mode == 0) {
                    fault.fail_thread_create_at = fail_at;
                } else {
                    fault.fail_worker_pin_at = fail_at;
                }

                // Inject the failure.
                testing::set_fault_plan(fault);

                Status run_st = base->run_prevalidated_for_test(
                    probe.job(), &info
                );

                // Clear immediately, regardless of the result.
                testing::clear_fault_plan();

                const ErrorCode expected =
                    (mode == 0)
                        ? ErrorCode::kThreadCreateFailed
                        : ErrorCode::kAffinitySetFailed;

                CPULP_EXPECT_CODE(run_st, expected);
                CPULP_CHECK(info.status.code == expected);
                CPULP_CHECK(info.threads_created == 0);
                CPULP_CHECK(info.threads_joined == 0);
                CPULP_CHECK(info.generation == 0);
                CPULP_CHECK(info.cleanup_status.ok());


                const WorkerAffinityReport& report = exec->worker_affinity_report();

                const std::size_t expected_started =
                    static_cast<std::size_t>(fail_at - 1);

                CPULP_CHECK(report.workers == expected_started);

                CPULP_CHECK(report.worker_requested_cpu[0] == -1);
                CPULP_CHECK(report.worker_observed_cpu[0] == -1);

                for(std::size_t r = 1; r < 4; ++r) {
                    if(r <= expected_started) {
                        CPULP_CHECK(report.worker_requested_cpu[r] == map.cpu[r]);
                        CPULP_CHECK(report.worker_observed_cpu[r] == map.cpu[r]);
                    } else {
                        CPULP_CHECK(report.worker_requested_cpu[r] == -1);
                        CPULP_CHECK(report.worker_observed_cpu[r] == -1);
                    }
                }

                // No worker may remain alive.
                CPULP_CHECK(testing::live_worker_threads() == 0);

                // No region should have executed.
                CPULP_CHECK(probe.unmatched_regions() == 0);

                for(std::size_t r = 0; r < 4; ++r) {
                    CPULP_CHECK(
                        probe.region(r).executions.load() == 0
                    );
                }

                // No output element should have been touched.
                for(std::size_t i = 0; i < 8; ++i) {
                    for(std::size_t j = 0; j < 6; ++j) {
                        CPULP_CHECK(probe.coverage(i, j) == 0);
                    }
                }

                // Recovery: the same executor should run successfully.
                probe.reset();

                ExecutionInfo recovered{};

                Status retry = base->run_prevalidated_for_test(
                    probe.job(), &recovered
                );

                CPULP_CHECK_OK(retry);

                if(retry.ok()) {
                    CPULP_CHECK(probe.all_covered_exactly_once());
                    CPULP_CHECK(probe.unmatched_regions() == 0);
                    CPULP_CHECK(recovered.threads_created == 3);
                    CPULP_CHECK(recovered.threads_joined == 3);
                }

                CPULP_CHECK(testing::live_worker_threads() == 0);
            }
        }
    }
    // Step 6: Stop executor and restore caller affinity.
    CPULP_CHECK_OK(exec->stop());
    CPULP_CHECK_OK(placement.release());

    CPULP_CHECK(testing::live_worker_threads() == 0);
}


CPULP_CASE("SELF-A-SPAWN-REPEAT") {
    using namespace cpulp;

    // Step 1: Find four allowed CPUs.
    CpuSet allowed{};
    CPULP_CHECK_OK(get_current_thread_affinity(&allowed));

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE && map.size < 4; ++cpu) {
        if(CPU_ISSET(cpu, &allowed.bits)) {
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < 4) {
        CPULP_TEST_NOT_WRITTEN("requires at least 4 allowed CPUs");
    }

    // P=4: Divide the output into four regions.
    PartitionPlan plan4{};

    plan4.shape = Shape{8, 3, 6};
    plan4.kind = PartitionKind::kM;
    plan4.requested_p = 4;
    plan4.active_p = 4;

    plan4.regions[0] = {0, 2, 0, 6};
    plan4.regions[1] = {2, 4, 0, 6};
    plan4.regions[2] = {4, 6, 0, 6};
    plan4.regions[3] = {6, 8, 0, 6};

    // P=1: The caller processes the entire output.
    PartitionPlan plan1{};

    plan1.shape = Shape{8, 3, 6};
    plan1.kind = PartitionKind::kM;
    plan1.requested_p = 1;
    plan1.active_p = 1;

    plan1.regions[0] = {0, 8, 0, 6};

    // Step 3: Pin the caller.
    CallerPlacement placement{};

    Status st = placement.acquire(map, 4);
    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    // Step 4: Create and start the Spawn executor.
    std::unique_ptr<Executor> exec;

    st = make_executor(
        ExecutorConfig{ExecutorKind::kSpawn, 4, AffinityPolicy::kPinAndVerify},
        &exec
    );

    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(placement.release());
        return;
    }

    st = exec->start(placement);
    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(exec->stop());
        CPULP_CHECK_OK(placement.release());
        return;
    }

    // Step 5: Repeatedly execute P=1 and P=4 jobs.
    auto* base = dynamic_cast<detail::ExecutorBase*>(exec.get());

    CPULP_CHECK(base != nullptr);

    if(base != nullptr) {
        for(int i = 0; i < 100; ++i) {
            const bool single = (i % 2 == 0);
            const PartitionPlan* plan = single ? &plan1 : &plan4;

            test::ProbeJob probe(plan);
            ExecutionInfo info{};

            Status run_st = base->run_prevalidated_for_test(
                probe.job(), &info
            );

            CPULP_CHECK_OK(run_st);

            if(!run_st.ok()) {
                break;
            }

            // Every output element must be computed exactly once.
            CPULP_CHECK(probe.all_covered_exactly_once());
            CPULP_CHECK(probe.unmatched_regions() == 0);

            const std::size_t expected_workers = single ? 0u : 3u;

            // Check execution metadata.
            CPULP_CHECK(info.requested_p == plan->requested_p);
            CPULP_CHECK(info.active_p == plan->active_p);
            CPULP_CHECK(info.threads_created == expected_workers);
            CPULP_CHECK(info.threads_joined == expected_workers);
            CPULP_CHECK(info.generation == 0);

            // Caller must execute region 0.
            CPULP_CHECK(probe.region(0).executions.load() == 1);
            CPULP_CHECK(probe.region(0).cpu == map.cpu[0]);

            CPULP_CHECK(
                pthread_equal(probe.region(0).thread, pthread_self()) != 0
            );

            // Verify that every active region ran.
            for(std::size_t r = 1; r < plan->active_p; ++r) {
                CPULP_CHECK(probe.region(r).executions.load() == 1);
                CPULP_CHECK(probe.region(r).cpu == map.cpu[r]);

                CPULP_CHECK(
                    pthread_equal(
                        probe.region(0).thread,
                        probe.region(r).thread
                    ) == 0
                );
            }

            // Verify that worker metadata belongs to this run.
            const WorkerAffinityReport& report =
                exec->worker_affinity_report();

            CPULP_CHECK(report.workers == expected_workers);

            for(std::size_t r = 1; r < plan->active_p; ++r) {
                CPULP_CHECK(report.worker_requested_cpu[r] == map.cpu[r]);
                CPULP_CHECK(report.worker_observed_cpu[r] == map.cpu[r]);
            }

            // All spawned workers must have been joined.
            CPULP_CHECK(testing::live_worker_threads() == 0);
        }
    }

    // Step 6: Stop executor and restore caller affinity.
    CPULP_CHECK_OK(exec->stop());
    CPULP_CHECK_OK(placement.release());

    CPULP_CHECK(testing::live_worker_threads() == 0);
}



CPULP_CASE("SELF-A-SPAWN-P4") {
    using namespace cpulp;

    // Step 1: Find four allowed CPUs.
    CpuSet allowed{};
    CPULP_CHECK_OK(get_current_thread_affinity(&allowed));

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE && map.size < 4; ++cpu) {
        if(CPU_ISSET(cpu, &allowed.bits)) {
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < 4) {
        CPULP_TEST_NOT_WRITTEN("requires at least 4 allowed CPUs");
    }

    // Step 2: Divide an 8x6 output into four regions.
    PartitionPlan plan{};

    plan.shape = Shape{8, 3, 6};
    plan.kind = PartitionKind::kM;
    plan.requested_p = 4;
    plan.active_p = 4;

    plan.regions[0] = {0, 2, 0, 6};
    plan.regions[1] = {2, 4, 0, 6};
    plan.regions[2] = {4, 6, 0, 6};
    plan.regions[3] = {6, 8, 0, 6};

    // Step 3: Pin the caller.
    CallerPlacement placement{};

    Status st = placement.acquire(map, 4);
    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    // Step 4: Create and start the Spawn executor.
    std::unique_ptr<Executor> exec;

    st = make_executor(
        ExecutorConfig{ExecutorKind::kSpawn, 4, AffinityPolicy::kPinAndVerify},
        &exec
    );

    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(placement.release());
        return;
    }

    st = exec->start(placement);
    CPULP_CHECK_OK(st);
    if(!st.ok()) {
        CPULP_CHECK_OK(exec->stop());
        CPULP_CHECK_OK(placement.release());
        return;
    }

    // Step 5: Execute the test job.
    test::ProbeJob probe(&plan);
    ExecutionInfo info{};

    auto* base = dynamic_cast<detail::ExecutorBase*>(exec.get());

    CPULP_CHECK(base != nullptr);

    if(base != nullptr) {
        st = base->run_prevalidated_for_test(probe.job(), &info);
        CPULP_CHECK_OK(st);

        if(st.ok()) {
            // Every output element must be covered exactly once.
            CPULP_CHECK(probe.all_covered_exactly_once());
            CPULP_CHECK(probe.unmatched_regions() == 0);

            // Verify each region.
            for(std::size_t r = 0; r < 4; ++r) {
                CPULP_CHECK(probe.region(r).executions.load() == 1);
                CPULP_CHECK(probe.region(r).cpu == map.cpu[r]);
            }

            // All participants must execute on different threads.
            for(std::size_t r = 1; r < 4; ++r) {
                for(std::size_t j = 0; j < r; ++j) {
                    CPULP_CHECK(
                        pthread_equal(
                            probe.region(r).thread,
                            probe.region(j).thread
                        ) == 0
                    );
                }
            }

            // Verify execution information.
            CPULP_CHECK(info.requested_p == 4);
            CPULP_CHECK(info.active_p == 4);
            CPULP_CHECK(info.threads_created == 3);
            CPULP_CHECK(info.threads_joined == 3);
            CPULP_CHECK(info.generation == 0);

            const WorkerAffinityReport& report =
                exec->worker_affinity_report();

            CPULP_CHECK(report.workers == 3);

            for(std::size_t r = 1; r < 4; ++r) {
                CPULP_CHECK(report.worker_requested_cpu[r] == map.cpu[r]);
                CPULP_CHECK(report.worker_observed_cpu[r] == map.cpu[r]);
            }
        }
    }
    // Step 6: Stop executor and restore caller affinity.
    CPULP_CHECK_OK(exec->stop());
    CPULP_CHECK_OK(placement.release());

    CPULP_CHECK(testing::live_worker_threads() == 0);
}

#endif

namespace {

void run_spawn_probe_regression(std::size_t capacity,
                                std::size_t runs) {
    using namespace cpulp;

    // Step 1: Save the original caller affinity.
    CpuSet original{};

    Status st = get_current_thread_affinity(&original);

    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    CpuMap map{};

    for(int cpu = 0; cpu < CPU_SETSIZE && map.size < capacity; ++cpu) {
        if(CPU_ISSET(cpu, &original.bits)) {
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < capacity) {
        CPULP_TEST_NOT_WRITTEN(
            "insufficient allowed CPUs for Spawn regression"
        );
    }

    // Step 2: Prepare different plans and probe buffers.
    // Allocate everything before starting the executor.
    struct Fixture {
        PartitionPlan plan{};
        std::unique_ptr<test::ProbeJob> probe;
    };

    // Two partition kinds * 8 participant counts
    // plus one degenerate M=1 fixture.
    std::array<Fixture, 17> fixtures{};

    CPULP_CHECK(capacity >= 1 && capacity <= 8);
    if(capacity < 1 || capacity > 8) return;

    std::size_t count = 0;

    for(PartitionKind kind : {
        PartitionKind::kM,
        PartitionKind::kN
    }) {
        for(std::size_t p = 1; p <= capacity; ++p) {
            Fixture& f = fixtures[count++];

            const Shape shape{
                9 + p,
                3 + p % 3,
                19 - p
            };

            st = make_plan(shape, kind, p, &f.plan);

            CPULP_REQUIRE_IMPLEMENTED(st);
            CPULP_CHECK_OK(st);
            if(!st.ok()) return;

            st = validate_plan(f.plan);

            CPULP_CHECK_OK(st);
            if(!st.ok()) return;

            CPULP_CHECK(f.plan.requested_p == p);
            CPULP_CHECK(f.plan.active_p == p);

            f.probe = std::make_unique<test::ProbeJob>(
                &f.plan
            );
        }
    }

    // Degenerate M partition: capacity > active_p.
    {
        Fixture& f = fixtures[count++];

        st = make_plan(
            Shape{1, 7, 19},
            PartitionKind::kM,
            capacity,
            &f.plan
        );

        CPULP_CHECK_OK(st);
        if(!st.ok()) return;

        st = validate_plan(f.plan);

        CPULP_CHECK_OK(st);
        if(!st.ok()) return;

        CPULP_CHECK(f.plan.requested_p == capacity);
        CPULP_CHECK(f.plan.active_p == 1);

        f.probe = std::make_unique<test::ProbeJob>(
            &f.plan
        );
    }

    CPULP_CHECK(count == 2 * capacity + 1);

    // Step 3: Acquire caller placement.
    CallerPlacement placement{};

    st = placement.acquire(map, capacity);

    CPULP_CHECK_OK(st);
    if(!st.ok()) return;

    // Step 4: Create and start exactly one Spawn executor.
    std::unique_ptr<Executor> exec;

    st = make_executor(
        ExecutorConfig{
            ExecutorKind::kSpawn,
            capacity,
            AffinityPolicy::kPinAndVerify
        },
        &exec
    );

    CPULP_CHECK_OK(st);

    if(!st.ok()) {
        CPULP_CHECK_OK(placement.release());
        return;
    }

    st = exec->start(placement);

    CPULP_CHECK_OK(st);

    if(!st.ok()) {
        CPULP_CHECK_OK(exec->stop());
        CPULP_CHECK_OK(placement.release());
        return;
    }

    // Reuse ExecutionInfo to detect stale metadata.
    ExecutionInfo info{};

    std::size_t completed = 0;

    // Step 5: Repeatedly execute different jobs.
    for(std::size_t i = 0; i < runs; ++i) {
        Fixture& f = fixtures[i % count];

        const std::size_t ap = f.plan.active_p;

        f.probe->reset();

        st = exec->run(f.probe->job(), &info);

        CPULP_CHECK_OK(st);
        if(!st.ok()) break;

        ++completed;

        // Check execution metadata.
        CPULP_CHECK(info.status.ok());
        CPULP_CHECK(info.cleanup_status.ok());

        CPULP_CHECK(
            info.requested_p == f.plan.requested_p
        );

        CPULP_CHECK(info.active_p == ap);
        CPULP_CHECK(info.threads_created == ap - 1);
        CPULP_CHECK(info.threads_joined == ap - 1);
        CPULP_CHECK(info.generation == 0);

        // Check every logical output element.
        CPULP_CHECK(
            f.probe->all_covered_exactly_once()
        );

        CPULP_CHECK(
            f.probe->unmatched_regions() == 0
        );

        // Verify actual region execution.
        for(std::size_t r = 0; r < ap; ++r) {
            CPULP_CHECK(
                f.probe->region(r).executions.load() == 1
            );

            CPULP_CHECK(
                f.probe->region(r).cpu == map.cpu[r]
            );
        }

        // Region 0 must execute on the caller.
        CPULP_CHECK(
            pthread_equal(
                f.probe->region(0).thread,
                pthread_self()
            ) != 0
        );

        // Inactive participants must not execute.
        for(std::size_t r = ap; r < capacity; ++r) {
            CPULP_CHECK(
                f.probe->region(r).executions.load() == 0
            );
        }

        // Check the actual affinity readback report.
        const WorkerAffinityReport& report =
            exec->worker_affinity_report();

        CPULP_CHECK(report.workers == ap - 1);

        CPULP_CHECK(
            report.worker_requested_cpu[0] == -1
        );

        CPULP_CHECK(
            report.worker_observed_cpu[0] == -1
        );

        for(std::size_t r = 1; r < ap; ++r) {
            CPULP_CHECK(
                report.worker_requested_cpu[r] == map.cpu[r]
            );

            CPULP_CHECK(
                report.worker_observed_cpu[r] == map.cpu[r]
            );
        }

        // No stale affinity report from a previous run.
        for(std::size_t r = ap; r < kMaxParticipants; ++r) {
            CPULP_CHECK(
                report.worker_requested_cpu[r] == -1
            );

            CPULP_CHECK(
                report.worker_observed_cpu[r] == -1
            );
        }

#if defined(CPULP_FAULT_INJECTION)
        CPULP_CHECK(
            testing::live_worker_threads() == 0
        );
#endif

        // Caller must remain pinned throughout all runs.
        CpuSet current{};

        const Status affinity_st =
            get_current_thread_affinity(&current);

        CPULP_CHECK_OK(affinity_st);

        CPULP_CHECK(
            affinity_st.ok() &&
            cpu_set_equals_single(current, map.cpu[0])
        );
    }

    CPULP_CHECK(completed == runs);

    // Step 6: Stop and restore affinity.
    CPULP_CHECK_OK(exec->stop());

#if defined(CPULP_FAULT_INJECTION)
    CPULP_CHECK(
        testing::live_worker_threads() == 0
    );
#endif

    CpuSet after_stop{};

    st = get_current_thread_affinity(&after_stop);

    CPULP_CHECK_OK(st);

    CPULP_CHECK(
        st.ok() &&
        cpu_set_equals_single(after_stop, map.cpu[0])
    );

    CPULP_CHECK_OK(placement.release());

    CpuSet restored{};

    st = get_current_thread_affinity(&restored);

    CPULP_CHECK_OK(st);

    CPULP_CHECK(
        st.ok() &&
        CPU_EQUAL(&original.bits, &restored.bits)
    );
}

}  // namespace

CPULP_CASE("SELF-A-SPAWN-AFF-PUBLIC") {
    run_spawn_probe_regression(4, 36);
}

CPULP_CASE("SELF-A-SPAWN-REPEAT-PUBLIC") {
    run_spawn_probe_regression(8, 1000);
}

CPULP_CASE("E0-I-AFF-02") {
    // Actual region execution and per-run worker
    // affinity readback across different active_p.
    run_spawn_probe_regression(4, 36);

    // Runner captures each Spawn report and writes
    // the placement evidence to JSONL.
    cpulp::test::verify_runner_placement();
}

namespace {

using namespace cpulp;

// ============================================================
// Mixed-job fixture
// ============================================================

struct MixedFixture {
    Shape shape;
    PartitionPlan plan{};

    test::GuardedMatrix<float> x;
    test::GuardedMatrix<float> w;
    test::GuardedMatrix<float> y;

    test::GuardedMatrix<std::int8_t> xq;
    test::GuardedMatrix<std::int8_t> wq;
    test::GuardedMatrix<std::int32_t> acc;

    std::vector<double> ref_fp64;
    std::vector<double> ref_abs;
    std::vector<std::int64_t> ref_i64;

    std::unique_ptr<test::ProbeJob> probe;

    explicit MixedFixture(const Shape& s)
        : shape(s),
          x(s.m, s.k, s.k+3, 999.0f),
          w(s.k, s.n, s.n+5, 888.0f),
          y(s.m, s.n, s.n+7, 777.0f),
          xq(s.m, s.k, s.k+3, std::int8_t{-128}),
          wq(s.k, s.n, s.n+5, std::int8_t{-128}),
          acc(s.m, s.n, s.n+7, std::int32_t{0x12345678}),
          ref_fp64(s.m*s.n),
          ref_abs(s.m*s.n),
          ref_i64(s.m*s.n) {}
};

bool repeat_checked(Status st) {
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);
    return st.ok();
}

template<typename T>
std::vector<unsigned char> repeat_snapshot(
    const MatrixView<const T>& v
) {
    std::vector<unsigned char> bytes(
        v.rows*v.ld*sizeof(T)
    );

    std::memcpy(
        bytes.data(),
        v.data,
        bytes.size()
    );

    return bytes;
}

template<typename T>
void repeat_check_unchanged(
    const MatrixView<const T>& v,
    const std::vector<unsigned char>& before
) {
    const std::size_t bytes =
        v.rows*v.ld*sizeof(T);

    CPULP_CHECK(before.size() == bytes);

    if(before.size() != bytes) return;

    CPULP_CHECK(
        std::memcmp(
            v.data,
            before.data(),
            bytes
        ) == 0
    );
}

// ============================================================
// FP32 input preparation
// ============================================================

void fill_mixed_fp32(
    MixedFixture& f,
    std::size_t iteration
) {
    const Shape& s = f.shape;

    for(std::size_t i = 0; i < s.m; i++){
        for(std::size_t k = 0; k < s.k; k++){
            const int value =
                static_cast<int>(
                    (i*13 + k*7 + iteration) % 17
                ) - 8;

            f.x.at(i, k) =
                static_cast<float>(value)*0.125f;
        }
    }

    for(std::size_t k = 0; k < s.k; k++){
        for(std::size_t j = 0; j < s.n; j++){
            const int value =
                static_cast<int>(
                    (k*11 + j*5 + iteration) % 19
                ) - 9;

            f.w.at(k, j) =
                static_cast<float>(value)*0.0625f;
        }
    }

    // Version stamp: force Y[0][0] to identify
    // this particular iteration exactly.
    for(std::size_t k = 0; k < s.k; k++){
        f.x.at(0, k) = 0.0f;
    }

    f.x.at(0, 0) =
        static_cast<float>(iteration+1);

    f.w.at(0, 0) = 1.0f;

    // Raw kernel accumulates into Y.
    // The caller must clear logical Y first.
    for(std::size_t i = 0; i < s.m; i++){
        for(std::size_t j = 0; j < s.n; j++){
            f.y.at(i, j) = 0.0f;
        }
    }
}

// ============================================================
// INT8 input preparation
// ============================================================

void fill_mixed_i8(
    MixedFixture& f,
    std::size_t iteration
) {
    const Shape& s = f.shape;

    for(std::size_t i = 0; i < s.m; i++){
        for(std::size_t k = 0; k < s.k; k++){
            const int value =
                static_cast<int>(
                    (i*13 + k*7 + iteration) % 31
                ) - 15;

            f.xq.at(i, k) =
                static_cast<std::int8_t>(value);
        }
    }

    for(std::size_t k = 0; k < s.k; k++){
        for(std::size_t j = 0; j < s.n; j++){
            const int value =
                static_cast<int>(
                    (k*11 + j*5 + iteration) % 29
                ) - 14;

            f.wq.at(k, j) =
                static_cast<std::int8_t>(value);
        }
    }

    // Version stamp uses two valid symmetric
    // INT8 elements. No logical element is -128.
    for(std::size_t k = 0; k < s.k; k++){
        f.xq.at(0, k) = 0;
    }

    const std::size_t low =
        iteration % 127 + 1;

    const std::size_t high =
        iteration / 127 + 1;

    f.xq.at(0, 0) =
        static_cast<std::int8_t>(low);

    f.xq.at(0, 1) =
        static_cast<std::int8_t>(high);

    f.wq.at(0, 0) = 1;
    f.wq.at(1, 0) = 127;

    // Expected acc[0][0] = iteration + 128.
    for(std::size_t i = 0; i < s.m; i++){
        for(std::size_t j = 0; j < s.n; j++){
            f.acc.at(i, j) = 0;
        }
    }
}

// ============================================================
// ProbeJob execution
// ============================================================

bool run_mixed_probe(
    Executor& exec,
    MixedFixture& f,
    const CpuMap& map,
    ExecutionInfo& info
) {
    f.probe->reset();

    if(!repeat_checked(
        exec.run(f.probe->job(), &info)
    )) return false;

    CPULP_CHECK(
        f.probe->all_covered_exactly_once()
    );

    CPULP_CHECK(
        f.probe->unmatched_regions() == 0
    );

    for(std::size_t r = 0;
        r < f.plan.active_p; r++){

        CPULP_CHECK(
            f.probe->region(r).executions.load() == 1
        );

        CPULP_CHECK(
            f.probe->region(r).cpu == map.cpu[r]
        );
    }

    CPULP_CHECK(
        pthread_equal(
            f.probe->region(0).thread,
            pthread_self()
        ) != 0
    );

    for(std::size_t r = f.plan.active_p;
        r < exec.capacity(); r++){

        CPULP_CHECK(
            f.probe->region(r).executions.load() == 0
        );
    }

    return true;
}

// ============================================================
// FP32 execution with independent FP64 oracle
// ============================================================

bool run_mixed_fp32(
    Executor& exec,
    MixedFixture& f,
    std::size_t iteration,
    ExecutionInfo& info
) {
    fill_mixed_fp32(f, iteration);

    const auto before_x =
        repeat_snapshot(f.x.cview());

    const auto before_w =
        repeat_snapshot(f.w.cview());

    const Shape& s = f.shape;

    if(!repeat_checked(
        reference::fp64_gemm_reference(
            f.x.cview(),
            f.w.cview(),
            f.ref_fp64.data(),
            f.ref_abs.data(),
            s.n
        )
    )) return false;

    Fp32RegionArgs args{
        f.x.cview(),
        f.w.cview(),
        f.y.view()
    };

    const ComputeJob job =
        make_fp32_job(&args, &f.plan);

    if(!repeat_checked(
        exec.run(job, &info)
    )) return false;

    reference::ToleranceReport report{};

    if(!repeat_checked(
        reference::check_fp32_result(
            f.y.cview(),
            f.ref_fp64.data(),
            f.ref_abs.data(),
            s.n,
            s.k,
            true,
            &report
        )
    )) return false;

    CPULP_CHECK(report.checked == s.m*s.n);
    CPULP_CHECK(report.non_finite == 0);
    CPULP_CHECK(report.gamma_violations == 0);
    CPULP_CHECK(report.fixed_violations == 0);

    // Direct stale-output detector.
    CPULP_CHECK(
        f.y.at(0, 0) ==
        static_cast<float>(iteration+1)
    );

    repeat_check_unchanged(
        f.x.cview(), before_x
    );

    repeat_check_unchanged(
        f.w.cview(), before_w
    );

    CPULP_CHECK(f.x.intact());
    CPULP_CHECK(f.w.intact());
    CPULP_CHECK(f.y.intact());

    return true;
}

// ============================================================
// INT8 execution with independent INT64 oracle
// ============================================================

bool run_mixed_i8(
    Executor& exec,
    MixedFixture& f,
    std::size_t iteration,
    ExecutionInfo& info
) {
    fill_mixed_i8(f, iteration);

    const auto before_xq =
        repeat_snapshot(f.xq.cview());

    const auto before_wq =
        repeat_snapshot(f.wq.cview());

    const Shape& s = f.shape;

    if(!repeat_checked(
        reference::int64_gemm_reference(
            f.xq.cview(),
            f.wq.cview(),
            f.ref_i64.data(),
            s.n
        )
    )) return false;

    I8RegionArgs args{
        f.xq.cview(),
        f.wq.cview(),
        f.acc.view()
    };

    const ComputeJob job =
        make_i8_job(&args, &f.plan);

    if(!repeat_checked(
        exec.run(job, &info)
    )) return false;

    // Exact INT32 accumulator vs INT64 oracle.
    for(std::size_t i = 0; i < s.m; i++){
        for(std::size_t j = 0; j < s.n; j++){

            CPULP_CHECK(
                static_cast<std::int64_t>(
                    f.acc.at(i, j)
                ) == f.ref_i64[i*s.n+j]
            );
        }
    }

    // Direct stale-output detector.
    CPULP_CHECK(
        f.acc.at(0, 0) ==
        static_cast<std::int32_t>(iteration+128)
    );

    repeat_check_unchanged(
        f.xq.cview(), before_xq
    );

    repeat_check_unchanged(
        f.wq.cview(), before_wq
    );

    CPULP_CHECK(f.xq.intact());
    CPULP_CHECK(f.wq.intact());
    CPULP_CHECK(f.acc.intact());

    return true;
}

// ============================================================
// Shared execution / placement checks
// ============================================================

void check_mixed_execution(
    Executor& exec,
    const PartitionPlan& plan,
    const CpuMap& map,
    const ExecutionInfo& info
) {
    const std::size_t ap = plan.active_p;

    CPULP_CHECK(info.status.ok());
    CPULP_CHECK(info.cleanup_status.ok());

    CPULP_CHECK(
        info.requested_p == plan.requested_p
    );

    CPULP_CHECK(info.active_p == ap);

    CPULP_CHECK(
        info.threads_created == ap-1
    );

    CPULP_CHECK(
        info.threads_joined == ap-1
    );

    CPULP_CHECK(info.generation == 0);

    const WorkerAffinityReport& report =
        exec.worker_affinity_report();

    CPULP_CHECK(report.workers == ap-1);

    CPULP_CHECK(
        report.worker_requested_cpu[0] == -1
    );

    CPULP_CHECK(
        report.worker_observed_cpu[0] == -1
    );

    for(std::size_t r = 1; r < ap; r++){
        CPULP_CHECK(
            report.worker_requested_cpu[r] ==
            map.cpu[r]
        );

        CPULP_CHECK(
            report.worker_observed_cpu[r] ==
            map.cpu[r]
        );
    }

    // Previous jobs may have had more participants.
    // Their affinity metadata must not leak.
    for(std::size_t r = ap;
        r < kMaxParticipants; r++){

        CPULP_CHECK(
            report.worker_requested_cpu[r] == -1
        );

        CPULP_CHECK(
            report.worker_observed_cpu[r] == -1
        );
    }

#if defined(CPULP_FAULT_INJECTION)
    CPULP_CHECK(
        testing::live_worker_threads() == 0
    );
#endif

    CpuSet current{};

    const Status st =
        get_current_thread_affinity(&current);

    CPULP_CHECK_OK(st);

    CPULP_CHECK(
        st.ok() &&
        cpu_set_equals_single(
            current, map.cpu[0]
        )
    );
}

// ============================================================
// One executor, 1,000 mixed jobs
// ============================================================

void run_spawn_mixed_regression(bool include_fp32) {
    constexpr std::size_t capacity = 8;
    constexpr std::size_t runs = 1000;

    const std::size_t kinds =
        include_fp32 ? 3 : 2;

    CpuSet original{};

    if(!repeat_checked(
        get_current_thread_affinity(&original)
    )) return;

    CpuMap map{};

    for(int cpu = 0;
        cpu < CPU_SETSIZE && map.size < capacity;
        cpu++){

        if(CPU_ISSET(cpu, &original.bits)){
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < capacity){
        CPULP_TEST_NOT_WRITTEN(
            "mixed Spawn regression requires "
            "at least 8 allowed CPUs"
        );
    }

    // Two independent shapes and output buffers.
    using Buffers =
        std::array<std::unique_ptr<MixedFixture>, 2>;

    auto buffers = std::make_unique<Buffers>();

    (*buffers)[0] =
        std::make_unique<MixedFixture>(
            Shape{9, 13, 17}
        );

    (*buffers)[1] =
        std::make_unique<MixedFixture>(
            Shape{11, 7, 19}
        );

    // Initialize plans before constructing ProbeJob.
    // The plan's address remains stable.
    for(auto& ptr : *buffers){
        MixedFixture& f = *ptr;

        if(!repeat_checked(
            make_plan(
                f.shape,
                PartitionKind::kM,
                1,
                &f.plan
            )
        )) return;

        f.probe =
            std::make_unique<test::ProbeJob>(
                &f.plan
            );
    }

    // Preflight the FP32 factory before acquiring
    // placement or starting the executor.
    // Before B3 is implemented, the formal case
    // correctly reports NOT_RUN here.
    if(include_fp32){
        MixedFixture& f = *(*buffers)[0];

        Fp32RegionArgs args{
            f.x.cview(),
            f.w.cview(),
            f.y.view()
        };

        const ComputeJob job =
            make_fp32_job(&args, &f.plan);

        if(!repeat_checked(
            validate_job(job)
        )) return;
    }

    CallerPlacement placement{};
    std::unique_ptr<Executor> exec;

    bench::CleanupGuard<Buffers> cleanup{
        placement,
        exec,
        buffers
    };

    if(!repeat_checked(
        placement.acquire(map, capacity)
    )) return;

    if(!repeat_checked(
        make_executor(
            ExecutorConfig{
                ExecutorKind::kSpawn,
                capacity,
                AffinityPolicy::kPinAndVerify
            },
            &exec
        )
    )) return;

    if(!repeat_checked(
        exec->start(placement)
    )) return;

    // Deliberately reuse ExecutionInfo across jobs.
    ExecutionInfo info{};

    std::size_t completed = 0;

    // dtype index:
    // 0 = ProbeJob
    // 1 = FP32
    // 2 = INT8
    std::array<std::size_t, 3> dtype_count{};
    std::array<std::size_t, 2> buffer_count{};
    std::array<std::size_t, 8> active_count{};

    // Verify that each included dtype covers both
    // partition kinds and every active P.
    bool coverage[3][2][capacity]{};

    bool buffer_coverage[3][2]{};

    for(std::size_t i = 0; i < runs; i++){

        const std::size_t kind_index =
            i % kinds;

        const std::size_t group =
            i / kinds;

        const std::size_t cycle =
            group / capacity;

        const std::size_t dtype =
            include_fp32
                ? kind_index
                : (kind_index == 0 ? 0 : 2);

        const std::size_t p =
            1 + (group+kind_index) % capacity;

        const std::size_t partition_index =
            (group+kind_index+cycle) % 2;

        const PartitionKind partition =
            partition_index == 0
                ? PartitionKind::kM
                : PartitionKind::kN;

        const std::size_t slot =
            (group+kind_index+cycle/2) % 2;

        MixedFixture& f = *(*buffers)[slot];

        if(!repeat_checked(
            make_plan(
                f.shape,
                partition,
                p,
                &f.plan
            )
        )) return;

        if(!repeat_checked(
            validate_plan(f.plan)
        )) return;

        CPULP_CHECK(f.plan.requested_p == p);
        CPULP_CHECK(f.plan.active_p == p);

        bool ok = false;

        if(dtype == 0){
            ok = run_mixed_probe(
                *exec, f, map, info
            );
        } else if(dtype == 1){
            ok = run_mixed_fp32(
                *exec, f, i, info
            );
        } else {
            ok = run_mixed_i8(
                *exec, f, i, info
            );
        }

        if(!ok){
            test::note(
                "mixed job failed at iteration=" +
                std::to_string(i)
            );

            return;
        }

        check_mixed_execution(
            *exec,
            f.plan,
            map,
            info
        );

        ++completed;
        ++dtype_count[dtype];
        ++buffer_count[slot];
        ++active_count[p-1];

        coverage[dtype][partition_index][p-1] =
            true;

        buffer_coverage[dtype][slot] = true;
    }

    CPULP_CHECK(completed == runs);

    // Check actual coverage, not just loop bounds.
    for(std::size_t dtype = 0; dtype < 3; dtype++){

        if(dtype == 1 && !include_fp32){
            CPULP_CHECK(dtype_count[dtype] == 0);
            continue;
        }

        CPULP_CHECK(dtype_count[dtype] > 0);

        for(std::size_t part = 0; part < 2; part++){
            for(std::size_t p = 0;
                p < capacity; p++){

                CPULP_CHECK(
                    coverage[dtype][part][p]
                );
            }
        }

        for(std::size_t slot = 0; slot < 2; slot++){
            CPULP_CHECK(
                buffer_coverage[dtype][slot]
            );
        }
    }

    for(std::size_t p = 0; p < capacity; p++){
        CPULP_CHECK(active_count[p] > 0);
    }

    CPULP_CHECK(buffer_count[0] > 0);
    CPULP_CHECK(buffer_count[1] > 0);

    CPULP_CHECK(
        dtype_count[0] +
        dtype_count[1] +
        dtype_count[2] == runs
    );

    test::note(
        "mixed jobs completed=" +
        std::to_string(completed) +
        " probe=" +
        std::to_string(dtype_count[0]) +
        " fp32=" +
        std::to_string(dtype_count[1]) +
        " i8=" +
        std::to_string(dtype_count[2])
    );

    test::note(
        "buffer0=" +
        std::to_string(buffer_count[0]) +
        " buffer1=" +
        std::to_string(buffer_count[1])
    );

    // Verify both fixtures, including any buffer
    // that was inactive during the final job.
    for(const auto& ptr : *buffers){
        CPULP_CHECK(ptr->x.intact());
        CPULP_CHECK(ptr->w.intact());
        CPULP_CHECK(ptr->y.intact());
        CPULP_CHECK(ptr->xq.intact());
        CPULP_CHECK(ptr->wq.intact());
        CPULP_CHECK(ptr->acc.intact());
    }

    // Stop before releasing any fixture.
    if(!repeat_checked(exec->stop())) return;

    CpuSet after_stop{};

    if(!repeat_checked(
        get_current_thread_affinity(&after_stop)
    )) return;

    CPULP_CHECK(
        cpu_set_equals_single(
            after_stop, map.cpu[0]
        )
    );

    CPULP_CHECK_OK(cleanup.finish());

    CPULP_CHECK(exec == nullptr);
    CPULP_CHECK(buffers == nullptr);

#if defined(CPULP_FAULT_INJECTION)
    CPULP_CHECK(
        testing::live_worker_threads() == 0
    );
#endif

    CpuSet restored{};

    if(!repeat_checked(
        get_current_thread_affinity(&restored)
    )) return;

    CPULP_CHECK(
        CPU_EQUAL(
            &original.bits,
            &restored.bits
        )
    );
}

} // namespace

// ============================================================
// Mixed Spawn acceptance cases
// ============================================================

CPULP_CASE("SELF-A-SPAWN-MIXED-I8") {
    run_spawn_mixed_regression(false);
}

CPULP_CASE("E0-S-REPEAT-02") {
    run_spawn_mixed_regression(true);
}
