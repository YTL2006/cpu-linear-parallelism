// tests/support/probe_job.hpp — ProbeJob (05 §2, R1 F09). Owner: A (WP-0 Starter).
// A JobKind::kTestProbe RegionFn that records what actually happened, not what the plan says:
//  - coverage: atomic per-element counter (each element must be hit exactly once)
//  - per region: executing pthread_self(), sched_getcpu() at execution time, execution count
// Executor tests compare these observations with the caller thread, map.cpu[r] and the
// executor's worker handles. No kernel is needed.
#pragma once

#include <pthread.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>

#include "cpulp/compute_job.hpp"

namespace cpulp::test {

struct ProbeRegionObservation {
  std::atomic<int> executions{0};
  pthread_t thread{};
  int cpu = -1;
};

class ProbeJob {
 public:
  explicit ProbeJob(const PartitionPlan* plan);
  ProbeJob(const ProbeJob&) = delete;
  ProbeJob& operator=(const ProbeJob&) = delete;

  ComputeJob job() const noexcept;
  void reset() noexcept;

  unsigned coverage(std::size_t i, std::size_t j) const noexcept;
  bool all_covered_exactly_once() const noexcept;
  const ProbeRegionObservation& region(std::size_t r) const noexcept { return regions_[r]; }
  std::size_t unmatched_regions() const noexcept { return unmatched_.load(); }

  // Optional callback run inside region 0 (e.g. E0-S-BUSY-01 re-entrancy).
  void set_region0_callback(void (*cb)(void*), void* arg) noexcept {
    region0_cb_ = cb;
    region0_arg_ = arg;
  }

 private:
  static void region_fn(const void* ctx, const Region& region) noexcept;

  const PartitionPlan* plan_;
  std::size_t rows_, cols_;
  std::unique_ptr<std::atomic<unsigned>[]> coverage_;
  std::array<ProbeRegionObservation, kMaxParticipants> regions_;
  std::atomic<std::size_t> unmatched_{0};
  void (*region0_cb_)(void*) = nullptr;
  void* region0_arg_ = nullptr;
};

}  // namespace cpulp::test
