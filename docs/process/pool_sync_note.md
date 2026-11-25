# Pool Synchronization Note (`pool_percv_v1`)

- **Work Package**: WP-C3 (`src/runtime/pool.cpp`)
- **Owner**: Member C
- **Reviewers**: Member A, Member B (per `docs/MODULE_RESPONSIBILITIES.tsv`)
- **Contract**: `docs/contracts/API.md` C4.2, `docs/contracts/E0_TESTS.md` §5.1, `docs/team/C_SPEC.md` §4.3

---

## 1. Identity

| Method | Value | Notes |
|---|---|---|
| `wait_policy()` | `"blocking_condvar_v1"` | Pthreads mutex + condition-variable blocking wait; zero busy-wait |
| `sync_impl_id()` | `"pool_percv_v1"` | Candidate value for DF-05; recorded in every `raw_v1` sample row |

---

## 2. Synchronization Primitives & Guarded State

All shared Pool coordination state is protected by a **single mutex** (`PoolExecutor::mu_`):

| Primitive / Field | Count / Layout | Guarded By | Purpose |
|---|---|---|---|
| `mu_` (`pthread_mutex_t`) | 1 per Pool | — | Protects all shared scheduling & completion state |
| `done_cv_` (`pthread_cond_t`) | 1 per Pool | `mu_` | Notifies the owner thread when `remaining_` reaches `0` |
| `slots_[i].work_cv` (`pthread_cond_t`) | `capacity - 1` (one per worker `r = i + 1`, in `alignas(64) WorkerSlot`) | `mu_` | Individual per-worker wakeup channel (`i = r - 1`) |
| `generation_` (`uint64_t`) | 1 per Pool | `mu_` | Monotonically incremented on every `run()` call |
| `active_p_` (`size_t`) | 1 per Pool | `mu_` | Number of active participants (`1 .. capacity`) for the in-flight job; `0` when idle |
| `remaining_` (`size_t`) | 1 per Pool | `mu_` | Count of active workers (`1 <= r < active_p_`) not yet finished; initialized to `active_p - 1` |
| `shutdown_` (`bool`) | 1 per Pool | `mu_` | Set to `true` during `stop()` or failed `start()` cleanup |
| `current_job_` (`const ComputeJob*`) | 1 per Pool | `mu_` | Borrowed pointer to current job; valid strictly while `remaining_ > 0` |
| `seen_gen` (`uint64_t`) | Thread-local in each worker | Worker local | Last `generation_` observed or executed by worker `r` |
| `slots_[i].job_access_count` | `std::atomic<size_t>` (`CPULP_FAULT_INJECTION` only) | Atomic / `alignas(64)` | Incremented solely in `read_active_job_locked()` |

**Pre-allocation invariant**: `mu_`, `done_cv_`, `slots_[]`, and all `work_cv` objects are allocated and initialized during `start()`. `run()` performs zero heap allocations.

---

## 3. Notification Choice (`pool_percv_v1`)

API C4.2 permits either **(a) per-worker condition variable** or **(b) shared condition variable + `pthread_cond_broadcast`**.

We select **(a) per-worker condition variable (`pool_percv_v1`)**:
- When `active_p < capacity` (e.g., `active_p = 2` on a capacity-8 Pool), `run()` signals only `slots_[0..active_p - 2].work_cv`. Inactive workers (`r >= active_p`) are not woken unnecessarily.
- When `active_p == 1` (e.g., `M = 1` with `PartitionKind::kM`), `run()` advances `generation_` with `active_p_ = 1` and `current_job_ = nullptr` and signals **no** workers at all (fast path).
- Correctness does **not** rely on assuming a specific thread wakes up: every worker has its own private `work_cv` and validates the full predicate inside a `while` loop.

---

## 4. Wait Predicates (Spurious Wakeup Safety)

### Worker wait loop (`PoolExecutor::worker_loop`)

```cpp
while (!pool->shutdown_ &&
       (pool->generation_ == seen_gen || r >= pool->active_p_)) {
  if (pool->generation_ != seen_gen && r >= pool->active_p_) {
    seen_gen = pool->generation_;  // inactive for this generation; never touch current_job_
  }
  pthread_cond_wait(&slot->work_cv, &pool->mu_);
}
```

- **Spurious wakeup**: Re-evaluates `!shutdown_` and `(generation_ == seen_gen || r >= active_p_)`. If `generation_ == seen_gen` (already handled or no new job) or `r >= active_p_` (idle / inactive), it stays in the loop without touching `current_job_`.
- **Inactive worker with generation jump**: If worker `r` experiences a spurious wakeup during an active job with `r >= active_p_`, it advances `seen_gen = pool->generation_` and immediately returns to `pthread_cond_wait` without reading `current_job_` or touching `remaining_`.
- **Same generation never executed twice**: `seen_gen` is updated to `pool->generation_` before releasing `mu_` and executing `local_job.fn`. A subsequent spurious wakeup on the same generation finds `generation_ == seen_gen` and waits.

### Caller wait loop (`PoolExecutor::do_run`)

```cpp
while (remaining_ != 0) {
  pthread_cond_wait(&done_cv_, &pool->mu_);
}
```

- Spurious wakeups before all `active_p - 1` active workers decrement `remaining_` to `0` re-enter `pthread_cond_wait`.
- Only the active worker whose decrement brings `remaining_` to `0` signals `done_cv_`.

---

## 5. Happens-Before Chain (`run()` Publication → Execution → Return)

1. **Startup synchronization**: `start_pinned_worker` creates worker `r`, runs `pin_current_thread_and_verify` inside the new thread, and signals `StartHandover::cv` under `StartHandover::mu`. The worker enters `worker_loop`, acquires `mu_`, and blocks in `pthread_cond_wait(&slot->work_cv, &mu_)` before or around when `do_start()` returns.
2. **Job publication (Caller → Workers)**:
   - Caller holds `mu_`, sets `current_job_ = &job`, `active_p_ = ap`, `remaining_ = ap - 1`, increments `generation_`, calls `pthread_cond_signal(&slots_[r - 1].work_cv)` for `1 <= r < ap`, and unlocks `mu_`.
   - Every active worker `r` acquires `mu_` upon waking from `pthread_cond_wait`. By POSIX mutex synchronization (`pthread_mutex_unlock` → `pthread_mutex_lock`), all writes to `job`, `*job.plan`, `current_job_`, `active_p_`, and `generation_` happen-before worker `r` enters `read_active_job_locked()`.
3. **Isolated read & execution**:
   - While still holding `mu_`, worker `r` copies `local_job = *current_job_` and `local_region = local_job.plan->regions[r]` onto its stack, then unlocks `mu_` and invokes `local_job.fn(local_job.ctx, local_region)`.
4. **Completion (Workers → Caller)**:
   - After `local_job.fn` finishes writing all elements in `local_region`, worker `r` acquires `mu_`, decrements `remaining_`, signals `done_cv_` if `remaining_ == 0`, and unlocks `mu_`.
   - Worker `r` never accesses `local_job.ctx` or `local_job.plan` again; on the next iteration `current_job_` is only read after a future generation increment.
   - Caller acquires `mu_`, observes `remaining_ == 0`, clears `current_job_ = nullptr` and `active_p_ = 0`, and unlocks `mu_`.
   - By POSIX mutex synchronization (`pthread_mutex_unlock` of the last worker → `pthread_mutex_lock` of caller), all writes made by all active workers inside `local_job.fn` happen-before `run()` returns, and no worker holds or accesses any pointer to `job.ctx` or `job.plan` after `run()` returns.

---

## 6. Inactive Worker Isolation, Shutdown, and Failure Cleanup

- **Inactive workers (`r >= active_p_`)**: `read_active_job_locked(*slot)` is called **only** after exiting the wait loop with `!shutdown_`, `generation_ != seen_gen`, and `r < active_p_`. Therefore inactive workers (including all workers when `active_p == 1` or on idle/spurious wakeups) never read `current_job_->ctx` or `current_job_->plan`, keep `worker_job_access_count(r) == 0`, and never decrement `remaining_`.
- **Complete shutdown (`do_stop()`)**: `shutdown_and_join_workers(num_workers_)` acquires `mu_`, sets `shutdown_ = true`, signals **every** initialized `slots_[i].work_cv` (`0 <= i < num_workers_`, including workers that were never assigned any job), unlocks `mu_`, and joins every created thread before destroying `work_cv`, `done_cv_`, and `mu_`.
- **Partial `start()` failure**: If `start_pinned_worker` fails at index `i`, `start_pinned_worker` has already joined worker `i` (if created). `do_start()` invokes `shutdown_and_join_workers(i)` to wake and join workers `0 .. i - 1`, destroys initialized sync primitives, and leaves the object in `kStopped` with no owner and no live threads.
- **Poisoned & destructor policy (R1.1 N01)**: Any mutex, condvar, or join failure sets `kPoisoned` and calls `fail_stop()` immediately without destroying buffers or returning. `~PoolExecutor()` calls `fail_stop("executor destroyed while Ready")` if destroyed in `kReady` (and `fail_stop` in `kPoisoned`), avoiding any base-destructor virtual calls or implicit thread cleanup.
