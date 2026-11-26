// tests/integration/spawn_test.cpp — E0-I-AFF-02, E0-S-REPEAT-02, E0-S-FAULT-03 (3 cases) (05).
// Primary implementer: A (WP-C2b Spawn/Join); reviewer: C. Moved from executor_test.cpp and
// runtime_stress_test.cpp; IDs, selectors, labels (integration / stress) and required variants
// are unchanged in tests/e0_registry.tsv. Shared cross-executor cases stay with C.
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"

#include "cpulp/affinity.hpp"

#include <memory>
#include <sched.h>
#include <csignal>
#include <cstdlib>
#include <string>
#include <sys/wait.h>

#if defined(CPULP_FAULT_INJECTION)
#include "runtime/executor_impl.hpp"
#include "runtime/fault_injection.hpp"
#endif


CPULP_CASE("E0-I-AFF-02") { CPULP_TEST_NOT_WRITTEN("WP-C2b (implementer A)"); }
CPULP_CASE("E0-S-REPEAT-02") { CPULP_TEST_NOT_WRITTEN("WP-C2b (implementer A)"); }
CPULP_CASE("E0-S-FAULT-03") { CPULP_TEST_NOT_WRITTEN("WP-C2b (implementer A)"); }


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