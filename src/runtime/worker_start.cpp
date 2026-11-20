// src/runtime/worker_start.cpp — WP-C2a (owner C): shared pinned-worker startup helper.
#include "runtime/worker_start.hpp"

#include <cerrno>
#include <pthread.h>
#include <sched.h>

#include "core/trace.hpp"
#include "runtime/fault_injection_internal.hpp"

namespace cpulp::detail {
namespace {

struct StartHandover {
  WorkerStartRequest request;
  pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
  bool ready = false;
  Status pin_status;
  int observed_cpu = -1;
};

void* worker_trampoline(void* raw) noexcept {
  auto* h = static_cast<StartHandover*>(raw);
  void* (*const entry)(void*) = h->request.entry;
  void* const arg = h->request.arg;
  const int cpu = h->request.cpu;
  const AffinityPolicy affinity = h->request.affinity;

  Status st;
  int obs_cpu = -1;

  if (affinity == AffinityPolicy::kPinAndVerify) {
    if (should_fail_worker_pin()) {
      st = Status{ErrorCode::kAffinitySetFailed, EINVAL, "worker_start.pin.injected"};
    } else {
      CpuSet observed{};
      st = pin_current_thread_and_verify(cpu, &observed);
      if (st.ok()) {
        obs_cpu = cpu;
      }
    }
  } else {
    obs_cpu = ::sched_getcpu();
  }

  if (const int rc = ::pthread_mutex_lock(&h->mu); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.worker.lock"});
  }
  h->pin_status = st;
  h->observed_cpu = obs_cpu;
  h->ready = true;
  if (const int rc = ::pthread_cond_signal(&h->cv); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.worker.signal"});
  }
  if (const int rc = ::pthread_mutex_unlock(&h->mu); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.worker.unlock"});
  }
  // Do NOT access `h` past this point; parent may have returned and destroyed StartHandover.

  if (!st.ok()) {
    on_worker_thread_exit();
    return nullptr;
  }

  void* ret = entry(arg);
  on_worker_thread_exit();
  return ret;
}

}  // namespace

Status start_pinned_worker(const WorkerStartRequest& request, pthread_t* out) noexcept {
  if (out == nullptr || request.entry == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, "worker_start.null"};
  }
  *out = pthread_t{};
  if (request.observed_cpu_out != nullptr) {
    *request.observed_cpu_out = -1;
  }

  if (request.affinity == AffinityPolicy::kPinAndVerify) {
    if (request.allowed == nullptr) {
      return Status{ErrorCode::kInvalidArgument, 0, "worker_start.allowed_null"};
    }
    if (request.cpu < 0 || request.cpu >= CPU_SETSIZE) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "worker_start.cpu_range"};
    }
    if (CPU_ISSET(request.cpu, &request.allowed->bits) == 0) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "worker_start.cpu_not_allowed"};
    }
  }

  if (should_fail_thread_create()) {
    return Status{ErrorCode::kThreadCreateFailed, EAGAIN, "worker_start.create.injected"};
  }

  StartHandover handover{};
  handover.request = request;

  if (const int rc = ::pthread_mutex_init(&handover.mu, nullptr); rc != 0) {
    return Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.mutex_init"};
  }
  if (const int rc = ::pthread_cond_init(&handover.cv, nullptr); rc != 0) {
    (void)::pthread_mutex_destroy(&handover.mu);
    return Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.cond_init"};
  }

  CPULP_TRACE("thread_create");
  on_worker_thread_spawn_attempt();
  pthread_t tid{};
  const int create_rc = ::pthread_create(&tid, nullptr, &worker_trampoline, &handover);
  if (create_rc != 0) {
    on_worker_thread_exit();
    (void)::pthread_cond_destroy(&handover.cv);
    (void)::pthread_mutex_destroy(&handover.mu);
    return Status{ErrorCode::kThreadCreateFailed, create_rc, "worker_start.pthread_create"};
  }

  if (const int rc = ::pthread_mutex_lock(&handover.mu); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.parent.lock"});
  }
  while (!handover.ready) {
    if (const int rc = ::pthread_cond_wait(&handover.cv, &handover.mu); rc != 0) {
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.parent.wait"});
    }
  }
  const Status pin_st = handover.pin_status;
  const int obs_cpu = handover.observed_cpu;
  if (const int rc = ::pthread_mutex_unlock(&handover.mu); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.parent.unlock"});
  }

  if (const int rc = ::pthread_cond_destroy(&handover.cv); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.cond_destroy"});
  }
  if (const int rc = ::pthread_mutex_destroy(&handover.mu); rc != 0) {
    fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, rc, "worker_start.mutex_destroy"});
  }

  if (!pin_st.ok()) {
    if (const int jrc = ::pthread_join(tid, nullptr); jrc != 0) {
      fail_stop(Status{ErrorCode::kSyncPrimitiveFailed, jrc, "worker_start.join_failed_pin"});
    }
    return pin_st;
  }

  if (request.observed_cpu_out != nullptr) {
    *request.observed_cpu_out = obs_cpu;
  }
  *out = tid;
  return Status{};
}

}  // namespace cpulp::detail
