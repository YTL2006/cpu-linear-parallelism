// src/runtime/worker_start.hpp — internal (not public API). Owner: C (WP-C2a).
// Shared Spawn/Pool helper: create one worker thread that pins itself to `cpu`, reads the
// mask back, and reports readiness (06 WP-C2a). WP-0 placeholder signature; C may change it.
#pragma once

#include <pthread.h>

#include "cpulp/affinity.hpp"

namespace cpulp::detail {

struct WorkerStartRequest {
  void* (*entry)(void*) = nullptr;   // worker body, run after pin + verify succeeded
  void* arg = nullptr;
  int cpu = -1;                      // map.cpu[r]
  const CpuSet* allowed = nullptr;   // the placement's saved original mask
};

Status start_pinned_worker(const WorkerStartRequest& request, pthread_t* out) noexcept;

}  // namespace cpulp::detail
