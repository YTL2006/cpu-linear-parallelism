// include/cpulp/affinity.hpp — CpuSet / CpuMap / CallerPlacement (02 C4.1).
// Declaration: A (WP-0). Implementation: C (WP-C1, src/runtime/affinity_linux.cpp). Changes need a CCR.
#pragma once

#include <pthread.h>
#include <sched.h>   // cpu_set_t (Linux; needs _GNU_SOURCE, defined by CMake)

#include <array>
#include <cstddef>

#include "cpulp/partition.hpp"

namespace cpulp {

struct CpuSet { cpu_set_t bits; };

struct CpuMap {
  std::size_t size = 0;
  std::array<int, kMaxParticipants> cpu{};   // cpu[0] = caller; cpu[r] = worker r
};

Status get_current_thread_affinity(CpuSet* out) noexcept;
Status set_current_thread_affinity(const CpuSet& set) noexcept;          // used for restore
Status pin_current_thread_and_verify(int cpu, CpuSet* observed) noexcept; // set {cpu}, read back
Status validate_cpu_map(const CpuMap& map, const CpuSet& allowed,
                        std::size_t participants_needed) noexcept;        // unique, allowed, long enough
Status parse_cpu_map(const char* text, CpuMap* out) noexcept;            // e.g. "0,2,4,6"
Status format_cpu_set(const CpuSet& set, char* buffer, std::size_t size) noexcept; // for manifests
bool cpu_set_equals_single(const CpuSet& set, int cpu) noexcept;

// Caller placement is a separate setup/teardown step (R1 F02), so that sequence_total_v1
// can start with saving the caller affinity (04 §2.6).
class CallerPlacement {
 public:
  CallerPlacement() noexcept = default;
  CallerPlacement(const CallerPlacement&) = delete;
  CallerPlacement& operator=(const CallerPlacement&) = delete;
  // R1.1 N01: affinity is per-thread and can only be restored by the owner thread:
  //  - not acquired, or already released: no action
  //  - still acquired and current thread == owner: release(); failure -> fail_stop
  //  - still acquired and current thread != owner: fail_stop
  ~CallerPlacement();

  // On the calling (owner) thread:
  // 1) save original mask (allowed set for all later worker pinning)
  // 2) validate_cpu_map(map, original mask, participants)
  // 3) pin to map.cpu[0] and read back
  // Any failure: restore whatever changed, then return; object stays not acquired.
  Status acquire(const CpuMap& map, std::size_t participants) noexcept;

  // Restore original mask and read back; repeated calls are successful no-ops;
  // must be called by the owner thread (otherwise kWrongThread).
  Status release() noexcept;

  bool acquired() const noexcept;
  const CpuSet& original_allowed() const noexcept;
  const CpuMap& map() const noexcept;
  pthread_t owner_thread() const noexcept;
  int caller_observed_cpu() const noexcept;          // -1 when not acquired

 private:
  // WP-0 skeleton note: 02 C4.1 lists no data members; these are the minimum the declared
  // accessors require. WP-C1 may change them via CCR (header is lead-guarded).
  bool acquired_ = false;
  CpuSet original_{};
  CpuMap map_{};
  pthread_t owner_{};
  int observed_cpu_ = -1;
};

}  // namespace cpulp
