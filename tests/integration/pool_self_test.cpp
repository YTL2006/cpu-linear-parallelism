// tests/integration/pool_self_test.cpp — Member C independent runtime verification suite.
// Uses non-E0 case IDs (SELF-C-*) so tests/e0_registry.tsv and e0_gate.py remain unchanged.
// Exercises worker_start, empty_job, ExecutorBase, DirectExecutor, PoolExecutor, and fault hooks
// directly across dev-debug, dev-asan, and dev-tsan without waiting on A/B stubs.
#include "test_harness.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"
#include "runtime/executor_impl.hpp"
#include "runtime/worker_start.hpp"
#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
#endif

#if !defined(CPULP_FAULT_INJECTION)

CPULP_CASE("SELF-C-WORKER-START") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }
CPULP_CASE("SELF-C-EMPTY-JOB") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }
CPULP_CASE("SELF-C-DIRECT") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }
CPULP_CASE("SELF-C-POOL-COVER") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }
CPULP_CASE("SELF-C-POOL-REPEAT-UAR") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }
CPULP_CASE("SELF-C-POOL-FAULT-SHUT") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }
CPULP_CASE("SELF-C-POOL-TSAN") { CPULP_TEST_NOT_WRITTEN("requires CPULP_FAULT_INJECTION=ON"); }

#else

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
using cpulp::JobKind;
using cpulp::PartitionKind;
using cpulp::PartitionPlan;
using cpulp::Shape;
using cpulp::Status;
using cpulp::detail::ExecutorBase;
using cpulp::detail::WorkerStartRequest;
using cpulp::detail::start_pinned_worker;
using cpulp::test::ProbeJob;

struct PlacementGuard {
  CallerPlacement* p = nullptr;
  ~PlacementGuard() {
    if (p != nullptr && p->acquired()) {
      (void)p->release();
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

struct FaultPlanGuard {
  ~FaultPlanGuard() { cpulp::testing::clear_fault_plan(); }
};

std::vector<int> collect_allowed_cpus(const CpuSet& set) {
  std::vector<int> cpus;
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) != 0) cpus.push_back(c);
  }
  return cpus;
}

int find_disallowed_cpu(const CpuSet& set) {
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) == 0) return c;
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

PartitionPlan make_local_plan(Shape shape, PartitionKind kind, std::size_t requested_p) {
  PartitionPlan plan{};
  plan.shape = shape;
  plan.kind = kind;
  plan.requested_p = requested_p;

  if (kind == PartitionKind::kNone) {
    plan.active_p = 1;
    plan.regions[0] = {0, shape.m, 0, shape.n};
    return plan;
  }

  const std::size_t L = (kind == PartitionKind::kM) ? shape.m : shape.n;
  const std::size_t active = std::min(requested_p, L);
  plan.active_p = active;
  const std::size_t q = L / active;
  const std::size_t rem = L % active;
  std::size_t cursor = 0;
  for (std::size_t i = 0; i < active; ++i) {
    const std::size_t len = q + (i < rem ? 1 : 0);
    if (kind == PartitionKind::kM) {
      plan.regions[i] = {cursor, cursor + len, 0, shape.n};
    } else {
      plan.regions[i] = {0, shape.m, cursor, cursor + len};
    }
    cursor += len;
  }
  return plan;
}

Status run_prevalidated(Executor& exec, const ComputeJob& job, ExecutionInfo* info) {
  auto* base = dynamic_cast<ExecutorBase*>(&exec);
  if (base == nullptr) {
    return Status{ErrorCode::kInternal, 0, "self_test.not_executor_base"};
  }
  return base->run_prevalidated_for_test(job, info);
}

struct WorkerProbePayload {
  int observed_sched_cpu = -1;
  CpuSet observed_mask{};
  Status get_affinity_st{};
  std::atomic<bool> executed{false};
};

void* simple_worker_body(void* raw) {
  auto* p = static_cast<WorkerProbePayload*>(raw);
  p->observed_sched_cpu = ::sched_getcpu();
  p->get_affinity_st = cpulp::get_current_thread_affinity(&p->observed_mask);
  p->executed.store(true, std::memory_order_release);
  return nullptr;
}

struct ReentryArgs {
  Executor* exec = nullptr;
  ComputeJob job{};
  Status inner_status{};
};

void reentry_cb(void* raw) {
  auto* a = static_cast<ReentryArgs*>(raw);
  ExecutionInfo info{};
  a->inner_status = run_prevalidated(*a->exec, a->job, &info);
}

struct BusySync {
  Executor* exec = nullptr;
  ComputeJob job{};
  pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
  bool in_region0 = false;
  bool non_owner_done = false;
  Status start_st{};
  Status run_st{};
  Status stop_st{};
};

void* busy_non_owner_worker(void* raw) {
  auto* b = static_cast<BusySync*>(raw);
  ::pthread_mutex_lock(&b->mu);
  while (!b->in_region0) {
    ::pthread_cond_wait(&b->cv, &b->mu);
  }
  ::pthread_mutex_unlock(&b->mu);

  CallerPlacement dummy_p;
  b->start_st = b->exec->start(dummy_p);
  ExecutionInfo info{};
  b->run_st = run_prevalidated(*b->exec, b->job, &info);
  b->stop_st = b->exec->stop();

  ::pthread_mutex_lock(&b->mu);
  b->non_owner_done = true;
  ::pthread_cond_signal(&b->cv);
  ::pthread_mutex_unlock(&b->mu);
  return nullptr;
}

void busy_region0_cb(void* raw) {
  auto* b = static_cast<BusySync*>(raw);
  ::pthread_mutex_lock(&b->mu);
  b->in_region0 = true;
  ::pthread_cond_signal(&b->cv);
  while (!b->non_owner_done) {
    ::pthread_cond_wait(&b->cv, &b->mu);
  }
  ::pthread_mutex_unlock(&b->mu);
}

struct NonOwnerCalls {
  Executor* exec = nullptr;
  ComputeJob job{};
  const CallerPlacement* placement = nullptr;
  Status start_st{};
  Status run_st{};
  Status stop_st{};
};

void* non_owner_calls_fn(void* raw) {
  auto* c = static_cast<NonOwnerCalls*>(raw);
  if (c->placement != nullptr) {
    c->start_st = c->exec->start(*c->placement);
  }
  ExecutionInfo info{};
  c->run_st = run_prevalidated(*c->exec, c->job, &info);
  c->stop_st = c->exec->stop();
  return nullptr;
}

struct DestroyInRunCtx {
  std::unique_ptr<Executor>* exec = nullptr;
};

void destroy_self_in_run_cb(void* raw) {
  auto* d = static_cast<DestroyInRunCtx*>(raw);
  d->exec->reset();
}

void child_destroy_direct_while_running() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) std::_Exit(2);
  std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.empty()) std::_Exit(3);
  CpuMap map = make_cpu_map_prefix(allowed, 1);
  CallerPlacement placement;
  if (!placement.acquire(map, 1).ok()) std::_Exit(4);

  auto exec = std::unique_ptr<Executor>{};
  if (!cpulp::make_executor(ExecutorConfig{ExecutorKind::kDirect, 1, AffinityPolicy::kPinAndVerify},
                            &exec)
           .ok()) {
    std::_Exit(5);
  }
  if (!exec->start(placement).ok()) std::_Exit(6);

  PartitionPlan plan = make_local_plan(Shape{2, 2, 2}, PartitionKind::kNone, 1);
  ProbeJob probe(&plan);
  DestroyInRunCtx ctx{&exec};
  probe.set_region0_callback(&destroy_self_in_run_cb, &ctx);
  ExecutionInfo info{};
  (void)run_prevalidated(*exec, probe.job(), &info);
  std::_Exit(7);
}

void child_destroy_pool_ready_owner() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) std::_Exit(2);
  std::vector<int> allowed = collect_allowed_cpus(orig);
  const std::size_t cap = std::min<std::size_t>(2, allowed.size());
  CpuMap map = make_cpu_map_prefix(allowed, cap);
  CallerPlacement placement;
  if (!placement.acquire(map, cap).ok()) std::_Exit(3);
  {
    std::unique_ptr<Executor> pool;
    if (!cpulp::make_executor(ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify},
                              &pool)
             .ok()) {
      std::_Exit(4);
    }
    if (!pool->start(placement).ok()) std::_Exit(5);
  }
  std::_Exit(6);
}

void* delete_pool_thread(void* raw) {
  delete static_cast<Executor*>(raw);
  return nullptr;
}

void child_destroy_pool_ready_non_owner() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) std::_Exit(2);
  std::vector<int> allowed = collect_allowed_cpus(orig);
  const std::size_t cap = std::min<std::size_t>(2, allowed.size());
  CpuMap map = make_cpu_map_prefix(allowed, cap);
  CallerPlacement placement;
  if (!placement.acquire(map, cap).ok()) std::_Exit(3);

  std::unique_ptr<Executor> pool;
  if (!cpulp::make_executor(ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify},
                            &pool)
           .ok()) {
    std::_Exit(4);
  }
  if (!pool->start(placement).ok()) std::_Exit(5);

  pthread_t t{};
  if (::pthread_create(&t, nullptr, &delete_pool_thread, pool.release()) != 0) std::_Exit(6);
  (void)::pthread_join(t, nullptr);
  std::_Exit(7);
}

void child_dtor_restore_fault() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) std::_Exit(2);
  std::vector<int> allowed = collect_allowed_cpus(orig);
  CpuMap map = make_cpu_map_prefix(allowed, 1);
  cpulp::testing::set_fault_plan({-1, -1, true, false});
  {
    CallerPlacement placement;
    if (!placement.acquire(map, 1).ok()) std::_Exit(3);
  }
  std::_Exit(4);
}

struct TsanContentionArgs {
  Executor* exec = nullptr;
  ComputeJob job{};
  std::atomic<bool>* stop_flag = nullptr;
  std::atomic<std::size_t>* wrong_thread_count = nullptr;
};

void* tsan_contention_thread(void* raw) {
  auto* a = static_cast<TsanContentionArgs*>(raw);
  while (!a->stop_flag->load(std::memory_order_acquire)) {
    ExecutionInfo info{};
    const Status r1 = run_prevalidated(*a->exec, a->job, &info);
    const Status r2 = a->exec->stop();
    if (r1.code == ErrorCode::kWrongThread && r2.code == ErrorCode::kWrongThread) {
      a->wrong_thread_count->fetch_add(1, std::memory_order_relaxed);
    }
  }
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

CPULP_CASE("SELF-C-WORKER-START") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  FaultPlanGuard fguard;

  // Invalid args
  pthread_t tid{};
  WorkerStartRequest req{};
  CPULP_EXPECT_CODE(start_pinned_worker(req, &tid), ErrorCode::kInvalidArgument);
  req.entry = &simple_worker_body;
  CPULP_EXPECT_CODE(start_pinned_worker(req, nullptr), ErrorCode::kInvalidArgument);
  req.cpu = allowed[0];
  CPULP_EXPECT_CODE(start_pinned_worker(req, &tid), ErrorCode::kInvalidArgument);  // allowed == nullptr
  req.allowed = &orig;
  req.cpu = -1;
  CPULP_EXPECT_CODE(start_pinned_worker(req, &tid), ErrorCode::kAffinityInvalidMap);
  req.cpu = CPU_SETSIZE;
  CPULP_EXPECT_CODE(start_pinned_worker(req, &tid), ErrorCode::kAffinityInvalidMap);

  const int disallowed = find_disallowed_cpu(orig);
  if (disallowed >= 0) {
    req.cpu = disallowed;
    CPULP_EXPECT_CODE(start_pinned_worker(req, &tid), ErrorCode::kAffinityInvalidMap);
  }
  CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);

  // Valid pinned worker
  {
    const int target_cpu = allowed.back();
    WorkerProbePayload payload{};
    int obs_cpu = -1;
    WorkerStartRequest good{};
    good.entry = &simple_worker_body;
    good.arg = &payload;
    good.cpu = target_cpu;
    good.allowed = &orig;
    good.affinity = AffinityPolicy::kPinAndVerify;
    good.observed_cpu_out = &obs_cpu;

    CPULP_CHECK_OK(start_pinned_worker(good, &tid));
    CPULP_CHECK(obs_cpu == target_cpu);
    CPULP_CHECK(::pthread_join(tid, nullptr) == 0);
    CPULP_CHECK(payload.executed.load());
    CPULP_CHECK_OK(payload.get_affinity_st);
    CPULP_CHECK(cpulp::cpu_set_equals_single(payload.observed_mask, target_cpu));
    CPULP_CHECK(payload.observed_sched_cpu == target_cpu);
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
  }

  // Diagnostic no-pin mode
  {
    WorkerProbePayload payload{};
    int obs_cpu = -1;
    WorkerStartRequest diag{};
    diag.entry = &simple_worker_body;
    diag.arg = &payload;
    diag.cpu = -1;
    diag.allowed = nullptr;
    diag.affinity = AffinityPolicy::kNoPinDiagnostic;
    diag.observed_cpu_out = &obs_cpu;

    CPULP_CHECK_OK(start_pinned_worker(diag, &tid));
    CPULP_CHECK(obs_cpu >= 0);
    CPULP_CHECK(::pthread_join(tid, nullptr) == 0);
    CPULP_CHECK(payload.executed.load());
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
  }

  // Injected thread create failure
  {
    WorkerProbePayload payload{};
    int obs_cpu = 77;
    WorkerStartRequest inj{};
    inj.entry = &simple_worker_body;
    inj.arg = &payload;
    inj.cpu = allowed[0];
    inj.allowed = &orig;
    inj.observed_cpu_out = &obs_cpu;

    cpulp::testing::set_fault_plan({1, -1, false, false});
    CPULP_EXPECT_CODE(start_pinned_worker(inj, &tid), ErrorCode::kThreadCreateFailed);
    cpulp::testing::clear_fault_plan();
    CPULP_CHECK(obs_cpu == -1);
    CPULP_CHECK(!payload.executed.load());
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
  }

  // Injected worker pin failure (helper joins internally; entry never runs)
  {
    WorkerProbePayload payload{};
    int obs_cpu = 77;
    WorkerStartRequest inj{};
    inj.entry = &simple_worker_body;
    inj.arg = &payload;
    inj.cpu = allowed[0];
    inj.allowed = &orig;
    inj.observed_cpu_out = &obs_cpu;

    cpulp::testing::set_fault_plan({-1, 1, false, false});
    CPULP_EXPECT_CODE(start_pinned_worker(inj, &tid), ErrorCode::kAffinitySetFailed);
    cpulp::testing::clear_fault_plan();
    CPULP_CHECK(obs_cpu == -1);
    CPULP_CHECK(!payload.executed.load());
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
  }
}

CPULP_CASE("SELF-C-EMPTY-JOB") {
  const PartitionPlan p1 = make_local_plan(Shape{3, 4, 5}, PartitionKind::kN, 2);
  const PartitionPlan p2 = make_local_plan(Shape{8, 8, 8}, PartitionKind::kM, 4);

  const ComputeJob j1 = cpulp::make_empty_job(&p1);
  const ComputeJob j2 = cpulp::make_empty_job(&p2);
  CPULP_CHECK(j1.fn != nullptr);
  CPULP_CHECK(j1.fn == j2.fn);
  CPULP_CHECK(j1.ctx == nullptr);
  CPULP_CHECK(j1.plan == &p1);
  CPULP_CHECK(j1.kind == JobKind::kEmpty);

  j1.fn(j1.ctx, p1.regions[0]);
  j2.fn(j2.ctx, p2.regions[1]);
}

CPULP_CASE("SELF-C-DIRECT") {
  if (const char* mode = std::getenv("CPULP_DEATH_CHILD")) {
    if (std::strcmp(mode, "destroy_in_run") == 0) child_destroy_direct_while_running();
    std::_Exit(99);
  }

  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  // make_executor argument checks
  {
    std::unique_ptr<Executor> ex;
    CPULP_EXPECT_CODE(cpulp::make_executor(ExecutorConfig{}, nullptr), ErrorCode::kInvalidArgument);
    CPULP_EXPECT_CODE(
        cpulp::make_executor(ExecutorConfig{ExecutorKind::kDirect, 0, AffinityPolicy::kPinAndVerify}, &ex),
        ErrorCode::kInvalidArgument);
    CPULP_EXPECT_CODE(
        cpulp::make_executor(ExecutorConfig{ExecutorKind::kDirect, 2, AffinityPolicy::kPinAndVerify}, &ex),
        ErrorCode::kInvalidArgument);
    CPULP_EXPECT_CODE(
        cpulp::make_executor(ExecutorConfig{ExecutorKind::kPool, cpulp::kMaxParticipants + 1,
                                            AffinityPolicy::kPinAndVerify},
                             &ex),
        ErrorCode::kInvalidArgument);
  }

  const CpuMap map = make_cpu_map_prefix(allowed, 1);
  const PartitionPlan plan = make_local_plan(Shape{5, 7, 9}, PartitionKind::kNone, 1);
  const PartitionPlan bad_plan = make_local_plan(Shape{5, 7, 9}, PartitionKind::kN, 2);

  CallerPlacement placement;
  PlacementGuard pguard{&placement};
  CPULP_CHECK_OK(placement.acquire(map, 1));

  std::unique_ptr<Executor> direct;
  ExecutorGuard eguard{&direct};
  CPULP_CHECK_OK(cpulp::make_executor(
      ExecutorConfig{ExecutorKind::kDirect, 1, AffinityPolicy::kPinAndVerify}, &direct));
  CPULP_CHECK(direct->kind() == ExecutorKind::kDirect);
  CPULP_CHECK(direct->capacity() == 1);
  CPULP_CHECK(std::strcmp(direct->wait_policy(), "none") == 0);
  CPULP_CHECK(std::strcmp(direct->sync_impl_id(), "none") == 0);

  // Created state: run -> kExecutorNotStarted; stop -> OK no-op preserving Created.
  ExecutionInfo info{};
  CPULP_EXPECT_CODE(run_prevalidated(*direct, cpulp::make_empty_job(&plan), &info),
                    ErrorCode::kExecutorNotStarted);
  CPULP_CHECK_OK(direct->stop());
  CPULP_EXPECT_CODE(run_prevalidated(*direct, cpulp::make_empty_job(&plan), &info),
                    ErrorCode::kExecutorNotStarted);

  // Start & run ProbeJob
  CPULP_CHECK_OK(direct->start(placement));
  CPULP_EXPECT_CODE(direct->start(placement), ErrorCode::kBusy);

  ProbeJob probe(&plan);
  CPULP_CHECK_OK(run_prevalidated(*direct, probe.job(), &info));
  CPULP_CHECK(info.requested_p == 1 && info.active_p == 1);
  CPULP_CHECK(info.threads_created == 0 && info.threads_joined == 0 && info.generation == 0);
  CPULP_CHECK(probe.all_covered_exactly_once());
  CPULP_CHECK(::pthread_equal(probe.region(0).thread, ::pthread_self()) != 0);

  // Active_p != 1 rejected for Direct
  CPULP_EXPECT_CODE(run_prevalidated(*direct, cpulp::make_empty_job(&bad_plan), &info),
                    ErrorCode::kInvalidPlan);

  // Re-entrancy -> kBusy
  {
    probe.reset();
    ReentryArgs rargs{direct.get(), cpulp::make_empty_job(&plan), Status{}};
    probe.set_region0_callback(&reentry_cb, &rargs);
    CPULP_CHECK_OK(run_prevalidated(*direct, probe.job(), &info));
    CPULP_EXPECT_CODE(rargs.inner_status, ErrorCode::kBusy);
    CPULP_CHECK(probe.all_covered_exactly_once());
  }

  // Non-owner calls while idle and while busy -> kWrongThread (precedes kBusy)
  {
    NonOwnerCalls noc{direct.get(), cpulp::make_empty_job(&plan), &placement, Status{}, Status{}, Status{}};
    pthread_t t{};
    CPULP_CHECK(::pthread_create(&t, nullptr, &non_owner_calls_fn, &noc) == 0);
    CPULP_CHECK(::pthread_join(t, nullptr) == 0);
    CPULP_EXPECT_CODE(noc.start_st, ErrorCode::kWrongThread);
    CPULP_EXPECT_CODE(noc.run_st, ErrorCode::kWrongThread);
    CPULP_EXPECT_CODE(noc.stop_st, ErrorCode::kWrongThread);

    ProbeJob busy_probe(&plan);
    BusySync bsync{};
    bsync.exec = direct.get();
    bsync.job = cpulp::make_empty_job(&plan);
    busy_probe.set_region0_callback(&busy_region0_cb, &bsync);
    CPULP_CHECK(::pthread_create(&t, nullptr, &busy_non_owner_worker, &bsync) == 0);
    CPULP_CHECK_OK(run_prevalidated(*direct, busy_probe.job(), &info));
    CPULP_CHECK(::pthread_join(t, nullptr) == 0);
    ::pthread_cond_destroy(&bsync.cv);
    ::pthread_mutex_destroy(&bsync.mu);
    CPULP_EXPECT_CODE(bsync.run_st, ErrorCode::kWrongThread);
    CPULP_EXPECT_CODE(bsync.stop_st, ErrorCode::kWrongThread);
  }

  // Stop & post-stop
  CPULP_CHECK_OK(direct->stop());
  CPULP_CHECK_OK(direct->stop());
  CPULP_EXPECT_CODE(run_prevalidated(*direct, cpulp::make_empty_job(&plan), &info),
                    ErrorCode::kExecutorStopped);
  CPULP_EXPECT_CODE(direct->start(placement), ErrorCode::kExecutorStopped);
  direct.reset();
  CPULP_CHECK_OK(placement.release());

  // Death test: destroying Direct while inside run() calls fail_stop.
  std::string err;
  const int st = run_death_subcase("SELF-C-DIRECT", "destroy_in_run", &err);
  CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
  CPULP_CHECK(err.find("CPULP_FAIL_STOP") != std::string::npos);
}

CPULP_CASE("SELF-C-POOL-COVER") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  const pthread_t owner_tid = ::pthread_self();

  std::vector<std::size_t> caps = {1};
  for (std::size_t c : {std::size_t{2}, std::size_t{4}, std::size_t{8}}) {
    if (c <= allowed.size()) caps.push_back(c);
  }

  for (std::size_t cap : caps) {
    const CpuMap map = make_cpu_map_prefix(allowed, cap);
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
    CPULP_CHECK(pool->kind() == ExecutorKind::kPool);
    CPULP_CHECK(pool->capacity() == cap);
    CPULP_CHECK(std::strcmp(pool->wait_policy(), "blocking_condvar_v1") == 0);
    CPULP_CHECK(std::strcmp(pool->sync_impl_id(), "pool_percv_v1") == 0);

    CPULP_CHECK_OK(pool->start(placement));
    CPULP_CHECK(cpulp::testing::live_worker_threads() == cap - 1);

    const auto& rep = pool->worker_affinity_report();
    CPULP_CHECK(rep.workers == cap - 1);
    for (std::size_t r = 1; r < cap; ++r) {
      CPULP_CHECK(rep.worker_requested_cpu[r] == map.cpu[r]);
      CPULP_CHECK(rep.worker_observed_cpu[r] == map.cpu[r]);
    }

    std::vector<std::size_t> active_targets = {1};
    if (cap >= 2) active_targets.push_back(2);
    if (cap >= 3) active_targets.push_back(cap - 1);
    if (cap >= 2) active_targets.push_back(cap);

    for (std::size_t target_ap : active_targets) {
      for (PartitionKind pkind : {PartitionKind::kM, PartitionKind::kN}) {
        const Shape sh = (pkind == PartitionKind::kM) ? Shape{target_ap, 5, 11}
                                                      : Shape{7, 5, target_ap};
        const PartitionPlan plan = make_local_plan(sh, pkind, cap);
        CPULP_CHECK(plan.active_p == target_ap);

        cpulp::testing::reset_worker_job_access_counts(*pool);
        ProbeJob probe(&plan);
        ExecutionInfo info{};
        CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));

        CPULP_CHECK(info.requested_p == cap);
        CPULP_CHECK(info.active_p == target_ap);
        CPULP_CHECK(info.threads_created == 0);
        CPULP_CHECK(info.threads_joined == 0);
        CPULP_CHECK(probe.all_covered_exactly_once());
        CPULP_CHECK(probe.unmatched_regions() == 0);
        CPULP_CHECK(::pthread_equal(probe.region(0).thread, owner_tid) != 0);
        CPULP_CHECK(probe.region(0).cpu == map.cpu[0]);

        for (std::size_t r = 1; r < plan.active_p; ++r) {
          CPULP_CHECK(probe.region(r).executions.load() == 1);
          CPULP_CHECK(probe.region(r).cpu == map.cpu[r]);
          CPULP_CHECK(::pthread_equal(probe.region(r).thread, owner_tid) == 0);
          CPULP_CHECK(::pthread_equal(probe.region(r).thread,
                                      cpulp::testing::worker_thread_handle(*pool, r)) != 0);
          CPULP_CHECK(cpulp::testing::worker_job_access_count(*pool, r) == 1);
          for (std::size_t q = r + 1; q < plan.active_p; ++q) {
            CPULP_CHECK(::pthread_equal(probe.region(r).thread, probe.region(q).thread) == 0);
          }
        }
        for (std::size_t r = plan.active_p; r < cap; ++r) {
          CPULP_CHECK(probe.region(r).executions.load() == 0);
          CPULP_CHECK(cpulp::testing::worker_job_access_count(*pool, r) == 0);
        }
      }
    }

    // 100 consecutive jobs use exact same persistent worker handles.
    if (cap >= 2) {
      const PartitionPlan plan = make_local_plan(Shape{5, 3, cap}, PartitionKind::kN, cap);
      ProbeJob probe(&plan);
      for (int iter = 0; iter < 100; ++iter) {
        probe.reset();
        ExecutionInfo info{};
        CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));
        CPULP_CHECK(probe.all_covered_exactly_once());
        for (std::size_t r = 1; r < cap; ++r) {
          CPULP_CHECK(::pthread_equal(probe.region(r).thread,
                                      cpulp::testing::worker_thread_handle(*pool, r)) != 0);
        }
      }
    }

    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("SELF-C-POOL-REPEAT-UAR") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  const std::size_t cap = std::min<std::size_t>(8, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  // 1,000 alternating heap-allocated jobs with immediate delete on return (ASan UAR check).
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
    CPULP_CHECK_OK(pool->start(placement));

    const std::array<Shape, 4> shapes = {
        Shape{1, 3, 5}, Shape{5, 7, 9}, Shape{8, 11, 13}, Shape{11, 5, 17},
    };
    std::uint64_t prev_gen = 0;

    for (int iter = 0; iter < 1000; ++iter) {
      const Shape sh = shapes[static_cast<std::size_t>(iter) % shapes.size()];
      const std::size_t req_p = static_cast<std::size_t>((iter % cap) + 1);
      const PartitionKind pkind =
          (sh.m == 1) ? PartitionKind::kN : ((iter % 2 == 0) ? PartitionKind::kM : PartitionKind::kN);

      auto plan = std::make_unique<PartitionPlan>(make_local_plan(sh, pkind, req_p));
      ExecutionInfo info{};
      if (iter % 5 == 0) {
        CPULP_CHECK_OK(run_prevalidated(*pool, cpulp::make_empty_job(plan.get()), &info));
      } else {
        auto probe = std::make_unique<ProbeJob>(plan.get());
        CPULP_CHECK_OK(run_prevalidated(*pool, probe->job(), &info));
        CPULP_CHECK(probe->all_covered_exactly_once());
        probe.reset();
      }
      plan.reset();
      CPULP_CHECK(info.generation == prev_gen + 1);
      prev_gen = info.generation;
    }

    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK_OK(placement.release());
  }

  // Also test kNoPinDiagnostic mode.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kNoPinDiagnostic}, &pool));
    CPULP_CHECK_OK(pool->start(placement));

    PartitionPlan plan = make_local_plan(Shape{4, 3, 12}, PartitionKind::kN, cap);
    ProbeJob probe(&plan);
    for (int i = 0; i < 20; ++i) {
      probe.reset();
      ExecutionInfo info{};
      CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));
      CPULP_CHECK(probe.all_covered_exactly_once());
    }
    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("SELF-C-POOL-FAULT-SHUT") {
  if (const char* mode = std::getenv("CPULP_DEATH_CHILD")) {
    if (std::strcmp(mode, "dtor_restore_fault") == 0) child_dtor_restore_fault();
    if (std::strcmp(mode, "ready_owner") == 0) child_destroy_pool_ready_owner();
    if (std::strcmp(mode, "ready_non_owner") == 0) child_destroy_pool_ready_non_owner();
    std::_Exit(99);
  }

  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  FaultPlanGuard fguard;
  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  // 1. FAULT-01 & FAULT-02 across every worker position.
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
    PartitionPlan dummy = make_local_plan(Shape{1, 1, 1}, PartitionKind::kNone, 1);
    ExecutionInfo info{};
    CPULP_EXPECT_CODE(run_prevalidated(*pool, cpulp::make_empty_job(&dummy), &info),
                      ErrorCode::kExecutorStopped);
    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK_OK(placement.release());
  }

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
    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK_OK(placement.release());
  }

  // 2. FAULT-04: one-shot restore fault + destructor fail_stop when un-released.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, 1));
    cpulp::testing::set_fault_plan({-1, -1, true, false});
    CPULP_EXPECT_CODE(placement.release(), ErrorCode::kAffinityRestoreFailed);
    CPULP_CHECK(placement.acquired());
    CPULP_CHECK_OK(placement.release());
    CPULP_CHECK(!placement.acquired());

    std::string err;
    const int st = run_death_subcase("SELF-C-POOL-FAULT-SHUT", "dtor_restore_fault", &err);
    CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
    CPULP_CHECK(err.find("affinity_restore_failed") != std::string::npos);
  }

  // 3. SHUT-01 (50 fresh Pools) + SHUT-04 (0 runs and active_p=1 only) + SHUT-06 (non-owner dtor).
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    for (int iter = 0; iter < 50; ++iter) {
      std::unique_ptr<Executor> pool;
      ExecutorGuard eguard{&pool};
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
      CPULP_CHECK_OK(pool->start(placement));
      if (iter % 2 == 0) {
        const PartitionPlan p1 = make_local_plan(Shape{1, 4, 4}, PartitionKind::kM, cap);
        ProbeJob probe(&p1);
        ExecutionInfo info{};
        CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));
        CPULP_CHECK(probe.all_covered_exactly_once());
      }
      CPULP_CHECK_OK(pool->stop());
      CPULP_CHECK_OK(pool->stop());
      if (iter == 0) {
        pthread_t dt{};
        Executor* raw = pool.release();
        CPULP_CHECK(::pthread_create(&dt, nullptr, &delete_pool_thread, raw) == 0);
        CPULP_CHECK(::pthread_join(dt, nullptr) == 0);
      } else {
        pool.reset();
      }
      CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    }

    CPULP_CHECK_OK(placement.release());
  }

  // 4. SHUT-05 death tests (owner and non-owner destroying Ready Pool).
  if (cap >= 2) {
    std::string err;
    int st = run_death_subcase("SELF-C-POOL-FAULT-SHUT", "ready_owner", &err);
    CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
    CPULP_CHECK(err.find("executor destroyed while Ready") != std::string::npos);
    CPULP_CHECK(err.find("pure virtual method called") == std::string::npos);

    err.clear();
    st = run_death_subcase("SELF-C-POOL-FAULT-SHUT", "ready_non_owner", &err);
    CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
    CPULP_CHECK(err.find("executor destroyed while Ready") != std::string::npos);
    CPULP_CHECK(err.find("pure virtual method called") == std::string::npos);
  }

  // 5. BUSY-01 & BUSY-02 on Pool.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
    CPULP_CHECK_OK(pool->start(placement));

    const PartitionPlan plan = make_local_plan(Shape{4, 3, cap * 2}, PartitionKind::kN, cap);
    ProbeJob probe(&plan);
    ReentryArgs rargs{pool.get(), cpulp::make_empty_job(&plan), Status{}};
    probe.set_region0_callback(&reentry_cb, &rargs);
    ExecutionInfo info{};
    CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));
    CPULP_EXPECT_CODE(rargs.inner_status, ErrorCode::kBusy);
    CPULP_CHECK(probe.all_covered_exactly_once());

    probe.reset();
    BusySync bsync{};
    bsync.exec = pool.get();
    bsync.job = cpulp::make_empty_job(&plan);
    probe.set_region0_callback(&busy_region0_cb, &bsync);
    pthread_t t{};
    CPULP_CHECK(::pthread_create(&t, nullptr, &busy_non_owner_worker, &bsync) == 0);
    CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));
    CPULP_CHECK(::pthread_join(t, nullptr) == 0);
    ::pthread_cond_destroy(&bsync.cv);
    ::pthread_mutex_destroy(&bsync.mu);
    CPULP_EXPECT_CODE(bsync.start_st, ErrorCode::kWrongThread);
    CPULP_EXPECT_CODE(bsync.run_st, ErrorCode::kWrongThread);
    CPULP_EXPECT_CODE(bsync.stop_st, ErrorCode::kWrongThread);
    CPULP_CHECK(probe.all_covered_exactly_once());

    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK_OK(placement.release());
  }
}

CPULP_CASE("SELF-C-POOL-TSAN") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) return;

  FaultPlanGuard fguard;
  const std::size_t cap = std::min<std::size_t>(4, allowed.size());
  const CpuMap map = make_cpu_map_prefix(allowed, cap);

  // 1. 300 mixed active_p Pool jobs while 2 non-owner threads concurrently hammer run()/stop().
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    std::unique_ptr<Executor> pool;
    ExecutorGuard eguard{&pool};
    CPULP_CHECK_OK(cpulp::make_executor(
        ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
    CPULP_CHECK_OK(pool->start(placement));

    const PartitionPlan dummy = make_local_plan(Shape{1, 1, 1}, PartitionKind::kNone, 1);
    std::atomic<bool> stop_contention{false};
    std::atomic<std::size_t> wrong_thread_hits{0};
    TsanContentionArgs cargs{pool.get(), cpulp::make_empty_job(&dummy), &stop_contention,
                             &wrong_thread_hits};
    std::array<pthread_t, 2> contenders{};
    for (pthread_t& ct : contenders) {
      CPULP_CHECK(::pthread_create(&ct, nullptr, &tsan_contention_thread, &cargs) == 0);
    }

    for (int iter = 0; iter < 300; ++iter) {
      const std::size_t target_ap = static_cast<std::size_t>((iter % cap) + 1);
      const PartitionPlan plan = make_local_plan(Shape{2, 3, target_ap}, PartitionKind::kN, cap);
      cpulp::testing::reset_worker_job_access_counts(*pool);
      ProbeJob probe(&plan);
      ExecutionInfo info{};
      CPULP_CHECK_OK(run_prevalidated(*pool, probe.job(), &info));
      CPULP_CHECK(probe.all_covered_exactly_once());
      for (std::size_t r = plan.active_p; r < cap; ++r) {
        CPULP_CHECK(cpulp::testing::worker_job_access_count(*pool, r) == 0);
      }
    }

    stop_contention.store(true, std::memory_order_release);
    for (pthread_t ct : contenders) {
      CPULP_CHECK(::pthread_join(ct, nullptr) == 0);
    }
    CPULP_CHECK(wrong_thread_hits.load() > 0);

    CPULP_CHECK_OK(pool->stop());
    pool.reset();
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK_OK(placement.release());
  }

  // 2. 30 start/stop cycles + fault injection cleanup under TSan.
  {
    CallerPlacement placement;
    PlacementGuard pguard{&placement};
    CPULP_CHECK_OK(placement.acquire(map, cap));

    for (int iter = 0; iter < 30; ++iter) {
      std::unique_ptr<Executor> pool;
      ExecutorGuard eguard{&pool};
      CPULP_CHECK_OK(cpulp::make_executor(
          ExecutorConfig{ExecutorKind::kPool, cap, AffinityPolicy::kPinAndVerify}, &pool));
      CPULP_CHECK_OK(pool->start(placement));
      CPULP_CHECK_OK(pool->stop());
      pool.reset();
      CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    }

    for (std::size_t k = 1; k < cap; ++k) {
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
    }

    CPULP_CHECK_OK(placement.release());
  }
}

#endif
