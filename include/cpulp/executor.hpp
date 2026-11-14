// include/cpulp/executor.hpp — Executor / Direct / Spawn / Pool factory (02 C4.2).
// Declaration: A (WP-0). Implementation: C (WP-C2a/C3); A (WP-C2b Spawn/Join, reviewed by C). Changes need a CCR.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "cpulp/affinity.hpp"
#include "cpulp/compute_job.hpp"

namespace cpulp {

enum class ExecutorKind : std::uint8_t { kDirect, kSpawn, kPool };
enum class AffinityPolicy : std::uint8_t {
  kPinAndVerify,      // the only setting allowed for formal and E0
  kNoPinDiagnostic    // diagnostic mode only; raw data must flag it
};

struct ExecutorConfig {
  ExecutorKind kind = ExecutorKind::kDirect;
  std::size_t capacity = 1;          // participants incl. caller; Direct must be 1
  AffinityPolicy affinity = AffinityPolicy::kPinAndVerify;
  // CPU map comes from CallerPlacement (start() argument), not duplicated here.
};

struct ExecutionInfo {
  std::size_t requested_p = 0;       // from plan
  std::size_t active_p = 0;          // from plan
  std::size_t threads_created = 0;   // Spawn = active_p - 1; Direct/Pool = 0
  std::size_t threads_joined = 0;    // Spawn: must equal threads_created per call
  std::uint64_t generation = 0;      // Pool job generation; 0 otherwise
  Status status;                     // first error
  Status cleanup_status;             // first error during cleanup
};

// Workers only; the caller's placement is reported by CallerPlacement.
struct WorkerAffinityReport {
  std::size_t workers = 0;           // Pool: at start; Spawn: last run
  std::array<int, kMaxParticipants> worker_requested_cpu{};  // index r = participant r (r >= 1)
  std::array<int, kMaxParticipants> worker_observed_cpu{};   // read-back single CPU; -1 on failure
};

class Executor {
 public:
  // R1.1 N01: the base destructor performs no thread cleanup and calls no virtual function.
  virtual ~Executor() = default;
  virtual ExecutorKind kind() const noexcept = 0;
  virtual std::size_t capacity() const noexcept = 0;
  virtual const char* wait_policy() const noexcept = 0;  // "none" | "spawn_start_barrier_v1+join" | "blocking_condvar_v1"
  virtual const char* sync_impl_id() const noexcept = 0; // e.g. "pool_percv_v1"; written to raw data

  // Setup. placement must be acquired and the caller must be placement.owner_thread()
  // (otherwise kWrongThread); placement.map().size >= capacity. Direct/Spawn: record owner
  // and map only. Pool: create capacity-1 workers, each pins itself to map.cpu[r] and reads
  // back (legality judged against the placement's saved original mask); returns only after
  // all are ready. Failure: wake and join created workers, return error, object -> Stopped.
  // Owner binding (02 C4.2): success records placement.owner_thread() as the owner thread;
  // a failed start records none. Without an owner, run() returns kExecutorNotStarted (Created)
  // or kExecutorStopped (failed start), and stop() is a successful no-op that keeps the state.
  // With an owner, a non-owner caller always gets kWrongThread first.
  virtual Status start(const CallerPlacement& placement) noexcept = 0;

  // Synchronous: caller runs regions[0], worker r runs regions[r] (1 <= r < active_p);
  // returns after all complete; afterwards no thread references job.ctx or job.plan.
  virtual Status run(const ComputeJob& job, ExecutionInfo* info) noexcept = 0;

  // Teardown: Pool wakes and joins all created workers. Repeated calls are no-ops.
  // Does not restore the caller mask (CallerPlacement::release does, after stop()).
  virtual Status stop() noexcept = 0;

  virtual const WorkerAffinityReport& worker_affinity_report() const noexcept = 0;
};

// Allocates the object only (new (std::nothrow); failure -> kAllocationFailed);
// creates no threads and changes no affinity.
Status make_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;

}  // namespace cpulp
