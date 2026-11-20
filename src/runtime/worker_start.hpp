// src/runtime/worker_start.hpp — internal (not public API). Owner: C (WP-C2a).
// Shared Spawn/Pool helper: creates one worker thread, pins it to `cpu` inside the thread
// (when affinity == kPinAndVerify, validating against `allowed`), reads the mask back, and
// waits until pin + verification finishes before returning.
//
// Contract for callers (Pool and A's Spawn WP-C2b):
//  - On Status::ok(): `*out` holds a live, joinable pthread_t running `entry(arg)`, and
//    `*observed_cpu_out` (if non-null) holds the read-back CPU index. Caller owns joining `*out`.
//  - On any error: `start_pinned_worker` has ALREADY joined the thread if it was created;
//    `*out = pthread_t{}` and `*observed_cpu_out = -1` (if non-null). Caller MUST NOT join `*out`.
//  - Fault counters (`fail_thread_create_at`, `fail_worker_pin_at`) are 1-based attempts since
//    the last `set_fault_plan()` call; `live_worker_threads()` counts all live threads started
//    through this helper (both Pool and Spawn).
#pragma once

#include <pthread.h>

#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"

namespace cpulp::detail {

struct WorkerStartRequest {
  void* (*entry)(void*) = nullptr;   // worker body, run only after pin + verify succeeded
  void* arg = nullptr;
  int cpu = -1;                      // map.cpu[r]
  const CpuSet* allowed = nullptr;   // placement's saved original mask (required for kPinAndVerify)
  AffinityPolicy affinity = AffinityPolicy::kPinAndVerify;
  int* observed_cpu_out = nullptr;   // optional: receives read-back single CPU (-1 on failure)
};

Status start_pinned_worker(const WorkerStartRequest& request, pthread_t* out) noexcept;

}  // namespace cpulp::detail
