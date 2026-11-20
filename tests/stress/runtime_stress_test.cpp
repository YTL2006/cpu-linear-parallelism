// tests/stress/runtime_stress_test.cpp — E0-S-REPEAT-01 .. E0-S-BUSY-02 except E0-S-REPEAT-02 and
// E0-S-FAULT-03 (16 cases) (05). Owner: C (WP-C4).
#include "test_harness.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/wait.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <unistd.h>
#include <vector>

#include "bench/inputs.hpp"
#include "bench/scopes.hpp"
#include "bench/validation.hpp"
#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "cpulp/linear_operator.hpp"
#include "cpulp/matrix.hpp"
#include "deterministic_rng.hpp"
#include "probe_job.hpp"
#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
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
using cpulp::Matrix;
using cpulp::OperatorCallInfo;
using cpulp::PartitionKind;
using cpulp::PartitionPlan;
using cpulp::Shape;
using cpulp::Status;
using cpulp::W8A8PreparedWeights;
using cpulp::W8A8Workspace;
using cpulp::test::DeterministicRng;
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

int find_disallowed_cpu(const CpuSet& set) {
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) == 0) {
      return c;
    }
  }
  return -1;
}

CpuMap make_cpu_map_prefix(const std::vector<int>& allowed, std::size_t count) {
  CpuMap map{};
  map.size = count;
  for (std::size_t i = 0; i < count; ++i) {
    map.cpu[i] = allowed[i];
  }
  return map;
}

Status create_and_start(ExecutorKind kind, std::size_t capacity, const CallerPlacement& placement,
                        std::unique_ptr<Executor>* out) {
  ExecutorConfig cfg{};
  cfg.kind = kind;
  cfg.capacity = capacity;
  cfg.affinity = AffinityPolicy::kPinAndVerify;
  Status st = cpulp::make_executor(cfg, out);
  CPULP_REQUIRE_IMPLEMENTED(st);
  if (!st.ok()) return st;
  st = (*out)->start(placement);
  CPULP_REQUIRE_IMPLEMENTED(st);
  return st;
}

const std::array<ExecutorKind, 3> kAllExecutors = {
    ExecutorKind::kDirect,
    ExecutorKind::kSpawn,
    ExecutorKind::kPool,
};

struct ReentryContext {
  Executor* exec = nullptr;
  ComputeJob job{};
  Status inner_status{};
};

void reentry_callback(void* raw) {
  auto* ctx = static_cast<ReentryContext*>(raw);
  ExecutionInfo inner_info{};
  ctx->inner_status = ctx->exec->run(ctx->job, &inner_info);
}

struct BusyNonOwnerState {
  Executor* exec = nullptr;
  ComputeJob job{};
  pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
  bool in_region0 = false;
  bool non_owner_done = false;
  Status run_result{};
  Status stop_result{};
};

void* busy_non_owner_thread(void* raw) {
  auto* st = static_cast<BusyNonOwnerState*>(raw);
  ::pthread_mutex_lock(&st->mu);
  while (!st->in_region0) {
    ::pthread_cond_wait(&st->cv, &st->mu);
  }
  ::pthread_mutex_unlock(&st->mu);

  ExecutionInfo info{};
  st->run_result = st->exec->run(st->job, &info);
  st->stop_result = st->exec->stop();

  ::pthread_mutex_lock(&st->mu);
  st->non_owner_done = true;
  ::pthread_cond_signal(&st->cv);
  ::pthread_mutex_unlock(&st->mu);
  return nullptr;
}

void busy_region0_callback(void* raw) {
  auto* st = static_cast<BusyNonOwnerState*>(raw);
  ::pthread_mutex_lock(&st->mu);
  st->in_region0 = true;
  ::pthread_cond_signal(&st->cv);
  while (!st->non_owner_done) {
    ::pthread_cond_wait(&st->cv, &st->mu);
  }
  ::pthread_mutex_unlock(&st->mu);
}

struct NonOwnerIdleCallArgs {
  Executor* exec = nullptr;
  ComputeJob job{};
  Status run_status{};
  Status stop_status{};
};

void* non_owner_idle_call(void* raw) {
  auto* a = static_cast<NonOwnerIdleCallArgs*>(raw);
  ExecutionInfo info{};
  a->run_status = a->exec->run(a->job, &info);
  a->stop_status = a->exec->stop();
  return nullptr;
}

void child_destroy_ready_pool_owner() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) std::_Exit(2);
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.empty()) std::_Exit(3);
  const std::size_t cap = std::min<std::size_t>(2, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  CallerPlacement placement;
  if (!placement.acquire(map, cap).ok()) std::_Exit(4);
  {
    std::unique_ptr<Executor> exec;
    if (!cpulp::make_executor(ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify},
                              &exec)
             .ok()) {
      std::_Exit(5);
    }
    if (!exec->start(placement).ok()) {
      std::_Exit(6);
    }
    // Intentionally destroy Pool while Ready (without calling stop()).
  }
  std::_Exit(7);
}

void* delete_executor_thread(void* raw) {
  auto* exec = static_cast<Executor*>(raw);
  delete exec;
  return nullptr;
}

void child_destroy_ready_pool_non_owner() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) std::_Exit(2);
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.empty()) std::_Exit(3);
  const std::size_t cap = std::min<std::size_t>(2, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  CallerPlacement placement;
  if (!placement.acquire(map, cap).ok()) std::_Exit(4);

  std::unique_ptr<Executor> exec;
  if (!cpulp::make_executor(ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify},
                            &exec)
           .ok()) {
    std::_Exit(5);
  }
  if (!exec->start(placement).ok()) {
    std::_Exit(6);
  }

  pthread_t t{};
  if (::pthread_create(&t, nullptr, &delete_executor_thread, exec.release()) != 0) {
    std::_Exit(7);
  }
  (void)::pthread_join(t, nullptr);
  std::_Exit(8);
}

struct DestructorJoinArgs {
  Executor* exec = nullptr;
};

void* destroy_stopped_pool_thread(void* raw) {
  auto* a = static_cast<DestructorJoinArgs*>(raw);
  delete a->exec;
  return nullptr;
}

int run_death_subcase(const char* case_id, const char* mode, std::string* child_stderr) {
  if (child_stderr != nullptr) {
    child_stderr->clear();
  }
  char self_buf[4096];
  const ssize_t self_len = ::readlink("/proc/self/exe", self_buf, sizeof(self_buf) - 1);
  if (self_len <= 0) {
    return -1;
  }
  self_buf[self_len] = '\0';

  std::string exe_arg(self_buf);
  std::string flag_case = "--case";
  std::string case_arg(case_id);
  std::string flag_variant = "--variant";
  std::string variant_arg = cpulp::test::variant();
  if (variant_arg.empty()) {
    variant_arg = "unspecified";
  }
  char* const argv[] = {
      exe_arg.data(),
      flag_case.data(),
      case_arg.data(),
      flag_variant.data(),
      variant_arg.data(),
      nullptr,
  };

  std::vector<std::string> env_storage;
  if (environ != nullptr) {
    for (char** ep = environ; *ep != nullptr; ++ep) {
      const char* entry = *ep;
      if (std::strncmp(entry, "CPULP_E0_RESULTS_DIR=", 21) == 0 ||
          std::strncmp(entry, "CPULP_DEATH_CHILD=", 18) == 0) {
        continue;
      }
      env_storage.emplace_back(entry);
    }
  }
  env_storage.push_back(std::string("CPULP_DEATH_CHILD=") + mode);

  std::vector<char*> envp;
  envp.reserve(env_storage.size() + 1);
  for (std::string& entry : env_storage) {
    envp.push_back(entry.data());
  }
  envp.push_back(nullptr);

  int fds[2];
  if (::pipe(fds) != 0) {
    return -1;
  }
  std::fflush(stdout);
  std::fflush(stderr);
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(fds[0]);
    ::close(fds[1]);
    return -1;
  }
  if (pid == 0) {
    ::close(fds[0]);
    if (fds[1] != STDERR_FILENO) {
      ::dup2(fds[1], STDERR_FILENO);
      ::close(fds[1]);
    }
    ::execve(exe_arg.c_str(), argv, envp.data());
    ::_exit(127);
  }
  ::close(fds[1]);
  char buf[1024];
  while (true) {
    const ssize_t n = ::read(fds[0], buf, sizeof(buf));
    if (n > 0) {
      if (child_stderr != nullptr) {
        child_stderr->append(buf, static_cast<std::size_t>(n));
      }
    } else if (n == 0) {
      break;
    } else if (errno != EINTR) {
      break;
    }
  }
  ::close(fds[0]);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return status;
}

}  // namespace

CPULP_CASE("E0-S-REPEAT-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() < 8) {
    CPULP_TEST_NOT_WRITTEN("E0-S-REPEAT-01 requires >= 8 allowed CPUs");
  }

  constexpr std::size_t kCap = 8;
  const CpuMap map = make_cpu_map_prefix(allowed, kCap);
  CallerPlacement placement;
  PlacementGuard pguard{&placement};
  CPULP_CHECK_OK(placement.acquire(map, kCap));

  std::unique_ptr<Executor> pool;
  ExecutorGuard eguard{&pool};
  CPULP_CHECK_OK(create_and_start(ExecutorKind::kPool, kCap, placement, &pool));

  // Verify required modules exist before running 1,000 mixed iterations.
  PartitionPlan probe_plan{};
  Status init_st = cpulp::make_plan(Shape{3, 5, 7}, PartitionKind::kN, kCap, &probe_plan);
  CPULP_REQUIRE_IMPLEMENTED(init_st);
  CPULP_CHECK_OK(init_st);

  const std::array<Shape, 4> shapes = {
      Shape{1, 5, 7},
      Shape{5, 7, 9},
      Shape{8, 11, 13},
      Shape{11, 13, 15},
  };

  DeterministicRng rng(20261119ULL);
  std::uint64_t prev_gen = 0;

  for (int iter = 0; iter < 1000; ++iter) {
    const Shape sh = shapes[static_cast<std::size_t>(iter) % shapes.size()];
    const std::size_t req_p = static_cast<std::size_t>((iter % kCap) + 1);
    const PartitionKind pkind =
        (sh.m == 1) ? PartitionKind::kN : ((iter % 2 == 0) ? PartitionKind::kM : PartitionKind::kN);

    PartitionPlan plan{};
    Status st = cpulp::make_plan(sh, pkind, req_p, &plan);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    const int mode = iter % 3;
    if (mode == 0) {
      ProbeJob probe(&plan);
      ExecutionInfo info{};
      st = pool->run(probe.job(), &info);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_CHECK(info.generation > prev_gen);
      prev_gen = info.generation;
      CPULP_CHECK(probe.all_covered_exactly_once());
    } else if (mode == 1) {
      Matrix<float> x, w, y0, y1;
      CPULP_REQUIRE_IMPLEMENTED(Matrix<float>::allocate(sh.m, sh.k, sh.k, &x));
      CPULP_CHECK_OK(Matrix<float>::allocate(sh.k, sh.n, sh.n, &w));
      CPULP_CHECK_OK(Matrix<float>::allocate(sh.m, sh.n, sh.n, &y0));
      CPULP_CHECK_OK(Matrix<float>::allocate(sh.m, sh.n, sh.n, &y1));
      Matrix<float>& y_out = (iter % 2 == 0) ? y0 : y1;
      Matrix<float>& y_other = (iter % 2 == 0) ? y1 : y0;
      for (std::size_t i = 0; i < sh.m; ++i) {
        for (std::size_t k = 0; k < sh.k; ++k) {
          x.view().data[i * sh.k + k] = rng.next_unit() + static_cast<float>((iter % 17) + 1);
        }
      }
      for (std::size_t k = 0; k < sh.k; ++k) {
        for (std::size_t j = 0; j < sh.n; ++j) {
          w.view().data[k * sh.n + j] = rng.next_unit();
        }
      }
      for (std::size_t e = 0; e < sh.m * sh.n; ++e) {
        y_out.view().data[e] = 999.0f;
        y_other.view().data[e] = -777.0f;
      }

      cpulp::bench::ReferenceCache ref{};
      st = cpulp::bench::build_fp32_reference(cpulp::as_const(x.view()), cpulp::as_const(w.view()), &ref);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      OperatorCallInfo oinfo{};
      st = cpulp::linear_fp32(cpulp::as_const(x.view()), cpulp::as_const(w.view()), y_out.view(),
                              plan, *pool, &oinfo);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_CHECK(oinfo.exec.generation > prev_gen);
      prev_gen = oinfo.exec.generation;
      CPULP_CHECK_OK(cpulp::bench::check_fp32_output(cpulp::as_const(y_out.view()), ref));
      CPULP_CHECK(y_other.view().data[0] == -777.0f);
    } else {
      Matrix<float> x, w, y;
      CPULP_REQUIRE_IMPLEMENTED(Matrix<float>::allocate(sh.m, sh.k, sh.k, &x));
      CPULP_CHECK_OK(Matrix<float>::allocate(sh.k, sh.n, sh.n, &w));
      CPULP_CHECK_OK(Matrix<float>::allocate(sh.m, sh.n, sh.n, &y));
      for (std::size_t i = 0; i < sh.m; ++i) {
        for (std::size_t k = 0; k < sh.k; ++k) {
          x.view().data[i * sh.k + k] = rng.next_unit() + static_cast<float>((iter % 13) + 1);
        }
      }
      for (std::size_t k = 0; k < sh.k; ++k) {
        for (std::size_t j = 0; j < sh.n; ++j) {
          w.view().data[k * sh.n + j] = rng.next_unit();
        }
      }
      W8A8PreparedWeights pw{};
      W8A8Workspace ws{};
      st = cpulp::prepare_w8a8_weights(cpulp::as_const(w.view()), &pw);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_CHECK_OK(cpulp::make_w8a8_workspace(sh, &ws));

      cpulp::bench::ReferenceCache ref{};
      st = cpulp::bench::build_w8a8_reference(cpulp::as_const(x.view()), cpulp::as_const(w.view()), &ref);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      OperatorCallInfo oinfo{};
      st = cpulp::linear_w8a8(cpulp::as_const(x.view()), pw, y.view(), ws, plan, *pool, &oinfo);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_CHECK(oinfo.exec.generation > prev_gen);
      prev_gen = oinfo.exec.generation;
      CPULP_CHECK_OK(cpulp::bench::check_w8a8_operator(cpulp::as_const(y.view()), oinfo.scale_x, ref));
    }
  }

  CPULP_CHECK_OK(pool->stop());
  pool.reset();
  CPULP_CHECK_OK(placement.release());
}

CPULP_CASE("E0-S-UAR-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(4, allowed.size());
    const CpuMap map = make_cpu_map_prefix(allowed, cap);

    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> exec;
    ExecutorGuard eguard{&exec};
    CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

    const PartitionKind pkind =
        kind == ExecutorKind::kDirect ? PartitionKind::kNone : PartitionKind::kN;

    for (int iter = 0; iter < 1000; ++iter) {
      auto plan = std::make_unique<PartitionPlan>();
      Status st = cpulp::make_plan(Shape{5, 3, 9}, pkind, cap, plan.get());
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      auto probe = std::make_unique<ProbeJob>(plan.get());
      ExecutionInfo info{};
      st = exec->run(probe->job(), &info);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_CHECK(probe->all_covered_exactly_once());

      // Immediately free job and plan on return; ASan detects any lingering worker read.
      probe.reset();
      plan.reset();
    }

    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("E0-S-FAULT-01") {
#if !defined(CPULP_FAULT_INJECTION)
  CPULP_TEST_NOT_WRITTEN("E0-S-FAULT-01 requires CPULP_FAULT_INJECTION=ON");
#else
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() < 2) {
    CPULP_TEST_NOT_WRITTEN("E0-S-FAULT-01 requires >= 2 allowed CPUs");
  }

  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);
  FaultPlanGuard fguard;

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

    // Caller mask was NOT altered by start(); still pinned to map.cpu[0].
    CpuSet pinned{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&pinned));
    CPULP_CHECK(cpulp::cpu_set_equals_single(pinned, map.cpu[0]));

    // Failed start transitions Pool to Stopped with no owner.
    PartitionPlan dummy{};
    ExecutionInfo info{};
    CPULP_EXPECT_CODE(pool->run(cpulp::make_empty_job(&dummy), &info), ErrorCode::kExecutorStopped);
    CPULP_CHECK_OK(pool->stop());
    pool.reset();

    CPULP_CHECK_OK(placement.release());
    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }
#endif
}

CPULP_CASE("E0-S-FAULT-02") {
#if !defined(CPULP_FAULT_INJECTION)
  CPULP_TEST_NOT_WRITTEN("E0-S-FAULT-02 requires CPULP_FAULT_INJECTION=ON");
#else
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() < 2) {
    CPULP_TEST_NOT_WRITTEN("E0-S-FAULT-02 requires >= 2 allowed CPUs");
  }

  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);
  FaultPlanGuard fguard;

  for (std::size_t r = 1; r < cap; ++r) {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));

    cpulp::testing::set_fault_plan({-1, static_cast<int>(r), false, false});
    CPULP_EXPECT_CODE(pool->start(placement), ErrorCode::kAffinitySetFailed);
    cpulp::testing::clear_fault_plan();

    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);

    CpuSet pinned{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&pinned));
    CPULP_CHECK(cpulp::cpu_set_equals_single(pinned, map.cpu[0]));

    PartitionPlan dummy{};
    ExecutionInfo info{};
    CPULP_EXPECT_CODE(pool->run(cpulp::make_empty_job(&dummy), &info), ErrorCode::kExecutorStopped);
    CPULP_CHECK_OK(pool->stop());
    pool.reset();

    CPULP_CHECK_OK(placement.release());
    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }
#endif
}

CPULP_CASE("E0-S-FAULT-04") {
#if !defined(CPULP_FAULT_INJECTION)
  CPULP_TEST_NOT_WRITTEN("E0-S-FAULT-04 requires CPULP_FAULT_INJECTION=ON");
#else
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  FaultPlanGuard fguard;
  const CpuMap map = make_cpu_map_prefix(allowed, 1);

  // Direct placement.release() returns kAffinityRestoreFailed when injected.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, 1));
    cpulp::testing::set_fault_plan({-1, -1, true, false});
    CPULP_EXPECT_CODE(placement.release(), ErrorCode::kAffinityRestoreFailed);
    CPULP_CHECK(placement.acquired());
    CPULP_CHECK_OK(placement.release());
  }

  // Benchmark-level run_config records kAffinityRestoreFailed and invalidates session.
  cpulp::bench::ConfigRow row{};
  row.config_id = "e0-fault04";
  row.experiments = "E1";
  row.family = "q";
  row.shape = Shape{1, 4, 4};
  row.dtype = cpulp::bench::DType::kFp32;
  row.executor = ExecutorKind::kDirect;
  row.partition = PartitionKind::kNone;
  row.requested_p = 1;
  row.scope = cpulp::bench::Scope::kOperatorPreallocatedV1;
  row.warmups = 0;
  row.timed = 1;
  row.process_block = "q-m1";

  cpulp::bench::SessionContext session{};
  session.mode = cpulp::bench::Mode::kE0;
  session.campaign_id = "e0";
  session.replicate_id = "r1";
  session.process_block_id = "q-m1";
  session.session_id = "e0-r1-q-m1";
  session.input_seed = 7;
  session.cpu_map = map;
  session.cpu_map_text = std::to_string(allowed[0]);
  session.cpu_map_id = "e0";

  cpulp::bench::BlockInputs inputs{};
  std::vector<cpulp::bench::ConfigRow> rows{row};
  Status st = cpulp::bench::prepare_block(rows, session, cpulp::bench::InjectNonFinite::kNone, &inputs);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);

  cpulp::testing::set_fault_plan({-1, -1, true, false});
  std::vector<cpulp::bench::SampleRecord> records;
  st = cpulp::bench::run_config(row, session, inputs, 0, &records);
  cpulp::testing::clear_fault_plan();

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_EXPECT_CODE(st, ErrorCode::kAffinityRestoreFailed);
  CPULP_CHECK(!records.empty());
  for (const auto& rec : records) {
    CPULP_CHECK(rec.status == cpulp::bench::RecordStatus::kInvalid);
  }
#endif
}

CPULP_CASE("E0-S-FAULT-05") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  const int bad_cpu = find_disallowed_cpu(orig);
  if (bad_cpu < 0) {
    CPULP_TEST_NOT_WRITTEN("No disallowed CPU exists in CPU_SETSIZE");
  }

  CpuMap bad_map{};
  bad_map.size = 2;
  bad_map.cpu[0] = allowed[0];
  bad_map.cpu[1] = bad_cpu;

  CallerPlacement placement;
  PlacementGuard pguard{&placement};
  CPULP_EXPECT_CODE(placement.acquire(bad_map, 2), ErrorCode::kAffinityInvalidMap);
  CPULP_CHECK(!placement.acquired());
  CPULP_CHECK(placement.caller_observed_cpu() == -1);

  CpuSet after{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after));
  CPULP_CHECK(CPU_EQUAL(&after.bits, &orig.bits) != 0);
#if defined(CPULP_FAULT_INJECTION)
  CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
#endif
}

CPULP_CASE("E0-S-FAULT-06") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  const std::size_t cap = std::min<std::size_t>(2, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);
  CallerPlacement placement;
  PlacementGuard pguard{&placement};
  CPULP_CHECK_OK(placement.acquire(map, cap));

  std::unique_ptr<Executor> pool;
  ExecutorGuard eguard{&pool};
  CPULP_CHECK_OK(create_and_start(ExecutorKind::kPool, cap, placement, &pool));

  const Shape sh{2, 4, 3};
  Matrix<float> x, w, y;
  CPULP_REQUIRE_IMPLEMENTED(Matrix<float>::allocate(sh.m, sh.k, sh.k, &x));
  CPULP_CHECK_OK(Matrix<float>::allocate(sh.k, sh.n, sh.n, &w));
  CPULP_CHECK_OK(Matrix<float>::allocate(sh.m, sh.n, sh.n, &y));

  for (std::size_t i = 0; i < sh.k * sh.n; ++i) {
    w.view().data[i] = (i % 2 == 0) ? 0.5f : -0.25f;
  }
  W8A8PreparedWeights pw{};
  W8A8Workspace ws{};
  CPULP_REQUIRE_IMPLEMENTED(cpulp::prepare_w8a8_weights(cpulp::as_const(w.view()), &pw));
  CPULP_CHECK_OK(cpulp::make_w8a8_workspace(sh, &ws));

  PartitionPlan plan{};
  CPULP_REQUIRE_IMPLEMENTED(cpulp::make_plan(sh, PartitionKind::kN, cap, &plan));

  // Inject NaN in X -> scale scan fails with kNonFiniteInput without running executor.
  for (std::size_t i = 0; i < sh.m * sh.k; ++i) {
    x.view().data[i] = 1.0f;
  }
  x.view().data[3] = std::numeric_limits<float>::quiet_NaN();

  OperatorCallInfo info_bad{};
  Status st = cpulp::linear_w8a8(cpulp::as_const(x.view()), pw, y.view(), ws, plan, *pool, &info_bad);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_EXPECT_CODE(st, ErrorCode::kNonFiniteInput);

  // Executor must still be Ready; fix X and run again -> bitwise exact.
  x.view().data[3] = -0.75f;
  cpulp::bench::ReferenceCache ref{};
  st = cpulp::bench::build_w8a8_reference(cpulp::as_const(x.view()), cpulp::as_const(w.view()), &ref);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);

  OperatorCallInfo info_ok{};
  CPULP_CHECK_OK(cpulp::linear_w8a8(cpulp::as_const(x.view()), pw, y.view(), ws, plan, *pool, &info_ok));
  CPULP_CHECK_OK(cpulp::bench::check_w8a8_operator(cpulp::as_const(y.view()), info_ok.scale_x, ref));

  CPULP_CHECK_OK(pool->stop());
  pool.reset();
  CPULP_CHECK_OK(placement.release());
}

CPULP_CASE("E0-S-SHUT-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(4, allowed.size());
    const CpuMap map = make_cpu_map_prefix(allowed, cap);

    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    for (int iter = 0; iter < 100; ++iter) {
      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));
      CPULP_CHECK_OK(exec->stop());
      exec.reset();
#if defined(CPULP_FAULT_INJECTION)
      CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
#endif
    }

    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("E0-S-SHUT-02") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(2, allowed.size());
    const CpuMap map = make_cpu_map_prefix(allowed, cap);

    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> exec;
    ExecutorGuard eguard{&exec};
    CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));

    CPULP_CHECK_OK(exec->stop());
    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("E0-S-SHUT-03") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(2, allowed.size());
    const CpuMap map = make_cpu_map_prefix(allowed, cap);
    PartitionPlan dummy{};
    const ComputeJob job = cpulp::make_empty_job(&dummy);

    // 1. Created state: run() before start() (owner & non-owner) -> kExecutorNotStarted;
    //    stop() while Created -> OK no-op preserving Created state.
    {
      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      Status st = cpulp::make_executor(
          ExecutorConfig{kind, cap, AffinityPolicy::kPinAndVerify}, &exec);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);

      ExecutionInfo info{};
      CPULP_EXPECT_CODE(exec->run(job, &info), ErrorCode::kExecutorNotStarted);

      NonOwnerIdleCallArgs other{exec.get(), job, Status{}, Status{}};
      pthread_t tid{};
      CPULP_CHECK(::pthread_create(&tid, nullptr, &non_owner_idle_call, &other) == 0);
      CPULP_CHECK(::pthread_join(tid, nullptr) == 0);
      CPULP_EXPECT_CODE(other.run_status, ErrorCode::kExecutorNotStarted);
      CPULP_CHECK_OK(other.stop_status);

      CPULP_CHECK_OK(exec->stop());
      CPULP_EXPECT_CODE(exec->run(job, &info), ErrorCode::kExecutorNotStarted);
    }

    // 2. Failed start -> Stopped with no owner; stop() is OK and run() -> kExecutorStopped.
    {
      CallerPlacement dummy_placement;  // unacquired -> start() fails deterministically
      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{kind, cap, AffinityPolicy::kPinAndVerify}, &exec));

      CPULP_CHECK(!exec->start(dummy_placement).ok());
      ExecutionInfo info{};
      CPULP_EXPECT_CODE(exec->run(job, &info), ErrorCode::kExecutorStopped);
      CPULP_CHECK_OK(exec->stop());
      CPULP_EXPECT_CODE(exec->run(job, &info), ErrorCode::kExecutorStopped);
    }

    // 3. Normal start -> stop() -> run() -> kExecutorStopped.
    {
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));
      CPULP_CHECK_OK(exec->stop());

      ExecutionInfo info{};
      CPULP_EXPECT_CODE(exec->run(job, &info), ErrorCode::kExecutorStopped);
      exec.reset();
      CPULP_CHECK_OK(placement.release());
    }
  }
}

CPULP_CASE("E0-S-SHUT-04") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() < 2) {
    CPULP_TEST_NOT_WRITTEN("E0-S-SHUT-04 requires >= 2 allowed CPUs");
  }

  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  CallerPlacement placement;
  PlacementGuard pguard{&placement};
  CPULP_CHECK_OK(placement.acquire(map, cap));

  std::unique_ptr<Executor> pool;
  ExecutorGuard eguard{&pool};
  CPULP_CHECK_OK(create_and_start(ExecutorKind::kPool, cap, placement, &pool));

  PartitionPlan plan{};
  Status st = cpulp::make_plan(Shape{1, 8, 8}, PartitionKind::kM, cap, &plan);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  CPULP_CHECK(plan.active_p == 1);

  ProbeJob probe(&plan);
  for (int i = 0; i < 5; ++i) {
    probe.reset();
    ExecutionInfo info{};
    st = pool->run(probe.job(), &info);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);
    CPULP_CHECK(probe.all_covered_exactly_once());
  }

  CPULP_CHECK_OK(pool->stop());
  pool.reset();
#if defined(CPULP_FAULT_INJECTION)
  CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
#endif
  CPULP_CHECK_OK(placement.release());
}

CPULP_CASE("E0-S-SHUT-05") {
  if (const char* mode = std::getenv("CPULP_DEATH_CHILD")) {
    if (std::strcmp(mode, "ready_owner") == 0) child_destroy_ready_pool_owner();
    if (std::strcmp(mode, "ready_non_owner") == 0) child_destroy_ready_pool_non_owner();
    std::_Exit(99);
  }

  std::string err;
  int st = run_death_subcase("E0-S-SHUT-05", "ready_owner", &err);
  CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
  CPULP_CHECK(err.find("executor destroyed while Ready") != std::string::npos);
  CPULP_CHECK(err.find("pure virtual method called") == std::string::npos);

  err.clear();
  st = run_death_subcase("E0-S-SHUT-05", "ready_non_owner", &err);
  CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
  CPULP_CHECK(err.find("executor destroyed while Ready") != std::string::npos);
  CPULP_CHECK(err.find("pure virtual method called") == std::string::npos);
}

CPULP_CASE("E0-S-SHUT-06") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(4, allowed.size());
    const CpuMap map = make_cpu_map_prefix(allowed, cap);

    // 1. Created state destroyed directly.
    {
      std::unique_ptr<Executor> exec;
      Status st = cpulp::make_executor(
          ExecutorConfig{kind, cap, AffinityPolicy::kPinAndVerify}, &exec);
      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
    }

    // 2. start() failure state destroyed directly.
    {
      CallerPlacement unacquired;
      std::unique_ptr<Executor> exec;
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{kind, cap, AffinityPolicy::kPinAndVerify}, &exec));
      CPULP_CHECK(!exec->start(unacquired).ok());
    }

    // 3. Stopped state destroyed (Pool destroyed by non-owner thread).
    {
      CallerPlacement placement;
      PlacementGuard pguard{&placement};
      CPULP_CHECK_OK(placement.acquire(map, cap));

      std::unique_ptr<Executor> exec;
      ExecutorGuard eguard{&exec};
      CPULP_CHECK_OK(create_and_start(kind, cap, placement, &exec));
      CPULP_CHECK_OK(exec->stop());

      if (kind == ExecutorKind::kPool) {
        DestructorJoinArgs dargs{exec.release()};
        pthread_t dt{};
        CPULP_CHECK(::pthread_create(&dt, nullptr, &destroy_stopped_pool_thread, &dargs) == 0);
        CPULP_CHECK(::pthread_join(dt, nullptr) == 0);
      } else {
        exec.reset();
      }
      CPULP_CHECK_OK(placement.release());
    }
  }
#if defined(CPULP_FAULT_INJECTION)
  CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
#endif
}

CPULP_CASE("E0-S-SHUT-07") {
#if !defined(CPULP_FAULT_INJECTION)
  CPULP_TEST_NOT_WRITTEN("E0-S-SHUT-07 requires CPULP_FAULT_INJECTION=ON");
#else
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() < 2) {
    CPULP_TEST_NOT_WRITTEN("E0-S-SHUT-07 requires >= 2 allowed CPUs");
  }

  FaultPlanGuard fguard;
  const CpuMap map = make_cpu_map_prefix(allowed, 2);

  cpulp::bench::ConfigRow row{};
  row.config_id = "e0-shut07";
  row.experiments = "E1";
  row.family = "q";
  row.shape = Shape{2, 4, 4};
  row.dtype = cpulp::bench::DType::kFp32;
  row.executor = ExecutorKind::kPool;
  row.partition = PartitionKind::kN;
  row.requested_p = 2;
  row.scope = cpulp::bench::Scope::kOperatorPreallocatedV1;
  row.warmups = 2;
  row.timed = 2;
  row.process_block = "q-m2";

  cpulp::bench::SessionContext session{};
  session.mode = cpulp::bench::Mode::kE0;
  session.campaign_id = "e0";
  session.replicate_id = "r1";
  session.process_block_id = "q-m2";
  session.session_id = "e0-r1-q-m2";
  session.input_seed = 99;
  session.cpu_map = map;
  session.cpu_map_text = std::to_string(allowed[0]) + "," + std::to_string(allowed[1]);
  session.cpu_map_id = "e0";

  cpulp::bench::BlockInputs inputs{};
  std::vector<cpulp::bench::ConfigRow> rows{row};
  Status st = cpulp::bench::prepare_block(rows, session, cpulp::bench::InjectNonFinite::kNone, &inputs);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);

  // 1. S4 failure (Pool start thread create failure).
  {
    cpulp::testing::set_fault_plan({1, -1, false, false});
    std::vector<cpulp::bench::SampleRecord> out;
    st = cpulp::bench::run_config(row, session, inputs, 0, &out);
    cpulp::testing::clear_fault_plan();
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_EXPECT_CODE(st, ErrorCode::kThreadCreateFailed);
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CpuSet after{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after));
    CPULP_CHECK(CPU_EQUAL(&after.bits, &orig.bits) != 0);
  }

  // 2. Validation failure (corrupt reference copy).
  {
    cpulp::bench::BlockInputs bad_inputs{};
    CPULP_CHECK_OK(cpulp::bench::prepare_block(rows, session, cpulp::bench::InjectNonFinite::kNone, &bad_inputs));
    bad_inputs.ref.r[0] += 100.0;
    std::vector<cpulp::bench::SampleRecord> out;
    st = cpulp::bench::run_config(row, session, bad_inputs, 1, &out);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK(!st.ok());
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CpuSet after{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after));
    CPULP_CHECK(CPU_EQUAL(&after.bits, &orig.bits) != 0);
  }

  // 3. Mid-timed failure (Spawn fails on 4th run: validation_pre + 2 warmups + 1st timed).
  {
    cpulp::bench::ConfigRow spawn_row = row;
    spawn_row.executor = ExecutorKind::kSpawn;
    cpulp::testing::set_fault_plan({4, -1, false, false});
    std::vector<cpulp::bench::SampleRecord> out;
    st = cpulp::bench::run_config(spawn_row, session, inputs, 2, &out);
    cpulp::testing::clear_fault_plan();
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_EXPECT_CODE(st, ErrorCode::kThreadCreateFailed);
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CpuSet after{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after));
    CPULP_CHECK(CPU_EQUAL(&after.bits, &orig.bits) != 0);
  }
#endif
}

CPULP_CASE("E0-S-BUSY-01") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(4, allowed.size());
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
    Status st = cpulp::make_plan(Shape{4, 3, 8}, pkind, cap, &plan);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    ProbeJob probe(&plan);
    PartitionPlan inner_plan = plan;
    ReentryContext rctx{exec.get(), cpulp::make_empty_job(&inner_plan), Status{}};
    probe.set_region0_callback(&reentry_callback, &rctx);

    ExecutionInfo info{};
    st = exec->run(probe.job(), &info);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);
    CPULP_EXPECT_CODE(rctx.inner_status, ErrorCode::kBusy);
    CPULP_CHECK(probe.all_covered_exactly_once());

    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("E0-S-BUSY-02") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  for (ExecutorKind kind : kAllExecutors) {
    const std::size_t cap =
        kind == ExecutorKind::kDirect ? 1 : std::min<std::size_t>(4, allowed.size());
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
    Status st = cpulp::make_plan(Shape{4, 3, 8}, pkind, cap, &plan);
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    // 1. Non-owner calling run() / stop() while Ready and idle -> kWrongThread.
    {
      NonOwnerIdleCallArgs idle_args{exec.get(), cpulp::make_empty_job(&plan), Status{}, Status{}};
      pthread_t tid{};
      CPULP_CHECK(::pthread_create(&tid, nullptr, &non_owner_idle_call, &idle_args) == 0);
      CPULP_CHECK(::pthread_join(tid, nullptr) == 0);
      CPULP_EXPECT_CODE(idle_args.run_status, ErrorCode::kWrongThread);
      CPULP_EXPECT_CODE(idle_args.stop_status, ErrorCode::kWrongThread);
    }

    // 2. Non-owner calling run() / stop() while owner is inside run() -> kWrongThread (precedes kBusy).
    {
      ProbeJob probe(&plan);
      BusyNonOwnerState state{};
      state.exec = exec.get();
      state.job = cpulp::make_empty_job(&plan);
      probe.set_region0_callback(&busy_region0_callback, &state);

      pthread_t tid{};
      CPULP_CHECK(::pthread_create(&tid, nullptr, &busy_non_owner_thread, &state) == 0);

      ExecutionInfo info{};
      st = exec->run(probe.job(), &info);
      CPULP_CHECK(::pthread_join(tid, nullptr) == 0);
      ::pthread_cond_destroy(&state.cv);
      ::pthread_mutex_destroy(&state.mu);

      CPULP_REQUIRE_IMPLEMENTED(st);
      CPULP_CHECK_OK(st);
      CPULP_EXPECT_CODE(state.run_result, ErrorCode::kWrongThread);
      CPULP_EXPECT_CODE(state.stop_result, ErrorCode::kWrongThread);
      CPULP_CHECK(probe.all_covered_exactly_once());
    }

    CPULP_CHECK_OK(exec->stop());
    exec.reset();
    CPULP_CHECK_OK(placement.release());
  }
}
