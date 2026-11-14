# C_SPEC — Member C：Affinity、Executor 基底、Persistent Pool、Runtime 測試、E2a、RQ2

先讀 [README.md](README.md)（共用導讀）。本文件只講 C 的工作；精確規則以契約為準，引用處都標了章節。
本文件中「目前」指 2026-11-14 的 Starter：你要實作的函式全部是 stub，相關 tests 都是 NOT_RUN。

## 0. 一頁總覽

**你在做什麼**：所有平行執行的地基。CPU placement（caller 與 workers 各自 pin 在哪一顆 CPU）、executor 的共同狀態機與 Direct、
Spawn 與 Pool 共用的 worker 啟動 helper、測試用的 fault hooks、Persistent Pool、跨 executor 的整合與壓力測試、E2a 的 sequence driver，
最後回答 RQ2。

| 工作 | 代號 | 主要檔案 | Reviewer | 什麼時候可以開始 |
|---|---|---|---|---|
| Affinity＋CallerPlacement | WP-C1 | `src/runtime/affinity_linux.cpp` | A | **現在** |
| Executor 基底＋Direct＋worker 啟動 helper＋empty job＋fault hooks | WP-C2a | `src/runtime/{executor,worker_start,direct,empty_job,fault_injection}.*` | A | C1 之後；需要 B2 的 plan 與 A 的 `validate_job` 做整合 |
| Persistent Blocking Pool | WP-C3 | `src/runtime/pool.cpp`、`docs/process/pool_sync_note.md` | A、B | C2a 之後（**不需要** Spawn） |
| Runtime 壓力測試與跨 executor 整合測試 | WP-C4 | `tests/stress/*`、`tests/integration/executor_test.cpp` | A | C2a 之後；各 case 隨 Spawn、Pool 完成而啟用 |
| E2a Sequence Driver＋RQ2 | WP-C5 | `src/bench/sequence.cpp`、`analysis/rq2/`（之後建立） | A（driver）、B（分析） | 等 A3 operator 與 C3 Pool |
| **審查 Spawn/Join（WP-C2b）** | WP-C2b | A 的 `src/runtime/spawn.cpp`、`tests/integration/spawn_test.cpp` | 你是 reviewer | A 開始實作後 |

**分工調整（2026-11-14）**：Spawn/Join Executor 改由 A 實作（代號仍為 WP-C2b），你負責審查。你**保留** worker 啟動 helper、
executor 基底、fault hooks、Pool，以及所有跨 executor 的共用 tests。Pool 與失敗清理仍是全專題最難、最獨立的同步工程。

**最小詞彙表**

| 詞 | 意思 |
|---|---|
| allowed mask／`original_allowed()` | caller 在 `acquire()` 前原本可以跑的 CPU 集合；所有 worker pinning 的合法性都以它判斷 |
| CPU map | `cpu[0]` 給 caller、`cpu[r]` 給 worker r，例如 `"0,2,4,6"` |
| `CallerPlacement` | 保存 caller 原 mask → 驗證 map → pin caller 到 `cpu[0]`；結束時恢復 |
| owner thread | **C++ 技術語意**：取得 placement、並成功 `start()` 的那個 thread；之後只有它能 `run`／`stop`。不是人員角色 |
| Created／Ready／Stopped／Poisoned | executor 的狀態；沒有 Stopped → Ready |
| generation | Pool 每發布一個 job 就 +1 的 64-bit 計數 |
| predicate | 每次從 condition variable 醒來都要重查的條件；處理 spurious wakeup |
| active／inactive worker | r < `active_p` 的 worker 要做 region r；其他的不得碰 job |
| fault plan | 只在 `CPULP_FAULT_INJECTION=ON` 的 dev presets 存在的注入設定 |
| `sync_impl_id` | 寫進 raw data 的 Pool 同步實作名稱（例如 `pool_percv_v1`），pilot 前凍結（DF-05） |

---

## 1. 你要做什麼、為什麼

**RQ2**：相同 P、arithmetic 與 CPU placement 下，Persistent Pool 是否優於每次建立 threads 的 Spawn/Join？
算入 setup 與 teardown 後，有限次呼叫（R = 1、16、256）是否仍划算？

你的 runtime 是 E1（RQ1，固定用 Pool）、E2／E2a（RQ2）、E3（RQ3，用 Pool）全部的執行基礎。三種 executor 必須呼叫**同一個**
`job.fn`，讓差異只來自 lifecycle 與同步，所以你的程式碼不能含任何 datatype 相關的運算。

**可能的觀察（不是預定結果）**：

- M = 1、q-like、P = 4 時，每個 worker 的工作量小（2048 × 512 個乘加，DERIVED），Spawn 每次建立、pin、join 3 個 threads 的成本可能占單次延遲的很大部分；Pool 只有喚醒與完成同步，可能較快。
- 但 Pool 的 blocking wait（mutex＋condvar）喚醒也有成本，而且取決於你選的通知方式；在某些平台上兩者可能相當。
- E2a 中 R = 1 時，Pool 的 setup（建立 workers）與 teardown 也算在 `sequence_total_v1` 內，Pool 不一定贏；R = 256 時攤提比較充分。
  三個 R **只描述攤提趨勢**，不推算 break-even R。

---

## 2. 上下游與相依

```
 C1 affinity／CallerPlacement ──► 所有 executor 的 start()；runner 的 S0／Q1、T3／Q10；A 的 Spawn
        ▼
 C2a executor 基底（狀態機、前置檢查、owner 記錄）＋Direct＋worker_start＋empty job＋fault hooks
        │    ◄── B2 的 make_plan／validate_plan、A 的 validate_job（前置檢查第 4 步）
        ├──► A 的 Spawn（WP-C2b，使用 worker_start 與 fault hooks；你審查）
        ├──► C3 Pool
        ├──► A3 operator 的整合測試（最早只用 Direct）
        └──► E0-U-MAT-10 (c)：set_fault_plan 設定 Core 的 test-only bridge（A 協調、B 讀取）
 C3 Pool ──► E1、E3 的 runtime；E2／E2a；C5
 C4 tests ──► E0 gate
 C5 run_sequence_cell ◄── A3 operator、C3 Pool；──► E2a、E0-I-SCOPE-04、E0-I-REL-02
```

**現在就能做（不需等人）**：C1 全部；C2a 的狀態機、Direct、worker helper、fault hooks 的程式碼；用 `tests/support/probe_job.hpp`
的 ProbeJob 寫 executor 測試（它不需要任何 kernel）。

**之後**：executor 測試需要合法的 plan（B2 的 `make_plan`）與 `validate_job`（A）；E0-S-REPEAT-01 的 FP32／W8A8 部分要 B3、A2；
C5 要 A3 與 C3；RQ2 分析要 B5 與 formal 資料。

**和 A 的協調（Spawn）**：A 不會修改你的 `worker_start.*`、`executor.cpp`、`fault_injection.*`、`pool.cpp`。你要先讓下列介面穩定，A 才能開始：

1. `start_pinned_worker` 的語意：pin 失敗時回傳什麼 `Status`、thread 是否已存在、由誰 join。
2. 是否提供 Spawn 需要的 start barrier／abort 支援，或由 A 在 worker body 內自行處理。
3. `fail_thread_create_at`／`fail_worker_pin_at` 的計數方式（從 `set_fault_plan` 之後第 0 次還是第 1 次算起），以及 `live_worker_threads()` 是否計入 Spawn 的 threads。目前 header 只寫「k-th」「r-th」，**UNCONFIRMED**，請寫進 helper 的註解。
4. Spawn 如何接上你的基底狀態機與前置檢查順序（繼承、組合或共用函式由你決定）。

---

## 3. 提供給你的 API（精確簽章）

以下簽章逐字取自目前的 headers；契約見 [API.md](../contracts/API.md) C4.1–C4.2。

### 3.1 Affinity（你實作；`include/cpulp/affinity.hpp`；API C4.1）

```cpp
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

class CallerPlacement {
 public:
  CallerPlacement() noexcept = default;
  CallerPlacement(const CallerPlacement&) = delete;
  CallerPlacement& operator=(const CallerPlacement&) = delete;
  ~CallerPlacement();
  Status acquire(const CpuMap& map, std::size_t participants) noexcept;
  Status release() noexcept;
  bool acquired() const noexcept;
  const CpuSet& original_allowed() const noexcept;
  const CpuMap& map() const noexcept;
  pthread_t owner_thread() const noexcept;
  int caller_observed_cpu() const noexcept;          // -1 when not acquired
 private:
  bool acquired_ = false;
  CpuSet original_{};
  CpuMap map_{};
  pthread_t owner_{};
  int observed_cpu_ = -1;
};
```

| 函式 | 規則 | 錯誤 |
|---|---|---|
| `validate_cpu_map` | 不重複、每個都在 `allowed` 內、`map.size >= participants_needed` | `kAffinityInvalidMap` |
| `pin_current_thread_and_verify` | 對**目前 thread** 設定單一 CPU 並回讀；`observed` 寫回讀到的 mask | 設定失敗 `kAffinitySetFailed`；回讀不是該單一 CPU → `kAffinityVerifyFailed` |
| `parse_cpu_map` | 例如 `"0,2,4,6"`；重複、負值、空字串 → 錯誤（E0-U-AFF-01） | 錯誤碼契約未逐字規定；與 A 確認後寫在 REVIEW.md |
| `format_cpu_set` | 輸出可再被解析（round-trip，E0-U-AFF-05） | 緩衝區太小等 |
| `CallerPlacement::acquire` | 在呼叫它的 thread（owner）上：(1) 保存原 mask；(2) `validate_cpu_map(map, 原 mask, participants)`；(3) pin 到 `map.cpu[0]` 並回讀。任一步失敗：已改變的 mask 恢復後才返回，物件保持未 acquired | `kAffinity*` |
| `release` | 恢復原 mask 並回讀；重複呼叫為成功 no-op；只能由 owner thread 呼叫 | 非 owner → `kWrongThread`；恢復失敗 → `kAffinityRestoreFailed` |
| `~CallerPlacement` | 未 acquired／已 release → 無動作；仍 acquired 且目前 thread 是 owner → `release()`，失敗則 `fail_stop`；仍 acquired 但不是 owner → `fail_stop` | — |

Linux 的實作會用到 `pthread_getaffinity_np`／`pthread_setaffinity_np`（或 `sched_*` 系列）與 `cpu_set_t`（CMake 已定義 `_GNU_SOURCE`）。
**所有回傳值都要檢查**，並把 errno／回傳碼放進 `Status::sys_errno`。

**WSL2 與一般 Linux 的差異**：WSL2 上 pinning 的語意與實體拓撲不一定和原生 Linux 相同（SMT sibling、VM 的 vCPU 對應等都可能不同）。
WP-C1 的驗收要求在 WSL2 開發機與至少一台原生 Linux（若可取得）PASS，限制寫在 REVIEW.md。

### 3.2 Executor（你實作基底、Direct、Pool；`include/cpulp/executor.hpp`；API C4.2）

```cpp
enum class ExecutorKind : std::uint8_t { kDirect, kSpawn, kPool };
enum class AffinityPolicy : std::uint8_t {
  kPinAndVerify,      // the only setting allowed for formal and E0
  kNoPinDiagnostic    // diagnostic mode only; raw data must flag it
};

struct ExecutorConfig {
  ExecutorKind kind = ExecutorKind::kDirect;
  std::size_t capacity = 1;          // participants incl. caller; Direct must be 1
  AffinityPolicy affinity = AffinityPolicy::kPinAndVerify;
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

struct WorkerAffinityReport {
  std::size_t workers = 0;           // Pool: at start; Spawn: last run
  std::array<int, kMaxParticipants> worker_requested_cpu{};  // index r = participant r (r >= 1)
  std::array<int, kMaxParticipants> worker_observed_cpu{};   // read-back single CPU; -1 on failure
};

class Executor {
 public:
  virtual ~Executor() = default;
  virtual ExecutorKind kind() const noexcept = 0;
  virtual std::size_t capacity() const noexcept = 0;
  virtual const char* wait_policy() const noexcept = 0;  // "none" | "spawn_start_barrier_v1+join" | "blocking_condvar_v1"
  virtual const char* sync_impl_id() const noexcept = 0; // e.g. "pool_percv_v1"; written to raw data
  virtual Status start(const CallerPlacement& placement) noexcept = 0;
  virtual Status run(const ComputeJob& job, ExecutionInfo* info) noexcept = 0;
  virtual Status stop() noexcept = 0;
  virtual const WorkerAffinityReport& worker_affinity_report() const noexcept = 0;
};

Status make_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;
```

**狀態機與 owner 綁定**（API C4.2）：

```
Created ──start(placement) 成功──► Ready ──run()* ──► Ready ──stop()──► Stopped
   │                                                              ▲
   └──start() 失敗（已 join 所有已建 threads）────────────────────┘
任何無法證明 quiescence 的情況 ──► Poisoned → fail_stop()
在 Ready 狀態被解構 ──► fail_stop()
```

- `start(placement)` **成功**時記錄 `placement.owner_thread()` 為 owner，之後不變；失敗時不記錄。沒有 Stopped → Ready。
- `run()` 前置檢查順序（先檢查者優先）：

| 順序 | 條件 | 回傳 |
|---|---|---|
| 1 | 已記錄 owner，且呼叫者不是 owner（`pthread_equal`） | `kWrongThread` |
| 2 | Created；或 `start()` 失敗後／已 `stop()` | `kExecutorNotStarted`；`kExecutorStopped` |
| 3 | owner 重入（例如在 region 0 內再呼叫 `run`） | `kBusy` |
| 4 | `validate_job` 失敗；`active_p > capacity`；Direct 收到 `active_p != 1` | `kInvalidArgument`／`kInvalidPlan` |

  前置檢查錯誤保證 `run()` 沒有修改輸出。沒有 owner 時，`stop()` 是成功的 no-op、不改狀態；有 owner 時非 owner 呼叫 `stop()` → `kWrongThread`。
- `make_executor` 只配置物件（`new (std::nothrow)`，失敗 → `kAllocationFailed`），不建 thread、不改 affinity。目前它會透過內部工廠分派：

```cpp
// src/runtime/executor_impl.hpp — internal (not public API). C may restructure these internals freely.
namespace cpulp::detail {
Status create_direct_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;  // WP-C2a
Status create_spawn_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;   // WP-C2b (A)
Status create_pool_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;    // WP-C3
}
```

  `create_spawn_executor` 的定義在 A 的 `spawn.cpp`。這個檔案（`executor_impl.hpp`）屬於你；若要改它的形狀，先和 A 對齊，因為 Spawn 會依賴它。

**解構政策**：基底解構子 `= default`，不做 cleanup、不呼叫 virtual 函式。Derived 解構子：Created／Stopped／start 失敗後 → 只釋放自己的同步物件；
Ready → `fail_stop("executor destroyed while Ready")`；Poisoned → `fail_stop`。owner 必須在釋放任何借用資料**之前** `stop()` 並確認 OK。

### 3.3 Direct 與 empty job

- Direct：`capacity` 必須為 1；`start()` 只驗證 placement 與 owner；`run()` 由 caller 直接呼叫 `job.fn(job.ctx, plan.regions[0])`；`wait_policy()` 為 `"none"`、`sync_impl_id()` 為 `"none"`。
- `ComputeJob make_empty_job(const PartitionPlan* plan) noexcept;`（`src/runtime/empty_job.cpp`）：`kind = JobKind::kEmpty`、`ctx` 可為 nullptr；每個 participant 執行 no-op region，供 `runtime_empty_v1` 使用。

### 3.4 Worker 啟動 helper（你設計；內部，不是凍結的 public ABI）

```cpp
// src/runtime/worker_start.hpp — WP-0 placeholder signature; C may change it.
namespace cpulp::detail {
struct WorkerStartRequest {
  void* (*entry)(void*) = nullptr;   // worker body, run after pin + verify succeeded
  void* arg = nullptr;
  int cpu = -1;                      // map.cpu[r]
  const CpuSet* allowed = nullptr;   // the placement's saved original mask
};
Status start_pinned_worker(const WorkerStartRequest& request, pthread_t* out) noexcept;
}
```

目的：建立一個 worker thread，**在 thread 內**把自己 pin 到 `cpu` 並回讀（合法性以 placement 保存的原 mask 判斷，不依賴繼承的單 CPU mask），
回報 ready。Spawn（A）與 Pool（你）共用。它是內部介面，可以改；改了要通知 A。

### 3.5 Fault injection 與觀測 hooks（你實作；只在 `CPULP_FAULT_INJECTION=ON`）

```cpp
// src/runtime/fault_injection.hpp — internal test-only interface (05 §5.1)
namespace cpulp::testing {
struct FaultPlan {
  int fail_thread_create_at = -1;   // k-th pthread_create returns EAGAIN (-1 = off)
  int fail_worker_pin_at = -1;      // r-th worker pin fails
  bool fail_caller_restore = false;
  bool fail_aligned_alloc = false;  // Matrix::allocate posix_memalign failure (E0-U-MAT-10)
};
void set_fault_plan(const FaultPlan& plan) noexcept;
void clear_fault_plan() noexcept;
std::size_t live_worker_threads() noexcept;   // executor-created threads still alive

pthread_t worker_thread_handle(const Executor& executor, std::size_t r) noexcept;
std::size_t worker_job_access_count(const Executor& executor, std::size_t r) noexcept;
void reset_worker_job_access_counts(const Executor& executor) noexcept;
}
```

- `dev-debug`、`dev-asan`、`dev-tsan` 的 `CPULP_FAULT_INJECTION` 為 ON；`trace`、`release-*` 為 OFF（`fault_injection.cpp` 不會被編入）。正式 build 的 `build_info.json` 必須是 `fault_injection: false`。
- `worker_job_access_count(r)`：worker r 在一次 `run()` 中讀取 `job.ctx` 或 `job.plan` 指標的次數，由 executor 在讀取這兩個欄位的**唯一位置**累加；inactive worker 必須為 0（E0_TESTS §5.1）。
- `fail_aligned_alloc`：設定 Core 層的 test-only bridge（E0-U-MAT-10 (c)）。A 協調 bridge 的放置；你的 setter 設定與清除它；B 在 `Matrix::allocate` 讀取；你和 B 以 MAT-10 (c) 對照測試兩端。**目前尚未實作**。

### 3.6 E2a driver（你實作；`src/bench/sequence.hpp`，bench 內部 API）

```cpp
namespace cpulp::bench {
Status run_sequence_cell(const ConfigRow& row, const SessionContext& session,
                         const BlockInputs& inputs, std::uint32_t sequence_index,
                         std::int64_t execution_order, std::vector<SampleRecord>* out);
}
```

- 每個 execution-order entry 呼叫**一次**（一個 sequence）；一個 E2a replicate = 18 cells × 3 = 54 次呼叫；不要在函式內迴圈 `row.timed`（header 註解原文）。
- 內容：BENCHMARK §2.6 的 Q1–Q10，t0／t1 的位置完全照契約；失敗清理；untimed replay。bench 內部函式**不是** `noexcept`（API C6）。

---

## 4. 依 Work Package 的 TODO

### 4.1 WP-C1 Affinity＋CallerPlacement — 先做

| | 內容 |
|---|---|
| 現有 | `src/runtime/affinity_linux.cpp`：15 個 stub（7 個自由函式、`~CallerPlacement`、`acquire`、`release`、5 個 accessors）；`tests/unit/affinity_test.cpp`（E0-U-AFF-01～07） |
| 驗收 | AFF-01～07 在 `dev-debug`、`dev-asan`、candidate PASS；WSL2 與原生 Linux（若可取得）的限制寫在 REVIEW.md |

### 4.2 WP-C2a Executor 基底＋Direct＋worker helper＋fault hooks

| | 內容 |
|---|---|
| 現有 | `src/runtime/executor.cpp`（`make_executor`）、`worker_start.cpp`（`start_pinned_worker`）、`direct.cpp`（`create_direct_executor`）、`empty_job.cpp`（`make_empty_job`）、`fault_injection.cpp`（6 個 stub）；`executor_impl.hpp`、`worker_start.hpp`、`fault_injection.hpp` |
| 驗收 | **最先交付**：解鎖 A3 的整合測試、M2 垂直切片、A 的 Spawn 與你的 Pool。Direct 版本的 COVER-01～03、AFF-01、AFF-03、SHUT-02～03、SHUT-06～07、BUSY-01～02；worker helper 的單元測試 |

### 4.3 WP-C3 Persistent Blocking Pool

| | 內容 |
|---|---|
| 現有 | `src/runtime/pool.cpp`（`create_pool_executor`） |
| 新建 | `docs/process/pool_sync_note.md`（同步說明；TSV 已列 reviewer A、B）；需要時 `tests/integration/pool_*_test.cpp`（TSV 已預留，屬你） |
| 驗收 | COVER-01～04、M1-01、AFF-01～04 的 Pool 部分、REPEAT-01、FAULT-01～02、SHUT-01、SHUT-04～07、TSAN-01 全部 PASS（含 ASan）；TSan 若可用必須 PASS；附 synchronization note；`sync_impl_id` 登錄於 DF-05 |

**Pool 必須滿足的規範性語意**（API C4.2；不是實作指定）：

1. worker r（1 ≤ r < capacity）在整個 Pool 生命週期是固定的一個 OS thread，固定 pin 在 `map.cpu[r]`；每次 `run()` 的 region r 由 worker r 執行，region 0 由 caller 執行。
2. **不得依賴「signal N 次剛好喚醒 workers 1…N」**：POSIX condvar 不保證喚醒哪一個，也可能 spurious wakeup。允許：(a) 每個 worker 一個 condition variable；或 (b) 共用 condvar＋`pthread_cond_broadcast`，每個 worker 醒來後用 predicate 判斷「generation 已前進**且**自己的 r < `active_p`」。兩者都必須以 predicate 迴圈處理 spurious wakeup。
3. Inactive workers 可以被喚醒、可以讀 executor 自有的控制欄位（generation、`active_p`、shutdown），但**不得**讀 `job.ctx`、`job.plan` 或任何借用 buffer，也不得執行 region、不得遞減完成計數。
4. 只有 active workers 遞減完成計數；caller 做完 region 0 後等待計數歸零；`run()` 返回時建立 happens-before：worker 讀到的是本次 job，caller 看到全部輸出，之後沒有 worker 再引用 job。
5. `stop()`：設 shutdown → 喚醒**全部**（含從未分到工作的）→ join 每個已建 thread；重複呼叫為 no-op。join 完成前不得讓 caller 釋放任何 buffer（呼叫端的順序：`stop()` → 釋放 → `placement.release()`）。
6. `start()` 部分失敗：喚醒並 join 已建 workers，回傳錯誤，物件進入 Stopped；caller mask 不受影響。
7. lock／condvar／join 失敗而無法證明停止 → Poisoned → `fail_stop()`，不返回、不釋放可能仍被使用的 buffer。
8. generation 為 64-bit 單調遞增；理論上耗盡前回傳 `kGenerationExhausted`。
9. `wait_policy()` = `"blocking_condvar_v1"`；`sync_impl_id()` 例如 `"pool_percv_v1"` 或 `"pool_broadcast_v1"`，寫進每筆 raw data。

**Synchronization note 要寫的內容**：mutex／condvar 的數量與保護範圍、每個 wait 的 predicate、選用的通知方式及理由、
job 發布 → worker 讀取 → 完成 → caller 返回的 happens-before 論證、inactive workers 不觸碰借用資料的理由、shutdown 時如何確保每個 worker 都被喚醒。

### 4.4 WP-C4 壓力測試與跨 executor 整合測試

| | 內容 |
|---|---|
| 現有 | `tests/integration/executor_test.cpp`（8 個 cases：COVER-01～04、M1-01、AFF-01、AFF-03、AFF-04）；`tests/stress/runtime_stress_test.cpp`（16 個 cases）；`tests/stress/tsan_test.cpp`（TSAN-01） |
| 已移出 | E0-I-AFF-02、E0-S-REPEAT-02、E0-S-FAULT-03 移到 A 的 `tests/integration/spawn_test.cpp`（Spawn 專屬）；你審查 |
| 驗收 | `dev-debug`、`dev-asan` PASS；`dev-tsan` PASS 或依 E0_TESTS §7.3 waiver |

跨 executor 的 cases（COVER、M1、AFF-01／03／04、SHUT、BUSY…）由你撰寫，並用參數跑 Direct、Spawn、Pool。
Spawn 參數組要等 A 的 Spawn 完成；Pool 參數組要等你的 Pool。整個 ID 只有在所有參數組都能執行並通過時才 PASS；
任一參數組依賴的 executor 仍是 stub 時，case 回報 NOT_RUN（`CPULP_REQUIRE_IMPLEMENTED`），不能只跑已完成的部分就寫 PASS。

### 4.5 WP-C5 E2a Sequence Driver＋RQ2

| | 內容 |
|---|---|
| 現有 | `src/bench/sequence.cpp`（stub：`run_sequence_cell`）；`tests/integration/scope_test.cpp` 的 E0-I-SCOPE-04；`tests/integration/release_test.cpp` 的 E0-I-REL-02 |
| 新建 | `analysis/rq2/*`（目前沒有追蹤的檔案；reviewer B） |
| 驗收 | trace 證明恰好 R 次呼叫與正確的 timer 邊界 |

### 4.6 審查 A 的 Spawn（WP-C2b）

審查重點：每次 `run()` 的 thread 建立／pin／start barrier／join；第 k 次建立或任一 pin 失敗時 abort、喚醒、join **全部**已建 threads、
caller 不執行 region 0、executor 仍為 Ready；沒有每次呼叫的 heap 配置（OS thread 除外）；`threads_created == threads_joined == active_p − 1`；
`active_p == 1` 的 fast path；前置檢查順序與你的基底一致；`wait_policy()` = `"spawn_start_barrier_v1+join"`、`sync_impl_id()` = `"none"`。

---

## 5. 固定契約 vs 你的自由

| 固定 | 你可以自己決定 |
|---|---|
| Public header 的簽章（`affinity.hpp`、`executor.hpp`） | `executor_impl.hpp`、`worker_start.hpp`、基底類別的內部結構（通知 A） |
| 狀態機、前置檢查順序、owner 綁定、解構政策 | 狀態的表示方式（enum、旗標…） |
| Pool：固定 worker↔region↔CPU 對應；blocking wait；predicate 迴圈；inactive workers 不碰 job；只有 active workers 遞減；shutdown 喚醒全部並 join | mutex／condvar 的數量與配置、通知方式 (a) 或 (b)、slot 佈局、完成計數的實作；以 `sync_impl_id` 記錄並在 pilot 前凍結 |
| 所有 `pthread_*`／affinity 回傳值都檢查；失敗時 join 每個已建 thread | `Status::site` 字串 |
| `run()`、Pool 熱路徑不配置記憶體；控制區塊在 `start()` 預先配置 | 預先配置的資料結構形狀 |
| E2a 的 Q1–Q10 序列與 t0／t1 位置 | driver 的內部函式切分 |
| 不准 busy-wait 取代 blocking wait（研究對象是 blocking-wait Pool） | — |

---

## 6. 手算範例

### 6.1 CPU map 驗證

假設 caller 原本的 allowed mask = {0, 1, 2, 3, 4, 5, 6, 7}，P = 4：

| CPU map | 結果 | 理由 |
|---|---|---|
| `"0,2,4,6"` | OK；caller pin 到 0，`caller_observed_cpu() == 0` | 不重複、都在 allowed、長度 4 |
| `"0,2,4,6"`，但 allowed = {0, 1, 2, 3} | `kAffinityInvalidMap`；caller mask 不變、沒有建立 thread（E0-S-FAULT-05） | 4、6 不在 allowed |
| `"0,0,1,2"` | `kAffinityInvalidMap`（`parse_cpu_map` 也可能先拒絕重複，E0-U-AFF-01） | 重複 |
| `"0,2,4"` | `kAffinityInvalidMap` | 長度 3 < P = 4 |

`release()` 之後回讀的 mask 必須等於 acquire 前保存的 {0, …, 7}（E0-I-AFF-03）。

### 6.2 Pool：active 與 inactive workers

capacity = 4、CPU map `"0,2,4,6"`、shape M = 8、N = 2、N 分工、P = 4 → `active_p = min(4, 2) = 2`：

| participant | 誰 | region（n 範圍） | CPU | 這次 `run()` 要做的事 |
|---|---|---|---|---|
| 0 | caller | [0, 1) | 0 | 執行 region 0，然後等完成計數歸零 |
| 1 | worker 1 | [1, 2) | 2 | 執行 region 1，遞減完成計數 |
| 2 | worker 2 | — | 4 | 可以被喚醒、可以讀 generation／`active_p`；**不得**讀 `job.ctx`／`job.plan`；access count = 0 |
| 3 | worker 3 | — | 6 | 同 worker 2 |

完成計數的初值 = `active_p − 1` = 1。同一個 Pool 下一次改用 M = 8、M 分工、P = 4 的 plan：`active_p = 4`，每個 worker 各做 2 列，完成計數初值 = 3。

**generation 的時間線**（說明 predicate 為什麼要同時檢查兩件事）：

| 時間 | 事件 | worker 2 醒來時看到的 | worker 2 應該 |
|---|---|---|---|
| t1 | caller 發布 job #1（generation 0 → 1，`active_p` = 2） | generation 前進，但 2 ≥ `active_p` | 記下 generation = 1，回去等，不碰 job |
| t2 | spurious wakeup | generation 仍是 1（沒有新 job） | 回去等 |
| t3 | caller 發布 job #2（generation → 2，`active_p` = 4） | generation 前進且 2 < `active_p` | 讀 job、執行 region 2、遞減計數 |
| t4 | `stop()`：設 shutdown 並喚醒全部 | shutdown | 離開，被 join |

### 6.3 三種 executor 一次呼叫的 `ExecutionInfo`（P = 4、`active_p` = 4）

| | `threads_created` | `threads_joined` | `generation` | `wait_policy()` |
|---|---|---|---|---|
| Direct（只能 P = 1、`active_p` = 1） | 0 | 0 | 0 | `"none"` |
| Spawn（A 實作） | 3 | 3 | 0 | `"spawn_start_barrier_v1+join"` |
| Pool（第 n 次 run） | 0 | 0 | n | `"blocking_condvar_v1"` |

M = 1 的 M 分工 plan 交給 capacity 4 的 Spawn／Pool：`active_p = 1`，Spawn `threads_created = 0`、Pool 沒有 worker 執行任何 region（E0-I-M1-01）。

### 6.4 E2a 的 18 cells

| dtype | cell | R |
|---|---|---|
| fp32、w8a8 | `direct-none-p1`、`spawn-n-p4`、`pool-n-p4` | 1、16、256 |

例：`q-m1-fp32-pool-n-p4-seq-r16`（`configs/generated/e2a_cells_v1.tsv`）。2 × 3 × 3 = 18；每個 block 每個 cell 至少 3 個完整 sequences，6 個 blocks，無 warmup。
輔助估計 $\hat L(R) = S + R \cdot t + F$ 的 counterpart 是主矩陣的 `q-m1-<dtype>-direct-none-p1-op`、`q-m1-<dtype>-spawn-n-p4-op`、`q-m1-<dtype>-pool-n-p4-op`
（BENCHMARK §7.5；Direct1 的 counterpart 是 P = 1，主矩陣沒有 Direct P = 4）。

---

## 7. 測試契約（你的 E0 IDs）

Registry 中 `owner` 為 C 的 IDs 共 34 個（分工調整前是 37 個；3 個 Spawn 專屬 cases 已移給 A）。

| E0 ID | 白話 | 執行檔 | Required variants | 什麼時候才可能真的 PASS |
|---|---|---|---|---|
| E0-U-AFF-01 | `parse_cpu_map`：合法、重複、負值、空字串 | `affinity_test` | dev-debug、dev-asan、candidate | C1 |
| E0-U-AFF-02 | `validate_cpu_map`：重複、不在 allowed、長度不足 → `kAffinityInvalidMap` | `affinity_test` | 同上 | C1 |
| E0-U-AFF-03 | save → pin 到 allowed 中第一顆 → 回讀 → restore → 回讀 | `affinity_test` | 同上 | C1 |
| E0-U-AFF-04 | pin 到不在 allowed 的 CPU：失敗且 mask 不變 | `affinity_test` | 同上 | C1 |
| E0-U-AFF-05 | `format_cpu_set` round-trip | `affinity_test` | 同上 | C1 |
| E0-U-AFF-06 | `CallerPlacement` acquire／release／重複 release／非法 map／非 owner release（`kWrongThread`） | `affinity_test` | 同上 | C1 |
| E0-U-AFF-07 | `CallerPlacement` 解構的 death tests | `affinity_test` | 同上 | C1 |
| E0-I-COVER-01 | ProbeJob，M／N、不整除、`requested_p > L`：coverage 恰為 1 | `executor_test` | dev-debug、dev-asan、candidate | **共用**：Direct＋Spawn（A）＋Pool，以及 B2 |
| E0-I-COVER-02 | region 0 由 owner thread 執行，其他 region 都不是 caller | `executor_test` | 同上 | 共用 |
| E0-I-COVER-03 | `run()` 返回後立刻讀 coverage：全部完成 | `executor_test` | 同上 | 共用 |
| E0-I-COVER-04 | 實際的 worker→region→CPU 對應；Pool 100 次 job 都是同一個 thread；inactive workers access count = 0 | `executor_test` | 同上 | 共用（Pool 部分需要觀測 hooks） |
| E0-I-M1-01 | M = 1 的 kM plan 交給 Spawn／Pool：`active_p = 1`，沒有 worker 做事 | `executor_test` | 同上 | Spawn（A）＋Pool |
| E0-I-AFF-01 | acquire 與每個 executor `start()` 後：caller = `cpu[0]`；Pool workers = `cpu[r]` | `executor_test` | 同上 | C1＋三種 executor |
| E0-I-AFF-03 | `stop()` 後 caller 仍在 `cpu[0]`；`release()` 後恢復原 mask | `executor_test` | 同上 | 共用 |
| E0-I-AFF-04 | 各失敗路徑後依序 `stop()`、`release()`：mask 恢復，恢復失敗必須回報 | `executor_test` | 同上 | 共用＋fault hooks |
| E0-I-SCOPE-04 | `sequence_total_v1` 的 R = 1、R = 3：事件順序完全符合 Q1–Q10 | `scope_test` | trace | C5＋A3＋runner 的 trace 埋點 |
| E0-I-REL-02 | formal candidate 對 18 個 E2a cells 各跑 1 個 sequence＋replay | `release_test` | candidate | 全部核心完成、reference platform |
| E0-S-REPEAT-01 | 同一個 Pool（capacity 8）連續 1,000 個 jobs，交替 shape／dtype／partition／`active_p`／輸入／輸出 | `runtime_stress_test` | dev-debug、dev-asan | Pool＋B3、A2 的 kernels 與 oracles |
| E0-S-UAR-01 | 每次 job args 與 plan 都在新的 heap 配置，`run()` 後立刻釋放，1,000 次：ASan 沒有 use-after-free | `runtime_stress_test` | dev-asan | 三種 executor |
| E0-S-FAULT-01 | Pool `start()` 第 k 次 `pthread_create` 失敗：已建 threads 全部 join、Stopped、caller mask 未被改變 | `runtime_stress_test` | dev-debug、dev-asan | Pool＋fault hooks |
| E0-S-FAULT-02 | Pool `start()` 第 r 個 worker pin 失敗 → `kAffinitySetFailed` | `runtime_stress_test` | 同上 | 同上 |
| E0-S-FAULT-04 | caller restore 注入失敗 → `kAffinityRestoreFailed`；benchmark 層級結束 session（runner W1，A） | `runtime_stress_test` | 同上 | C1 hook＋runner W1 |
| E0-S-FAULT-05 | 真實的 affinity 失敗（map 含不在 allowed 的 CPU）：acquire 失敗、mask 不變、沒有 thread | `runtime_stress_test` | 同上 | C1 |
| E0-S-FAULT-06 | W8A8 operator 在 scale scan 失敗後，executor 仍 Ready，下一次正確 | `runtime_stress_test` | 同上 | A3＋executor |
| E0-S-SHUT-01 | 100 個**新的** executor 物件各自 start／stop／destroy：沒有洩漏 | `runtime_stress_test` | 同上 | 三種 executor |
| E0-S-SHUT-02 | `stop()` 兩次：第二次成功 no-op | `runtime_stress_test` | 同上 | 共用 |
| E0-S-SHUT-03 | stop 後 run、start 前 run、非 owner 在 start 前 run、start 失敗後 run／stop 的回傳碼 | `runtime_stress_test` | 同上 | 共用 |
| E0-S-SHUT-04 | Pool 只用過 `active_p = 1` 就 stop：所有 workers 被喚醒並 join | `runtime_stress_test` | 同上 | Pool |
| E0-S-SHUT-05 | death test：Pool 在 Ready 被解構（owner 與非 owner）→ SIGABRT、`executor destroyed while Ready` | `runtime_stress_test` | 同上 | Pool |
| E0-S-SHUT-06 | Stopped、Created、start 失敗後三種狀態解構三種 executor：正常結束、沒有洩漏 | `runtime_stress_test` | 同上 | 三種 executor |
| E0-S-SHUT-07 | `run_config` 在 S4、validation、timed 中途失敗：先 stop 再釋放再 release | `runtime_stress_test` | 同上 | runner W2（A）＋executor |
| E0-S-BUSY-01 | region 0 內重入 `run()` → 內層 `kBusy`、外層正常完成 | `runtime_stress_test` | 同上 | 共用 |
| E0-S-BUSY-02 | 非 owner 在閒置與忙碌時呼叫 `run`／`stop` → `kWrongThread` | `runtime_stress_test` | 同上 | 共用 |
| E0-S-TSAN-01 | `dev-tsan`：tiny jobs 的 REPEAT-01、SHUT-01、FAULT-01、COVER-04：沒有 data race | `tsan_test` | dev-tsan | Pool＋共用；TSan 無法執行時標 NOT_RUN 並依 §7.3 waiver，**不得**標 PASS |

**A 的 Spawn 專屬 cases**（你審查，不是你撰寫）：E0-I-AFF-02、E0-S-REPEAT-02、E0-S-FAULT-03，都在 `spawn_test`。
注意：`ctest -R '^E0-S-'` 仍會列出 REPEAT-02 與 FAULT-03（registry label 仍是 `stress`），它們的執行檔是 A 的 `spawn_test`。

**PASS 的判讀規則**：至少一個 check；別人的 stub → `CPULP_REQUIRE_IMPLEMENTED` → NOT_RUN；共用 ID 的部分完成只算元件檢查；
NOT_RUN **永遠不是 PASS**。Watchdog 只把「卡住」轉成 FAIL（預設 60 秒），不是同步手段。目前 Starter 的 33 passed／101 skipped 只是環境一致性的例子。

---

## 8. 指令（WSL2 Ubuntu，在 repo 根目錄執行）

```bash
export CPULP_ARTIFACTS_ROOT="$HOME/cpulp-artifacts"
cmake --preset dev-debug
cmake --build --preset dev-debug -j
ctest --preset dev-debug -R '^E0-U-AFF-' --output-on-failure
ctest --preset dev-debug -R '^E0-I-(COVER|M1)-|^E0-I-AFF-0[134]$' --output-on-failure
ctest --preset dev-debug -R '^E0-S-' -E '^E0-S-(REPEAT-02|FAULT-03)$' --output-on-failure
```

數量（`ctest -N` 核對）：AFF 7；executor 共用 8；stress（排除 A 的 2 個）17，含 `E0-S-TSAN-01`（它在 `dev-debug` 下也會被列出，但 registry 只要求 `dev-tsan`）。
實作完成前顯示 *Skipped*；**Skipped 不算 PASS**。

直接執行單一 case：

```bash
build/dev-debug/bin/tests/affinity_test --list
build/dev-debug/bin/tests/executor_test --list
build/dev-debug/bin/tests/runtime_stress_test --case E0-S-SHUT-05 --variant dev-debug
```

ASan、TSan、trace、release：

```bash
cmake --preset dev-asan && cmake --build --preset dev-asan -j && ctest --preset dev-asan -R '^E0-(U-AFF|I-COVER|I-M1|I-AFF|S)-'
cmake --preset dev-tsan && cmake --build --preset dev-tsan -j && ctest --preset dev-tsan -L tsan --output-on-failure
cmake --preset trace && cmake --build --preset trace -j && ctest --preset trace -R '^E0-I-SCOPE-04$'
cmake --preset release-portable && cmake --build --preset release-portable -j && ctest --preset release-portable -R '^E0-(U-AFF|I-COVER|I-M1|I-AFF)-'
```

`dev-tsan` 的 tests 已自動以 `setarch <arch> -R` 執行（WSL2 kernel 6.6＋GCC 11 的 TSan 需要關閉 ASLR；不需要改系統設定）。
Sanitizer binary 永遠不用於計時；正式量測只用 `release-*` 的 formal candidate。

範圍檢查：

```bash
python3 -B scripts/check_responsibilities.py --wp WP-C3 --files src/runtime/pool.cpp docs/process/pool_sync_note.md
python3 -B scripts/check_responsibilities.py --wp WP-C2a --files src/runtime/executor.cpp src/runtime/worker_start.cpp src/runtime/worker_start.hpp src/runtime/direct.cpp
```

---

## 9. 交付物、審查清單、除錯、teach-back

**每個 WP 交付**：patch（或 bundle／PR）＋ `REVIEW.md` ＋ CTest log（`dev-debug`、`dev-asan`，runtime 另加 `dev-tsan`；無法執行時寫明原因）；
C3 另附 `docs/process/pool_sync_note.md`；C1 附 WSL2／原生 Linux 的限制。

**Reviewer（A；Pool 另加 B）會檢查**

- [ ] 所有 `pthread_*`、affinity 回傳值都有檢查，錯誤放進 `Status`（含 `sys_errno`）
- [ ] 任何失敗路徑都 join 每個已建 thread；沒有 detach
- [ ] 每個 condvar wait 都在 predicate 迴圈內；沒有依賴喚醒次數或順序
- [ ] Inactive workers 不碰 `job.ctx`／`job.plan`；只有 active workers 遞減完成計數
- [ ] `run()` 與 Pool 熱路徑沒有 heap 配置；控制區塊在 `start()` 配置
- [ ] 前置檢查順序、owner 綁定、狀態機與解構政策完全符合 API C4.2
- [ ] Executor 內沒有任何 datatype 相關運算；只呼叫 `job.fn`
- [ ] 跨 executor 的 cases 在某個 executor 仍是 stub 時回報 NOT_RUN，不是 PASS

**常見失敗與除錯**

| 症狀 | 可能原因 |
|---|---|
| 偶發 hang、watchdog FAIL | wait 沒有 predicate；signal 在 waiter 進入 wait 之前送出（lost wakeup）；shutdown 沒有喚醒從未分到工作的 workers |
| COVER-01 的 coverage = 2 | 同一個 worker 對同一個 generation 執行兩次（spurious wakeup 後沒有重查 generation） |
| COVER-04 (d) access count ≠ 0 | inactive worker 在判斷 `r < active_p` 之前就讀了 `job.plan` |
| TSan 報 data race | generation、`active_p`、job 指標在 lock 外讀寫；或完成計數不是在同一個 mutex 下（或 atomic）更新 |
| ASan 報 heap-use-after-free（UAR-01） | `run()` 在最後一個 worker 完成前返回；或 worker 完成後仍讀 job |
| SHUT-05 出現 "pure virtual method called" | 在基底解構子中呼叫了 `stop()` |
| WSL2 上 pin 成功但 `sched_getcpu()` 不符 | VM／WSL 的 CPU 對應限制；先確認 allowed mask，再記錄在 REVIEW.md |

**10 分鐘 teach-back 題目**（合併前對 A、B 講解）

1. 為什麼 workers 要用 caller 的「原」mask 判斷合法性，而不是繼承的單 CPU mask？WSL2 的限制是什麼？
2. 說明 `run()` 前置檢查的順序與理由；為什麼 `kWrongThread` 優先於 `kBusy`？
3. 逐步說明 Pool 從 job 發布到 caller 返回的 happens-before；為什麼每個 wait 都要以 predicate 重查？
4. 為什麼不能依賴「signal N 次喚醒哪 N 個」？你選的通知方式 (a) 或 (b) 的成本差異在哪裡？
5. `stop()` 怎麼保證每個 worker 都被喚醒並 join？為什麼 Ready 狀態的解構要 `fail_stop`，而不是在解構子裡 join？

---

## 10. 和實驗設計與結果解讀的連結

**E2（RQ2）**：q-like、3 個 M、2 dtypes，補上與 E1 Pool 配對（同 plan）的 Spawn 配置（P ∈ {2, 4, 8}，M = 1 只有 N）共 30 個；
與同一 process block 的 E1 Direct／Pool 配對。主要對照：兩 dtype 各自，q-like、M = 1、N 分工、P = 4，
比值 $T_{spawn}/T_{pool}$、$T_{direct}/T_{pool}$、$T_{direct}/T_{spawn}$（分子為 baseline；> 1 表示分母那個 strategy 較快）。

**E2a（RQ2）**：q-like、M = 1、N 分工；Direct1、Spawn4、Pool4；R ∈ {1, 16, 256}；量整段 `sequence_total_v1`。
主要對照：$L_{spawn}/L_{pool}$、$L_{direct}/L_{pool}$（每個 block 每個 cell 的 sequence 總時間中位數 $L_{cell,b}$，再依 §7.1–§7.3 彙整）。

| 固定 | 變動 |
|---|---|
| kernel、plan（同一 shape／partition／P）、CPU map 與 placement policy、build、輸入 | executor（Direct／Spawn／Pool）、R（E2a）、M 與 P（E2） |

**解讀注意**

- **Direct1 vs Spawn4 vs Pool4 不是同 P 的比較**：Direct 只有 P = 1。$L_{direct}/L_{pool}$ 同時包含「有沒有平行」與「lifecycle 成本」兩個效應；只有 Spawn4 對 Pool4 是相同 P、相同 plan 的 lifecycle 比較。
- E2a 的 total／R **不等於** steady 單次延遲；新建資源也不等於 cold cache；沒有 warmup；三個 R 只描述攤提趨勢，**不報告 break-even R 或外推的 crossover**（C-08）。
- 輔助估計 $\hat L(R) = S + R\cdot t + F$ 的 S、t、F 來自主矩陣不同 process 的 counterpart（只依序號配對 E2a block 與主矩陣 replicate），差異只作描述，不計算 interval；缺 counterpart 標 `missing_counterpart`，build 或平台不同標 `mismatched_identity`，不以其他 session、P 或 executor 代替。
- `runtime_empty_v1` 只描述 dispatch 成本，**不得**從 operator median 相減。
- 你選的 Pool 通知方式（`sync_impl_id`）是 Pool 實作的一部分；它會影響結果，所以要在 pilot 前凍結並寫進每筆 raw data，比較對象仍是「blocking-wait Pool」。
- Pilot 只用來估時間預算與穩定性；不能據 pilot 修改門檻或假說。
