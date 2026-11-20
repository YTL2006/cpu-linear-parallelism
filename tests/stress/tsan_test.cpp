// tests/stress/tsan_test.cpp — E0-S-TSAN-01 (05). Owner: C (WP-C4).
#include "test_harness.hpp"

#include <pthread.h>
#include <sched.h>

#include <memory>
#include <vector>

#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"
#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
#endif

namespace {

using cpulp::AffinityPolicy;
using cpulp::CallerPlacement;
using cpulp::CpuMap;
using cpulp::CpuSet;
using cpulp::ErrorCode;
using cpulp::ExecutionInfo;
using cpulp::Executor;
using cpulp::ExecutorConfig;
using cpulp::ExecutorKind;
using cpulp::PartitionKind;
using cpulp::PartitionPlan;
using cpulp::Status;
using cpulp::test::ProbeJob;

struct PlacementGuard {
  CallerPlacement* placement = nullptr;
  ~PlacementGuard() {
    if (placement != nullptr && placement->acquired()) {
      (void)placement->release();
    }
  }
};

struct ExecutorGuard {
  std::unique_ptr<Executor>* exec = nullptr;
  ~ExecutorGuard() {
    if (exec != nullptr && *exec) {
      (void)(*exec)->stop();
      exec->reset();
    }
  }
};

std::vector<int> collect_allowed_cpus(const CpuSet& set) {
  std::vector<int> cpus;
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) != 0) {
      cpus.push_back(c);
    }
  }
  return cpus;
}

CpuMap make_cpu_map_prefix(const std::vector<int>& allowed, std::size_t count) {
  CpuMap map{};
  map.size = count;
  for (std::size_t i = 0; i < count; ++i) {
    map.cpu[i] = allowed[i];
  }
  return map;
}

}  // namespace

CPULP_CASE("E0-S-TSAN-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() < 2) {
    CPULP_TEST_NOT_WRITTEN("E0-S-TSAN-01 requires >= 2 allowed CPUs");
  }
  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  // 1. Tiny-job REPEAT + COVER-04 across active_p = 1..cap.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
    CPULP_CHECK_OK(pool->start(placement));

    std::uint64_t prev_gen = 0;
    for (int iter = 0; iter < 200; ++iter) {
      const std::size_t target_ap = static_cast<std::size_t>((iter % cap) + 1);
      PartitionPlan plan{};
      Status st = cpulp::make_plan(cpulp::Shape{2, 2, target_ap}, PartitionKind::kN, cap, &plan);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

#if defined(CPULP_FAULT_INJECTION)
      cpulp::testing::reset_worker_job_access_counts(*pool);
#endif
      ProbeJob probe(&plan);
      ExecutionInfo info{};
      st = pool->run(probe.job(), &info);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_CHECK(info.generation > prev_gen);
      prev_gen = info.generation;
      CPULP_CHECK(probe.all_covered_exactly_once());
#if defined(CPULP_FAULT_INJECTION)
      for (std::size_t r = plan.active_p; r < cap; ++r) {
        CPULP_CHECK(cpulp::testing::worker_job_access_count(*pool, r) == 0);
      }
#endif
    }

    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK_OK(placement.release());
  }

  // 2. SHUT-01: 20 fresh start/stop/destroy cycles.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));
    for (int iter = 0; iter < 20; ++iter) {
      std::unique_ptr<Executor> pool;
      ExecutorGuard eguard{&pool};
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
      CPULP_CHECK_OK(pool->start(placement));
      CPULP_CHECK_OK(pool->stop());
      pool.reset();
#if defined(CPULP_FAULT_INJECTION)
      CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
#endif
    }
    CPULP_CHECK_OK(placement.release());
  }

  // 3. FAULT-01: partial start cleanup under TSan.
#if defined(CPULP_FAULT_INJECTION)
  for (std::size_t k = 1; k < cap; ++k) {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));

    cpulp::testing::set_fault_plan({static_cast<int>(k), -1, false, false});
    CPULP_EXPECT_CODE(pool->start(placement), ErrorCode::kThreadCreateFailed);
    cpulp::testing::clear_fault_plan();

    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK_OK(placement.release());
  }
#endif
}
