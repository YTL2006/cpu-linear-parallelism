// tests/integration/executor_test.cpp — E0-I-COVER-01 .. E0-I-AFF-04 except E0-I-AFF-02 (8 cases) (05).
// Owner: C (WP-C2a/C2b/C3/C4). E0-I-AFF-02 lives in spawn_test.cpp (WP-C2b, A).
#include "test_harness.hpp"

#include <pthread.h>
#include <sched.h>

#include <array>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"
#if defined(CPULP_FAULT_INJECTION)
#include "core/fault_bridge.hpp"
#include "runtime/fault_injection.hpp"
#include "runtime/fault_injection_internal.hpp"
#endif

namespace {

using cpulp::AffinityPolicy;
using cpulp::CallerPlacement;
using cpulp::ComputeJob;
using cpulp::CpuMap;
using cpulp::CpuSet;
using cpulp::ErrorCode;
using cpulp::ExecutionInfo;
using cpulp::Executor;
using cpulp::ExecutorConfig;
using cpulp::ExecutorKind;
using cpulp::PartitionKind;
using cpulp::PartitionPlan;
using cpulp::Shape;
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

#if defined(CPULP_FAULT_INJECTION)
struct FaultPlanGuard {
  ~FaultPlanGuard() { cpulp::testing::clear_fault_plan(); }
};
#endif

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

std::vector<std::size_t> candidate_p_values(ExecutorKind kind, std::size_t max_cpus) {
  if (kind == ExecutorKind::kDirect) {
    return {1};
  }
  std::vector<std::size_t> out;
  for (std::size_t p : {std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{4}, std::size_t{8}}) {
    if (p <= max_cpus) {
      out.push_back(p);
    }
  }
  return out;
}

const std::array<ExecutorKind, 3> kAllExecutors = {
    ExecutorKind::kDirect,
    ExecutorKind::kSpawn,
    ExecutorKind::kPool,
};

Status create_and_start(ExecutorKind kind, std::size_t capacity, const CallerPlacement& placement,
                        std::unique_ptr<Executor>* out) {
  ExecutorConfig cfg{};
  cfg.kind = kind;
  cfg.capacity = capacity;
  cfg.affinity = AffinityPolicy::kPinAndVerify;
  Status st = cpulp::make_executor(cfg, out);
  CPULP_REQUIRE_IMPLEMENTED(st);
  if (!st.ok()) {
    return st;
  }
  st = (*out)->start(placement);
  CPULP_REQUIRE_IMPLEMENTED(st);
  return st;
}

}  // namespace

CPULP_CASE("E0-I-COVER-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  struct CaseSpec {
    Shape shape;
    PartitionKind part;
    std::size_t p;
  };

  for (ExecutorKind kind : kAllExecutors) {
    for (std::size_t cap : candidate_p_values(kind, allowed.size())) {
      const CpuMap map = make_cpu_map_prefix(allowed, cap);
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

      std::vector<CaseSpec> specs;
      if (kind == ExecutorKind::kDirect) {
        specs.push_back({Shape{7, 5, 11}, PartitionKind::kNone, 1});
        specs.push_back({Shape{1, 3, 1}, PartitionKind::kNone, 1});
      } else {
        specs.push_back({Shape{7, 5, 11}, PartitionKind::kM, cap});
        specs.push_back({Shape{7, 5, 11}, PartitionKind::kN, cap});
        if (cap >= 2) {
          specs.push_back({Shape{2, 3, 7}, PartitionKind::kM, cap});  // requested_p may exceed M
          specs.push_back({Shape{7, 3, 2}, PartitionKind::kN, cap});  // requested_p may exceed N
        }
      }

      for (const CaseSpec& cs : specs) {
        PartitionPlan plan{};
        Status st = cpulp::make_plan(cs.shape, cs.part, cs.p, &plan);
        CPULP_REQUIRE_IMPLEMENTED(st);
        CPULP_CHECK_OK(st);

        ProbeJob probe(&plan);
        ExecutionInfo info{};
        st = exec->run(probe.job(), &info);
        CPULP_REQUIRE_IMPLEMENTED(st);
        CPULP_CHECK_OK(st);

        const std::size_t expected_active =
            cs.part == PartitionKind::kNone
                ? 1
                : (cs.part == PartitionKind::kM ? std::min(cs.p, cs.shape.m)
                                                : std::min(cs.p, cs.shape.n));
        CPULP_CHECK(info.requested_p == cs.p);
        CPULP_CHECK(info.active_p == expected_active);
        CPULP_CHECK(probe.all_covered_exactly_once());
        CPULP_CHECK(probe.unmatched_regions() == 0);
      }

      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
    }
  }
}

CPULP_CASE("E0-I-COVER-02") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  const pthread_t owner_tid = ::pthread_self();

  for (ExecutorKind kind : kAllExecutors) {
    for (std::size_t cap : candidate_p_values(kind, allowed.size())) {
      const CpuMap map = make_cpu_map_prefix(allowed, cap);
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

      const PartitionKind pkind =
          kind == ExecutorKind::kDirect ? PartitionKind::kNone : PartitionKind::kN;
      PartitionPlan plan{};
      Status st = cpulp::make_plan(Shape{5, 3, 17}, pkind, cap, &plan);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      ProbeJob probe(&plan);
      ExecutionInfo info{};
      st = exec->run(probe.job(), &info);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      CPULP_CHECK(probe.region(0).executions.load() == 1);
      CPULP_CHECK(::pthread_equal(probe.region(0).thread, owner_tid) != 0);
      for (std::size_t r = 1; r < plan.active_p; ++r) {
        CPULP_CHECK(probe.region(r).executions.load() == 1);
        CPULP_CHECK(::pthread_equal(probe.region(r).thread, owner_tid) == 0);
      }

      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
    }
  }
}

CPULP_CASE("E0-I-COVER-03") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    for (std::size_t cap : candidate_p_values(kind, allowed.size())) {
      const CpuMap map = make_cpu_map_prefix(allowed, cap);
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

      const PartitionKind pkind =
          kind == ExecutorKind::kDirect ? PartitionKind::kNone : PartitionKind::kM;
      PartitionPlan plan{};
      Status st = cpulp::make_plan(Shape{19, 7, 13}, pkind, cap, &plan);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      ProbeJob probe(&plan);
      ExecutionInfo info{};
      st = exec->run(probe.job(), &info);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      // Immediately after run() returns, all elements and active regions must be complete.
      CPULP_CHECK(probe.all_covered_exactly_once());
      for (std::size_t r = 0; r < plan.active_p; ++r) {
        CPULP_CHECK(probe.region(r).executions.load(std::memory_order_acquire) == 1);
      }

      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
    }
  }
}

CPULP_CASE("E0-I-COVER-04") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    for (std::size_t cap : candidate_p_values(kind, allowed.size())) {
      const CpuMap map = make_cpu_map_prefix(allowed, cap);
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

      std::vector<std::size_t> active_targets;
      active_targets.push_back(1);
      if (cap >= 2) active_targets.push_back(2);
      if (cap >= 3) active_targets.push_back(cap - 1);
      if (cap >= 2) active_targets.push_back(cap);

      for (std::size_t target_ap : active_targets) {
        const PartitionKind pkind =
            kind == ExecutorKind::kDirect ? PartitionKind::kNone : PartitionKind::kN;
        PartitionPlan plan{};
        Status st = cpulp::make_plan(Shape{4, 3, target_ap}, pkind, cap, &plan);
        CPULP_REQUIRE_IMPLEMENTED(st);
        CPULP_CHECK_OK(st);
        CPULP_CHECK(plan.active_p == (kind == ExecutorKind::kDirect ? 1 : target_ap));

#if defined(CPULP_FAULT_INJECTION)
        cpulp::testing::reset_worker_job_access_counts(*exec);
#endif
        ProbeJob probe(&plan);
        ExecutionInfo info{};
        st = exec->run(probe.job(), &info);
        CPULP_REQUIRE_IMPLEMENTED(st);
        CPULP_CHECK_OK(st);

        CPULP_CHECK(probe.all_covered_exactly_once());
        for (std::size_t r = 0; r < plan.active_p; ++r) {
          CPULP_CHECK(probe.region(r).executions.load() == 1);
          CPULP_CHECK(probe.region(r).cpu == map.cpu[r]);
          for (std::size_t q = r + 1; q < plan.active_p; ++q) {
            CPULP_CHECK(::pthread_equal(probe.region(r).thread, probe.region(q).thread) == 0);
          }
#if defined(CPULP_FAULT_INJECTION)
          if (kind == ExecutorKind::kPool && r >= 1) {
            const pthread_t h = cpulp::testing::worker_thread_handle(*exec, r);
            CPULP_CHECK(::pthread_equal(probe.region(r).thread, h) != 0);
          }
#endif
        }
        if (kind == ExecutorKind::kPool) {
          for (std::size_t r = plan.active_p; r < cap; ++r) {
            CPULP_CHECK(probe.region(r).executions.load() == 0);
#if defined(CPULP_FAULT_INJECTION)
            CPULP_CHECK(cpulp::testing::worker_job_access_count(*exec, r) == 0);
#endif
          }
        }
      }

      // Pool: verify 100 consecutive jobs use the exact same worker thread handle per region.
      if (kind == ExecutorKind::kPool && cap >= 2) {
        PartitionPlan plan{};
        Status st = cpulp::make_plan(Shape{4, 3, cap}, PartitionKind::kN, cap, &plan);
        CPULP_REQUIRE_IMPLEMENTED(st);
        CPULP_CHECK_OK(st);

        std::array<pthread_t, cpulp::kMaxParticipants> first_threads{};
        ProbeJob probe(&plan);
        for (int iter = 0; iter < 100; ++iter) {
          probe.reset();
          ExecutionInfo info{};
          st = exec->run(probe.job(), &info);
          CPULP_REQUIRE_IMPLEMENTED(st);
          CPULP_CHECK_OK(st);
          CPULP_CHECK(probe.all_covered_exactly_once());
          for (std::size_t r = 1; r < cap; ++r) {
            const pthread_t tid = probe.region(r).thread;
            CPULP_CHECK(probe.region(r).cpu == map.cpu[r]);
            if (iter == 0) {
              first_threads[r] = tid;
            } else {
              CPULP_CHECK(::pthread_equal(tid, first_threads[r]) != 0);
            }
#if defined(CPULP_FAULT_INJECTION)
            CPULP_CHECK(::pthread_equal(tid, cpulp::testing::worker_thread_handle(*exec, r)) != 0);
#endif
          }
        }
      }

      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
    }
  }
}

CPULP_CASE("E0-I-M1-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  for (ExecutorKind kind : {ExecutorKind::kSpawn, ExecutorKind::kPool}) {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> exec;
    ExecutorGuard eguard{&exec};
    CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

    PartitionPlan plan{};
    Status st = cpulp::make_plan(Shape{1, 8, 16}, PartitionKind::kM, cap, &plan);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);
    CPULP_CHECK(plan.requested_p == cap);
    CPULP_CHECK(plan.active_p == 1);

#if defined(CPULP_FAULT_INJECTION)
    cpulp::testing::reset_worker_job_access_counts(*exec);
#endif

    ProbeJob probe(&plan);
    ExecutionInfo info{};
    st = exec->run(probe.job(), &info);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    CPULP_CHECK(info.requested_p == cap);
    CPULP_CHECK(info.active_p == 1);
    CPULP_CHECK(info.threads_created == 0);
    CPULP_CHECK(info.threads_joined == 0);
    CPULP_CHECK(probe.all_covered_exactly_once());
    CPULP_CHECK(probe.region(0).executions.load() == 1);
    CPULP_CHECK(::pthread_equal(probe.region(0).thread, ::pthread_self()) != 0);
    for (std::size_t r = 1; r < cap; ++r) {
      CPULP_CHECK(probe.region(r).executions.load() == 0);
#if defined(CPULP_FAULT_INJECTION)
      CPULP_CHECK(cpulp::testing::worker_job_access_count(*exec, r) == 0);
#endif
    }

    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("E0-I-AFF-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    for (std::size_t cap : candidate_p_values(kind, allowed.size())) {
      const CpuMap map = make_cpu_map_prefix(allowed, cap);
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));
      CPULP_CHECK(placement.caller_observed_cpu() == map.cpu[0]);

      CpuSet caller_readback{};
      CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&caller_readback));
      CPULP_CHECK(cpulp::cpu_set_equals_single(caller_readback, map.cpu[0]));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

      if (kind == ExecutorKind::kPool) {
        const auto& rep = exec->worker_affinity_report();
        CPULP_CHECK(rep.workers == cap - 1);
        for (std::size_t r = 1; r < cap; ++r) {
          CPULP_CHECK(rep.worker_requested_cpu[r] == map.cpu[r]);
          CPULP_CHECK(rep.worker_observed_cpu[r] == map.cpu[r]);
        }
      }

      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
    }
  }
}

CPULP_CASE("E0-I-AFF-03") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    for (std::size_t cap : candidate_p_values(kind, allowed.size())) {
      const CpuMap map = make_cpu_map_prefix(allowed, cap);
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

      CPULP_CHECK_OK(exec->stop());
      // After stop(), caller must STILL be pinned to cpu[0] until placement.release().
      CpuSet after_stop{};
      CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after_stop));
      CPULP_CHECK(cpulp::cpu_set_equals_single(after_stop, map.cpu[0]));

      CPULP_CHECK_OK(placement.release());
      CpuSet after_release{};
      CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after_release));
      CPULP_CHECK(CPU_EQUAL(&after_release.bits, &orig.bits) != 0);
    }
  }
}

CPULP_CASE("E0-I-AFF-04") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  // Non-injected failure path across all executors: start() fails on map too short,
  // then stop() -> release() cleanly restores caller's original affinity mask.
  for (ExecutorKind kind : {ExecutorKind::kSpawn, ExecutorKind::kPool}) {
    if (allowed.size() < 2) continue;
    const CpuMap short_map = make_cpu_map_prefix(allowed, 1);
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(short_map, 1));

    std::unique_ptr<Executor> exec;
    ExecutorGuard eguard{&exec};
    Status st = cpulp::make_executor(
        ExecutorConfig{kind, 2, AffinityPolicy::kPinAndVerify}, &exec);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    st = exec->start(placement);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_EXPECT_CODE(st, ErrorCode::kAffinityInvalidMap);

    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());

    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }

  // Run failure path: run() rejected -> stop() -> release() restores caller mask.
  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap = kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(2, allowed.size());
    const CpuMap map = make_cpu_map_prefix(allowed, cap);
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> exec;
    ExecutorGuard eguard{&exec};
    CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

    ExecutionInfo info{};
    const Status bad_run = exec->run(ComputeJob{}, &info);
    CPULP_REQUIRE_IMPLEMENTED(bad_run);
    CPULP_EXPECT_CODE(bad_run, ErrorCode::kInvalidArgument);

    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());

    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }

#if defined(CPULP_FAULT_INJECTION)
  // Injected Pool thread create / pin failures + injected caller restore failure (must not be silent).
  if (allowed.size() >= 2) {
    FaultPlanGuard fguard;
    const CpuMap map = make_cpu_map_prefix(allowed, 2);

    cpulp::testing::set_fault_plan({1, -1, false, false});
    {
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, 2));
      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{ExecutorKind::kPool, 2, AffinityPolicy::kPinAndVerify}, &exec));
      CPULP_EXPECT_CODE(exec->start(placement), ErrorCode::kThreadCreateFailed);
      CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
      CpuSet restored{};
      CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
      CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
    }

    cpulp::testing::set_fault_plan({-1, 1, false, false});
    {
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, 2));
      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{ExecutorKind::kPool, 2, AffinityPolicy::kPinAndVerify}, &exec));
      CPULP_EXPECT_CODE(exec->start(placement), ErrorCode::kAffinitySetFailed);
      CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_CHECK_OK(placement.release());
      CpuSet restored{};
      CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
      CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
    }

    cpulp::testing::set_fault_plan({-1, -1, true, false});
    {
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, 1));
      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(ExecutorKind::kDirect, 1, placement, &exec));
      CPULP_CHECK_OK(exec->stop());
      exec.reset();
      CPULP_EXPECT_CODE(placement.release(), ErrorCode::kAffinityRestoreFailed);
      CPULP_CHECK(placement.acquired());
      // One-shot fault consumed; subsequent cleanup restores original mask.
      CPULP_CHECK_OK(placement.release());
      CpuSet restored{};
      CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
      CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
    }
  }
#endif
}

CPULP_CASE("SELF-C-FAULT-BRIDGE-01") {
#if !defined(CPULP_FAULT_INJECTION)
  CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON");
#else
  FaultPlanGuard fguard;
  cpulp::testing::clear_fault_plan();
  CPULP_CHECK(!cpulp::detail::aligned_alloc_fault_enabled());
  CPULP_CHECK(!cpulp::detail::should_fail_aligned_alloc());

  cpulp::testing::FaultPlan plan{};
  plan.fail_aligned_alloc = true;
  cpulp::testing::set_fault_plan(plan);
  CPULP_CHECK(cpulp::detail::aligned_alloc_fault_enabled());
  CPULP_CHECK(cpulp::detail::should_fail_aligned_alloc());

  cpulp::testing::clear_fault_plan();
  CPULP_CHECK(!cpulp::detail::aligned_alloc_fault_enabled());
  CPULP_CHECK(!cpulp::detail::should_fail_aligned_alloc());
#endif
}
