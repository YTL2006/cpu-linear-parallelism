# A_SPEC — Member A：W8A8、Operator、FP64 Oracle、Spawn/Join、RQ3

先讀 [README.md](README.md)（共用導讀）。本文件只講 A 的工作；精確規則以契約為準，引用處都標了章節。
本文件中「目前」指 2026-11-14 的 Starter（`main` 上的開發版 skeleton）：你要實作的函式全部是 stub，相關 tests 都是 NOT_RUN。

## 0. 一頁總覽

**你在做什麼**：讓 W8A8 這條路徑從「FP32 X、W」一路算到「FP32 Y」並且每一步都可驗證；把前後處理與 executor 串成一次完整的
operator 呼叫；提供 B 用的 FP64 oracle；實作 Spawn/Join executor；最後用 E3 的資料回答 RQ3。

| 工作 | 代號 | 主要檔案 | Reviewer | 什麼時候可以開始 |
|---|---|---|---|---|
| FP64 Reference（給 B 的 oracle） | WP-A4 | `tests/reference/fp64_gemm.cpp` | B | **現在** |
| W8A8 Quantization | WP-A1 | `src/quant/quantization.cpp` | B | **現在**（與 B 的參考量化器 bitwise 比對要等 WP-B4） |
| `validate_job`（Starter 補完） | — | `src/core/compute_job.cpp` | B、C | 現在可寫；測試要等 B 的 `validate_plan`（WP-B2）；**必須在 C 的 WP-C2a 整合前完成** |
| INT8 Region Kernel | WP-A2 | `src/kernels/i8_region.cpp` | B | 現在可寫；exact 比對要等 B 的 INT64 reference（WP-B4） |
| Operator 整合 | WP-A3 | `src/operator/linear_operator.cpp` | C | 等 WP-A1、A2、B1、B3 與 C 的 Direct（WP-C2a） |
| **Spawn/Join Executor（WP-C2b；primary implementer A）** | WP-C2b | `src/runtime/spawn.cpp`、`tests/integration/spawn_test.cpp` | **C** | 等 C 的 WP-C1（affinity）與 WP-C2a（executor 基底、`worker_start` helper、fault hooks） |
| RQ3／E3 分析 | WP-A5 | `analysis/rq3/`（之後建立） | B | 等 B 的分析核心（WP-B5）與資料 |
| Runner Phase 2（W1–W7）與整合協調 | WP-0 後續 | `src/bench/*` | 依項目 | **之後**；W1、W2 必須在第一次可信的 pilot 之前完成 |

**最小詞彙表**

| 詞 | 意思 |
|---|---|
| per-tensor symmetric scale | 整個 tensor 共用一個 scale $s = \max|t| / 127$；zero point 為 0 |
| `scale_x`／`scale_w`／`scale_xw` | X 的 scale、W 的 scale、兩者的 float 乘積 |
| prepared weights | setup 時量化好的 `wq` 與 `scale_w`（`W8A8PreparedWeights`） |
| workspace | 每次呼叫重用的 `xq`（M×K INT8）與 `acc`（M×N INT32）（`W8A8Workspace`） |
| region kernel | 對一個 `Region` 做 ikj 累加的 `void … noexcept` 函式 |
| trampoline | `make_i8_job` 回傳的 `RegionFn`：把 `ctx` 轉回 `I8RegionArgs` 再呼叫 kernel |
| oracle | 獨立實作的正確答案（你的 FP64 reference 給 B；B 的 INT64／參考量化器給你） |
| start barrier | Spawn 每次 `run()` 中，所有 worker 建立並 pin 成功後才一起開始的同步點（`spawn_start_barrier_v1`） |
| owner thread | C++ 技術語意：取得 `CallerPlacement` 並成功 `start()` 的 thread；只有它能 `run`／`stop`。和人員分工無關 |
| $C_p$、$O_p$、$D_p$ | 策略 p 的 compute／operator scope session median，與兩者的差 |

---

## 1. 你要做什麼、為什麼

**RQ3**：清零、activation 量化、反量化等「operator 才有的固定成本」，怎麼稀釋 compute 部分的平行加速？FP32 與 W8A8 有何不同？

E3 的加法模型（[BENCHMARK §7.6](../contracts/BENCHMARK.md)）假設同一 shape 與 dtype 下 $O_p = A_d + C_p$，$A_d \ge 0$ 不隨策略改變。
如果 $A_d$ 和 $C_1$ 相比很大，compute 的加速 $S_C$ 在 operator 層級就會被稀釋成較小的 $S_O$。

**可能的觀察（不是預定結果）**：

- FP32 的 $A_d$ 只有清零 Y，可能很小，$S_O$ 接近 $S_C$。
- W8A8 的 $A_d$ 包含 caller **串行**做的 scale scan、量化（M×K 個元素）與反量化（M×N 個元素），可能讓 $S_O$ 明顯低於 $S_C$；M 越大，這些成本也越大。
- INT8 kernel 可能比 FP32 快，也可能更慢：它取決於 compiler 對 int8×int8→int32 實際產生的指令（WP-A2 要附 codegen 證據），我們不預設。
- 若出現與策略有關的 residual（$D_p$ 隨 executor 或 partition 改變），可能來自 cache 狀態、同步、計時擾動或 placement；先檢查這些，再提出機制假說。

**Spawn/Join（WP-C2b）**是 RQ2 的一個處理變因：你實作它，C 用它做 E2／E2a 的分析。你的責任是讓它**正確、可量測、而且和 Pool 用同一套
placement 與 kernel**；它比 Pool 快或慢，是實驗的結果，不是你的目標。

**FP64 reference（WP-A4）**讓 B 的 FP32 kernel 有獨立的正確答案；oracle 由非 kernel 作者撰寫，避免同一個錯被寫兩次而互相印證。

---

## 2. 上下游與相依

```
   B：MatrixView／Matrix（B1）、make_plan／validate_plan（B2）、make_fp32_job（B3）、INT64／參考量化器（B4）
   C：CallerPlacement（C1）、Executor 基底＋Direct＋worker_start＋fault hooks（C2a）、Pool（C3）
                         │
                         ▼
 A4 FP64 ref ──► B3 測試（E0-U-F32）、runner validation（src/bench/validation.cpp）
 A1 量化 ───────► A3 operator；與 B4 參考量化器 bitwise 比對
 A2 INT8 kernel ► A3；E0-U-JOB；E0-S-REPEAT-01/02 的 W8A8 部分
 validate_job ──► C2a 的 run() 前置檢查第 4 步（C 呼叫它）
 A3 operator ───► runner 的 scopes（src/bench/scopes.cpp）、C5 的 E2a sequence、E0-I-SCOPE、E0-I-REL
 C2b Spawn ─────► C 的共用 tests（E0-I-COVER／M1／AFF-03/04 的 Spawn 參數組）、E2／E2a（C 分析）
 A5 RQ3 ◄──────── B5 分析核心、formal 資料
```

**現在就能做（不需等人）**

1. WP-A4：`fp64_gemm_reference`，以手算例子驗證（§6.1）。
2. WP-A1：六個量化函式與 E0-U-Q／DQ 中不需要 B 參考量化器的 cases（例如 Q-01、Q-03～06、Q-09、Q-10、Q-12、DQ-03）。
   量化函式只需要 `MatrixView` 這個 struct（header 已有），不需要呼叫 B1 的函式；若你選擇呼叫 B1 的 `validate_view` 等函式，B1 完成前相關 case 會是 NOT_RUN（推論，依 stub 行為）。
3. `validate_job` 的程式碼。
4. 閱讀 C2a 的 `worker_start` 介面草稿，和 C 對齊 Spawn 需要的 helper 行為（§3.6）。

**之後才能做**

| 工作 | 等誰 |
|---|---|
| E0-U-Q-07、DQ-01 的參考比對；E0-U-I8-01～04 的 exact 比對 | B 的 WP-B4（`quant_reference`、`int64_gemm`） |
| E0-U-JOB-02 的合法／非法 plan | B 的 WP-B2（`validate_plan`） |
| E0-U-JOB-01／03 整個 ID | B3 的 `make_fp32_job`、C2a 的 `make_empty_job`、你的 A2 |
| WP-A3 operator | A1、A2、B1（`Matrix`、`zero_logical`、`validate_finite`、`validate_gemm_*`）、B3、C 的 Direct |
| WP-C2b Spawn | C1、C2a（含 `worker_start` helper 與 fault hooks）、B2（測試用的 plan） |
| E0-S-REPEAT-02 整個 ID | 你的 Spawn、B3 與 A2 的 kernels、對應 oracles |
| WP-A5 | B5、formal 資料（pilot 只可用來除錯腳本） |
| Runner W1–W7 | 見 §4.8 |

---

## 3. 提供給你的 API（精確簽章）

以下簽章逐字取自目前的 headers。契約說明在 [API.md](../contracts/API.md) 對應章節；數值規則在 [NUMERICAL.md](../contracts/NUMERICAL.md)。

### 3.1 Quantization（你實作；`include/cpulp/quantization.hpp`；API C5.1；NUMERICAL §3）

```cpp
inline constexpr int kInt8SymmetricMax = 127;
inline constexpr std::size_t kMaxKForInt32 = 133144;  // floor(INT32_MAX / 127^2)

Status compute_symmetric_scale(const ConstF32View& x, float* scale) noexcept;
Status quantize_symmetric(const ConstF32View& x, float scale, const I8View& q) noexcept;
Status combine_scales(float scale_x, float scale_w, float* scale_xw) noexcept;
Status dequantize(const ConstI32View& acc, float scale_xw, const F32View& y) noexcept;
Status validate_k_bound(std::size_t k) noexcept;                 // k <= kMaxKForInt32
Status validate_symmetric_int8(const ConstI8View& q) noexcept;   // must not contain -128
```

| 函式 | 輸入／輸出 | 規則 | 錯誤 |
|---|---|---|---|
| `compute_symmetric_scale` | 完整邏輯 tensor → `*scale` | 掃描每個邏輯元素（不含 padding）並**明確**檢查 finite；全零 → `1.0f`；否則 `max / 127.0f`（float 除法） | 非 finite → `kNonFiniteInput`（此時尚未量化任何元素）；結果下溢為 0 → `kInvalidScale` |
| `quantize_symmetric` | x、scale → q（同形狀） | `q = clamp(std::round(x / scale), -127, 127)`；先在 float 上 clamp 再轉 `int8_t`；**禁止**乘倒數 | scale 非 finite 或 ≤ 0 → `kInvalidScale`。前提：x 已通過 finite 掃描；違反時 q 未指定，不保證回報錯誤 |
| `combine_scales` | 兩個 scale → `*scale_xw` | `scale_x * scale_w`（float 乘法） | 結果非 finite 或 ≤ 0 → `kInvalidScale` |
| `dequantize` | acc、scale_xw → y | `y = static_cast<float>(acc) * scale_xw`，逐元素；同一趟判斷結果是否 finite，不改乘法與走訪順序 | 任一非 finite → `kNonFiniteOutput`；y 的邏輯元素視為無效（可能部分寫入），padding 不變 |
| `validate_k_bound` | k | `k <= 133144` | 否則 `kRangeViolation` |
| `validate_symmetric_int8` | q | 不得含 −128 | 否則 `kRangeViolation` |

範例呼叫（說明用；`x_data` 等是呼叫端的 buffer）：

```cpp
cpulp::ConstF32View x{x_data, 2, 3, 3};            // M=2, K=3, contiguous
float sx = 0.0f;
cpulp::Status st = cpulp::compute_symmetric_scale(x, &sx);
if (st.ok()) st = cpulp::quantize_symmetric(x, sx, cpulp::I8View{xq_data, 2, 3, 3});
```

### 3.2 INT8 kernel 與 job（你實作；`include/cpulp/kernel_i8.hpp`、`compute_job.hpp`；API C3.1、C3.3；NUMERICAL §3.4）

```cpp
inline constexpr char kI8KernelId[] = "i8i8i32_ikj_unpacked_v1";
void i8_region_accumulate(const ConstI8View& xq, const ConstI8View& wq,
                          const I32View& acc, const Region& region) noexcept;

using RegionFn = void (*)(const void* ctx, const Region& region) noexcept;
enum class JobKind : std::uint8_t { kFp32, kI8, kEmpty, kTestProbe };
struct ComputeJob {
  RegionFn fn = nullptr;
  const void* ctx = nullptr;
  const PartitionPlan* plan = nullptr;
  JobKind kind = JobKind::kEmpty;
};
struct I8RegionArgs   { ConstI8View xq; ConstI8View wq; I32View acc; };
ComputeJob make_i8_job(const I8RegionArgs* args, const PartitionPlan* plan) noexcept;
```

- 語意：對 region 內每個 `(i, j)`：`acc[i][j] += Σ_k int32(xq[i][k]) * int32(wq[k][j])`，i → k → j 次序，完整 K。
- 只寫 region 內的輸出；不驗證、不配置、不上鎖、不拋例外。前提由上游保證：views 通過 `validate_gemm_i8`、region 屬於已驗證的 plan、
  `K <= kMaxKForInt32`、輸入不含 −128；acc 起始值非零時另需每個元素 `|acc0| + K*127*127 <= INT32_MAX`（以 int64 計算）。
- `make_i8_job` 回傳 `{fn = 你的 trampoline, ctx = args, plan = plan, kind = JobKind::kI8}`；**每次呼叫回傳同一個 `fn`**（E0-U-JOB-01）。
- 不准手寫 intrinsics；向量化交給 compiler（`-ffp-contract=off`、無 `-march=native`）。

### 3.3 `validate_job`（你實作；`src/core/compute_job.cpp`；API C3.1 的檢查範圍表）

```cpp
Status validate_job(const ComputeJob& job) noexcept;
```

| 條件 | 回傳 |
|---|---|
| `fn == nullptr` 或 `plan == nullptr` | `kInvalidArgument` |
| `validate_plan(*plan)` 失敗 | `kInvalidPlan` |
| `kind` 不是宣告的 `JobKind` 值 | `kInvalidArgument` |
| `kind` 為 `kFp32`、`kI8`、`kTestProbe` 但 `ctx == nullptr` | `kInvalidArgument` |
| `kEmpty` 配 `ctx == nullptr` | OK |

不推論 `ctx` 的型別、不加 tag、不讓 `src/core` 依賴 kernels 或 runtime library。C 的 `run()` 會在前置檢查第 4 步呼叫它。

### 3.4 Operator（你實作；`include/cpulp/linear_operator.hpp`；API C5；NUMERICAL §6）

```cpp
struct W8A8PreparedWeights {
  Matrix<std::int8_t> wq;        // K x N, ld = N (contiguous)
  float scale_w = 0.0f;          // per-tensor scale of the full W
  std::uint64_t w_hash = 0;      // content hash of the source FP32 W
};
Status prepare_w8a8_weights(const ConstF32View& w, W8A8PreparedWeights* out) noexcept;

struct W8A8Workspace {
  Matrix<std::int8_t> xq;        // M x K
  Matrix<std::int32_t> acc;      // M x N
};
Status make_w8a8_workspace(const Shape& shape, W8A8Workspace* out) noexcept;

struct OperatorCallInfo {
  float scale_x = 0.0f;          // recomputed activation scale (0 on the FP32 path)
  float scale_xw = 0.0f;         // float(scale_x * scale_w)
  ExecutionInfo exec;
};

Status linear_fp32(const ConstF32View& x, const ConstF32View& w, const F32View& y,
                   const PartitionPlan& plan, Executor& executor,
                   OperatorCallInfo* info) noexcept;
Status linear_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights,
                   const F32View& y, W8A8Workspace& workspace,
                   const PartitionPlan& plan, Executor& executor,
                   OperatorCallInfo* info) noexcept;

Status prepare_compute_fp32(const F32View& y) noexcept;                // zero y
Status prepare_compute_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights,
                            W8A8Workspace& workspace, float* scale_x) noexcept; // zero acc + quantize X
```

| 函式 | 時機 | 次序（契約） |
|---|---|---|
| `prepare_w8a8_weights` | setup（`setup_v1`；E2a 的 Q3） | 驗證 W 全部 finite 與 K 上界 → 算 `scale_w` → 配置並量化 `wq`。E0-U-Q-11：W 含 NaN → `kNonFiniteInput`；K 超過上界 → `kRangeViolation`。`w_hash` 目前由 bench 填入（runner W5，見 §4.8），不要在這裡另算 |
| `make_w8a8_workspace` | setup | 配置 `xq`、`acc` 並 first-touch |
| `linear_fp32` | 每次呼叫（operator timer 內） | O(1) metadata 檢查 → `zero_logical(y)` → `run(make_fp32_job)` |
| `linear_w8a8` | 每次呼叫（operator timer 內） | O(1) 檢查 → 清零 acc → 完整 X 的 scale scan（含 finite）→ 量化 X → `run(make_i8_job)` → `combine_scales` → `dequantize` |
| `prepare_compute_*` | compute scope 每次呼叫**前**、計時外 | 清零（W8A8 另含量化 X，回傳 `scale_x`） |

錯誤時輸出的狀態依發生位置分五類（API C5 Errors，逐字規則請看契約）：

1. operator 自己的 metadata 檢查（shape、plan、aliasing、`executor.capacity() >= plan.active_p`）：在任何寫入之前，y 與 workspace 都**不變**。
2. W8A8 scale scan 失敗（`kNonFiniteInput`、`kInvalidScale`）：acc 已清零，**尚未量化**，`xq` 與 y 不變。
3. `executor.run()` 回傳的任何錯誤（包括 `kWrongThread`、`kExecutorNotStarted`、`kExecutorStopped`、`kBusy`）：原樣回傳；FP32 的 y、W8A8 的 workspace 都視為無效。
4. `combine_scales` 失敗：acc 已含本次乘積，y 不變。
5. `dequantize` 回報 `kNonFiniteOutput`：y 的邏輯元素未定義，padding 不變。

每次呼叫**不配置記憶體**（ASan 與 trace 會確認），也不逐呼叫檢查 FP32 輸入的 finite（那是 setup 的 `validate_finite`，NUMERICAL §5）。
Trace 埋點中屬於你的事件：`zero_begin/end`、`scan_begin/end`、`quantize_begin/end`、`dequant_begin/end`、`weight_prep`（E0_TESTS §6）。

### 3.5 FP64 reference（你實作；`tests/reference/fp64_gemm.hpp`；NUMERICAL §2.2）

```cpp
// r[i*ldr + j] = sum_k double(x[i][k]) * double(w[k][j]);
// a[i*ldr + j] = sum_k |double(x[i][k]) * double(w[k][j])|; both in double, k increasing.
// Supports padded ld on x and w. r and a must hold x.rows * ldr doubles, ldr >= w.cols.
Status fp64_gemm_reference(const ConstF32View& x, const ConstF32View& w, double* r, double* a,
                           std::size_t ldr) noexcept;
```

- 這是 WP-0 留下的 **PROPOSED placeholder** 簽章（header 註解原文）；你可以在第一次使用前修改，但同一個 patch 要更新使用它的
  `src/bench/validation.cpp`（目前第 25 行呼叫它），並通知 B。
- 它被連結進 `cpulp_bench`（runner validation 需要），所以它的 stub 也算在 formal candidate 的 stub 計數裡（errata C2）。
- 獨立性：不要呼叫任何 `cpulp` kernel；用最直接的三重迴圈、double、k 遞增。

### 3.6 Spawn/Join executor（你實作；介面由 `include/cpulp/executor.hpp` 規定；API C4.2）

你要讓 `make_executor(ExecutorConfig{ExecutorKind::kSpawn, P, ...}, &out)` 回傳一個符合 `Executor` 介面的物件。
目前 `make_executor` 是 C 的 stub（`src/runtime/executor.cpp`），它會呼叫你在 `src/runtime/spawn.cpp` 定義的內部工廠：

```cpp
// src/runtime/executor_impl.hpp — internal (not public API). Primary implementer: C (WP-C2a).
namespace cpulp::detail {
Status create_spawn_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;   // WP-C2b
}
```

你的 class 要實作的 public 介面（逐字取自 `executor.hpp`）：

```cpp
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
```

Spawn 的規範性行為（API C4.2「三種 executor 的語意」、「失敗傳遞」、「解構政策」；BENCHMARK §5.6）：

| 項目 | Spawn 的規定 |
|---|---|
| `kind()`／`capacity()` | `kSpawn`／P |
| `wait_policy()`／`sync_impl_id()` | `"spawn_start_barrier_v1+join"`／`"none"` |
| `start(placement)` | 驗證 placement 已 acquired、呼叫者是 `placement.owner_thread()`（否則 `kWrongThread`）、`map().size >= capacity`；記錄 owner 與 map；**不建立 thread**。控制區塊在這裡預先配置 |
| `run()` 前置檢查 | 與所有 executor 相同的順序：`kWrongThread` → lifecycle（`kExecutorNotStarted`／`kExecutorStopped`）→ `kBusy` → `validate_job`／`active_p > capacity`。C 的 WP-C2a 負責基底狀態機與這個順序；Spawn 要使用或完全遵守它（與 C 確認介面） |
| 每次 `run()` | 建立 `active_p − 1` 個 threads（thread r 負責 region r）→ 每個在自己的 thread 內 pin 到 `map.cpu[r]` 並回讀 → 全部 ready 後通過 start barrier → caller 執行 region 0 → join 全部 |
| `active_p == 1` | caller fast path：不建立 thread，`threads_created = 0` |
| `ExecutionInfo` | 成功時 `threads_created == threads_joined == active_p − 1`、`generation = 0` |
| 每次呼叫的配置 | 只允許作業系統建立 thread 的資源；不得 `new`、`std::vector` 擴容等 |
| 建立或 pin 失敗 | 設 abort、喚醒所有已建 threads、join 全部，回傳錯誤；**caller 不執行 region 0**；executor 仍為 Ready（下一次 `run()` 可正常執行）；不改變 caller mask |
| join／同步原語失敗而無法證明 threads 已停止 | `fail_stop()`，不返回 |
| `run()` 返回後 | 沒有任何 thread 再引用 `job.ctx`、`job.plan` 或其 buffer |
| `stop()` | 沒有常駐資源；有 owner 時非 owner 呼叫 → `kWrongThread`；重複呼叫為成功 no-op |
| 解構子 | 只釋放控制區塊；若在 `run()` 進行中被銷毀 → `fail_stop` |
| `worker_affinity_report()` | 最近一次 `run()` 的 workers：`worker_requested_cpu[r] = map.cpu[r]`，`worker_observed_cpu[r]` 為回讀的單一 CPU，失敗為 −1 |

**`worker_start` helper 是 C 的內部設計，不是凍結的 public ABI**。目前的 placeholder（`src/runtime/worker_start.hpp`，C 可以改）：

```cpp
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

你**不修改** `worker_start.*`、`executor.cpp`、`fault_injection.*`、`pool.cpp`（TSV 上它們屬 C）。需要 helper 行為改變時，向 C 提出；
C 決定介面後你再接上。要和 C 先講清楚的事：

1. Helper 在 pin 失敗時回傳什麼 `Status`、thread 是否已經存在、由誰 join。
2. Helper 是否支援 Spawn 的 start barrier 與 abort 喚醒（或由你在 `entry` 內自己做）。
3. Fault hooks（`fail_thread_create_at`、`fail_worker_pin_at`）在 helper 裡怎麼計數（從 `set_fault_plan` 之後第 1 次或第 0 次算起），以及 `live_worker_threads()` 是否涵蓋 Spawn 建立的 threads。目前 header 只寫「k-th pthread_create」「r-th worker pin」，**UNCONFIRMED**。

測試用的內部介面（只在 `CPULP_FAULT_INJECTION=ON` 的 dev presets 編入；`src/runtime/fault_injection.hpp`，C 實作）：

```cpp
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
}
```

### 3.7 你會用到的 B／C 函式（只列名稱與用途；簽章見各 header）

| 來自 | 函式 | 你在哪裡用 |
|---|---|---|
| B1 `matrix.hpp` | `Matrix<T>::allocate`、`view()`、`zero_logical`、`validate_finite`、`validate_gemm_fp32`、`validate_gemm_i8`、`view_byte_range`、`ranges_overlap` | A3 的 workspace、prepared weights、清零、O(1) 檢查與 aliasing |
| B2 `partition.hpp` | `make_plan`、`validate_plan` | `validate_job`；Spawn 與 operator 的測試 |
| B3 `kernel_fp32.hpp` | `make_fp32_job` | `linear_fp32` |
| B4 `tests/reference/*` | `int64_gemm_reference`、`reference_symmetric_scale`、`reference_quantize`、`reference_dequantize` | E0-U-Q、E0-U-I8、E0-I-OPW8 的 oracle |
| C1 `affinity.hpp` | `CallerPlacement::acquire/release/owner_thread/map/original_allowed`、`parse_cpu_map` | Spawn 的 `start()`；所有 executor 測試 |
| C2a | `make_executor`、Direct、`make_empty_job`、`worker_start`、fault hooks | A3 的整合測試；Spawn |
| Starter `tests/support` | `GuardedMatrix`、`ProbeJob`、`DeterministicRng`、`ScopeTraceRecorder`、`CPULP_CHECK*` | 所有測試 |

---

## 4. 依 Work Package 的 TODO

「現有」= 檔案已在 repo 中（內容是 stub 或 NOT_RUN 的測試殼）；「新建」= 你之後建立。

### 4.1 WP-A4 FP64 Reference — 先做

| | 內容 |
|---|---|
| 現有 | `tests/reference/fp64_gemm.hpp`、`tests/reference/fp64_gemm.cpp`（stub：`fp64_gemm_reference`） |
| 新建 | `tests/unit/reference_fp64_test.cpp`（TSV 已預留 `tests/unit/reference_fp64_*`） |
| 驗證 | 手算 2×3×2（§6.1）完全相等；padded ld；與 naive `long double` 版本一致 |
| 注意 | Oracle 自我測試**不是 E0 ID**：registry 沒有它們，CTest 也不會自動執行。新檔案會被 glob 編成 `build/dev-debug/bin/tests/` 下的同名執行檔，請直接用它的 `--list`／`--case` 執行（建立並重新 build 之前，這個執行檔不存在）。要不要把 oracle 自測註冊進 CTest，屬於 `tests/CMakeLists.txt`（WP-0）的後續決定，本文件未改 |
| 交付 | B 確認可用於 E0-U-F32 |

### 4.2 WP-A1 Quantization

| | 內容 |
|---|---|
| 現有 | `src/quant/quantization.cpp`（6 個 stub：`compute_symmetric_scale`、`quantize_symmetric`、`combine_scales`、`dequantize`、`validate_k_bound`、`validate_symmetric_int8`）；`tests/unit/quant_test.cpp`（15 個 cases 的殼） |
| 你的 cases | E0-U-Q-01～10、Q-12、DQ-01～03（14 個）。E0-U-Q-11 屬 WP-A3 |
| 驗收 | `dev-debug`、`dev-asan`、`release-portable` PASS；與 B 的參考量化器 bitwise 一致；附 vectorization report（只作記錄） |

### 4.3 `validate_job`

| | 內容 |
|---|---|
| 現有 | `src/core/compute_job.cpp`（stub：`validate_job`）；`tests/unit/compute_job_test.cpp` 的 E0-U-JOB-02 |
| 時間點 | **C 的 WP-C2a 整合之前** |

### 4.4 WP-A2 INT8 Region Kernel

| | 內容 |
|---|---|
| 現有 | `src/kernels/i8_region.cpp`（2 個 stub：`i8_region_accumulate`、`make_i8_job`）；`tests/unit/kernel_i8_test.cpp`（6 個 cases）；`compute_job_test.cpp` 的 JOB-01／03（INT8 部分） |
| 驗收 | 與 B 的 INT64 reference 完全相等；附 `-fopt-info-vec` 與 `objdump` 摘錄（記錄實際 codegen） |

### 4.5 WP-A3 Operator 整合

| | 內容 |
|---|---|
| 現有 | `src/operator/linear_operator.cpp`（6 個 stub：`prepare_w8a8_weights`、`make_w8a8_workspace`、`linear_fp32`、`linear_w8a8`、`prepare_compute_fp32`、`prepare_compute_w8a8`）；`tests/integration/operator_test.cpp`（11 個 cases）；`quant_test.cpp` 的 E0-U-Q-11；`tests/integration/scope_test.cpp` 的 E0-I-SCOPE-01～03 |
| 策略 | 先只用 Direct 完成整合測試；Spawn、Pool 完成後擴充同一組測試（三種 executor 都要 PASS 才算驗收） |
| 驗收 | 三種 executor 全部 PASS；W8A8 與參考管線 bitwise 一致；每次呼叫無配置 |

### 4.6 Spawn/Join Executor（WP-C2b；primary implementer A，reviewer C）

| | 內容 |
|---|---|
| 現有 | `src/runtime/spawn.cpp`（1 個 stub：`detail::create_spawn_executor`）；`tests/integration/spawn_test.cpp`（3 個 cases 的殼：E0-I-AFF-02、E0-S-REPEAT-02、E0-S-FAULT-03） |
| 新建 | 你的 Spawn executor class（放在 `spawn.cpp` 內；名稱自訂） |
| 不屬於你 | `src/runtime/worker_start.*`、`executor.cpp`、`executor_impl.hpp`、`direct.cpp`、`empty_job.cpp`、`fault_injection.*`、`pool.cpp`、`tests/integration/executor_test.cpp`、`tests/stress/*`（全部屬 C） |
| 驗收 | 你的 3 個 cases 在 `dev-debug`、`dev-asan` PASS（E0-I-AFF-02 另需 candidate）；C 寫的共用 cases 的 Spawn 參數組通過；C 審查通過 |
| 範圍檢查 | `python3 -B scripts/check_responsibilities.py --wp WP-C2b --files src/runtime/spawn.cpp tests/integration/spawn_test.cpp` → `RESULT: OK` |

### 4.7 WP-A5 RQ3／E3 分析

| | 內容 |
|---|---|
| 新建 | `analysis/rq3/*`（目前沒有追蹤的檔案） |
| 內容 | BENCHMARK §7.6 的全部量；跨 dtype 的 operator 比值與 compute 診斷比值；NUMERICAL §4 的誤差指標 |
| 測試 | 合成資料（標 `synthetic_fixture`）：已知 $A$ 時能回推；$B_C$ 跨 0 時正確標 `undefined/unstable` |
| 套件 | numpy／pandas／matplotlib 需團隊核准（D-19），版本釘在 `analysis/requirements.txt`；未核准前不要安裝 |

### 4.8 之後：Runner Phase 2（W1–W7）與整合協調

這些**尚未實作**，也不在本次交付範圍。清單由組長在 repo 外維護（Phase 1 的 runner worklist）；摘要如下，開始前向組長確認最新版本：

| 項目 | 內容 | 時間點 |
|---|---|---|
| W1 | Caller affinity restore 失敗時整個 session 必須結束，後續配置不得繼續量測（E0-S-FAULT-04 的 runner 層級） | 第一次可信 pilot **之前**（最高優先） |
| W2 | 例外與錯誤路徑上，先 `stop()` 再釋放 buffer（`src/bench/scopes.cpp` 的 teardown 順序；E0-S-SHUT-07） | 第一次可信 pilot **之前**（最高優先） |
| W3 | Validation 先查 finite，並比對 `xq`（`src/bench/validation.cpp`） | 高 |
| W4 | `setup_total` 不含紀錄成本 | 高 |
| W5 | 分開記錄 `w_hash` 與 `wq_hash` | 中 |
| W6 | Runner 的 trace 埋點（`timer_*` 事件；E0-I-SCOPE-01 需要） | 中 |
| W7 | Placement sidecar（需要 C1、C2a 的 API） | 中 |

整合協調：依 [CONTRIBUTING §6](../../CONTRIBUTING.md) 每次只合併一個 WP 的一個版本；合併不代表你是該程式的作者。

---

## 5. 固定契約 vs 你的自由

| 固定（不能改，改就要 CCR 與升版本） | 你可以自己決定 |
|---|---|
| 所有 public header 的簽章 | 內部 helper 的名稱與檔內結構 |
| scale 用 `max / 127.0f`（float 除法）；量化用 `x / s`、`std::round`、先 clamp 再轉型；**禁止乘倒數** | 迴圈怎麼寫、是否用 `std::isfinite` 或累積旗標判斷 finite（不能改乘法與走訪順序） |
| 全 tensor 共用 scale；不逐 region、不逐 row | 量化／反量化的程式組織（但不得平行化，NUMERICAL §7） |
| INT8 kernel：未 packing 的 ikj、INT32 累加、compiler-vectorized、不手寫 intrinsics | 讓 compiler 容易向量化的寫法（例如 `__restrict` 之類的語言層提示），只要不改運算與次序；codegen 要附證據 |
| Operator 的串行次序與錯誤時的輸出狀態（API C5 Errors） | 錯誤 `site` 字串內容 |
| 每次呼叫不配置記憶體；Spawn 只允許 OS thread 資源 | Spawn 的 start barrier 怎麼實作（mutex＋condvar、atomic 計數等），只要能處理 abort 並讓每個已建 thread 都被 join |
| Spawn 的 `wait_policy`、`sync_impl_id`、`ExecutionInfo` 語意、失敗語意 | Spawn class 的名稱、控制區塊的形狀 |
| FP64 reference 用 double、k 遞增 | reference 的介面細節（它是 placeholder；改了要同步 `validation.cpp`） |

---

## 6. 手算範例（所有數字都已用 IEEE float32／double 重新計算過）

### 6.1 FP64 reference：M=2、K=3、N=2，X 的 ld = 4（padded）

```
X（2×3，ld=4；每列第 4 格是 padding，填 NaN 作 sentinel）    W（3×2，ld=3；第 3 格是 padding）
data_x = [ 1,   2,   3,  NaN,                                 data_w = [ 0.5, -1, NaN,
          -1,   0.5, 4,  NaN ]                                           2,    0, NaN,
                                                                        -3,    1, NaN ]
X(1,2) = data_x[1*4 + 2] = data_x[6] = 4                       W(2,0) = data_w[2*3 + 0] = data_w[6] = -3
```

| (i, j) | $r_{ij} = \sum_k x_{ik} w_{kj}$ | $a_{ij} = \sum_k |x_{ik} w_{kj}|$ |
|---|---|---|
| (0,0) | 1·0.5 + 2·2 + 3·(−3) = 0.5 + 4 − 9 = **−4.5** | 0.5 + 4 + 9 = **13.5** |
| (0,1) | 1·(−1) + 2·0 + 3·1 = **2** | 1 + 0 + 3 = **4** |
| (1,0) | (−1)·0.5 + 0.5·2 + 4·(−3) = **−11.5** | 0.5 + 1 + 12 = **13.5** |
| (1,1) | (−1)(−1) + 0.5·0 + 4·1 = **5** | 1 + 0 + 4 = **5** |

以 `ldr = 2` 輸出：`r = {-4.5, 2, -11.5, 5}`、`a = {13.5, 4, 13.5, 5}`。Padding 的 NaN 若被讀到，結果會變成 NaN，所以這個 fixture 同時證明你只讀邏輯元素。
B 的 FP32 kernel 在這組輸入上也會得到完全相同的值（每一步都可精確表示）；K = 3 ≤ 64，所以 B 要同時檢查：

- γ 界：$\gamma_6 = 6u/(1-6u) \approx 3.5763\times10^{-7}$（$u = 2^{-24}$），(0,0) 的界 $= \gamma_6 \cdot 13.5 + 10^{-5} \approx 1.483\times10^{-5}$；
- 固定容差：$10^{-5} + 10^{-4}\cdot4.5 = 4.6\times10^{-4}$。

第二個例子說明「double 是從 float 輸入轉來的」：K = 1、x = `0.1f`、w = `0.2f`。

- `double(0.1f) = 0.1000000014901161193847656`、`double(0.2f) = 0.2000000029802322387695312`
- $r = 0.020000000596046452\ldots$（double 乘積）
- 對照：float 乘積 `0.1f * 0.2f` 是 `0.020000001415610313…`。兩者差約 $8.2\times10^{-10}$，所以 reference 必須在 double 中相乘，不能先在 float 中相乘再轉 double。

### 6.2 W8A8 完整例子：M=2、K=3、N=2

```
X = [ 1.0   -0.5   0.25 ]        W = [  0.5   -0.25  ]
    [ 0.75   0.0  -1.0  ]            [  1.0    0.125 ]
                                     [ -0.75   2.0   ]
```

**Step 1：scale（float 除法）**

| | max\|·\| | scale（十進位） | scale（hex float，bitwise） |
|---|---|---|---|
| X | 1.0 | `1.0f / 127.0f` = 0.007874015718698502 | `0x1.020408p-7` |
| W | 2.0 | `2.0f / 127.0f` = 0.015748031437397003 | `0x1.020408p-6` |

**Step 2：量化** `q = clamp(std::round(x / s), -127, 127)`。下表的 `x / s` 是 float 除法的實際結果：

| 元素 | x | x / s（float） | `std::round` | q |
|---|---|---|---|---|
| X(0,0) | 1.0 | 127.0 | 127 | 127 |
| X(0,1) | −0.5 | **−63.5**（剛好在一半） | half away from zero → −64 | −64 |
| X(0,2) | 0.25 | 31.75 | 32 | 32 |
| X(1,0) | 0.75 | 95.25 | 95 | 95 |
| X(1,1) | 0.0 | 0.0 | 0 | 0 |
| X(1,2) | −1.0 | −127.0 | −127 | −127 |
| W(0,0)、W(0,1) | 0.5、−0.25 | 31.75、−15.875 | 32、−16 | 32、−16 |
| W(1,0)、W(1,1) | 1.0、0.125 | **63.5**、7.9375 | 64、8 | 64、8 |
| W(2,0)、W(2,1) | −0.75、2.0 | −47.625、127.0 | −48、127 | −48、127 |

```
qX = [ 127  -64   32 ]      qW = [  32  -16 ]
     [  95    0 -127 ]           [  64    8 ]
                                 [ -48  127 ]
```

**Step 3：INT32 累加**（ikj，與次序無關，因為整數加法精確）

| (i, j) | 計算 | acc |
|---|---|---|
| (0,0) | 127·32 + (−64)·64 + 32·(−48) = 4064 − 4096 − 1536 | **−1568** |
| (0,1) | 127·(−16) + (−64)·8 + 32·127 = −2032 − 512 + 4064 | **1520** |
| (1,0) | 95·32 + 0·64 + (−127)(−48) = 3040 + 0 + 6096 | **9136** |
| (1,1) | 95·(−16) + 0·8 + (−127)·127 = −1520 + 0 − 16129 | **−17649** |

**Step 4：scale 合成與反量化**：`scale_xw = scale_x * scale_w` = 0.00012400024570524693（`0x1.040c2p-13`）；`y = float(acc) * scale_xw`：

| (i, j) | y（float） | hex float | FP64 reference $XW$ | 誤差 |
|---|---|---|---|---|
| (0,0) | −0.19443238 | `-0x1.8e329p-3` | −0.1875 | 0.00693 |
| (0,1) | 0.18848038 | `0x1.8202p-3` | 0.1875 | 0.00098 |
| (1,0) | 1.1328663 | `0x1.220386p+0` | 1.125 | 0.00787 |
| (1,1) | −2.1884804 | `-0x1.18202p+1` | −2.1875 | 0.00098 |

E0 的 gate 是「與 B 的參考管線 **bitwise** 相等」（`scale_x`、`xq`、acc、y），不是誤差小；誤差欄只是 NUMERICAL §4 的報告指標（RQ3 的跨 dtype 誤差）。

### 6.3 為什麼禁止乘倒數（真實的反例）

取 max|X| = `0x1.61163ap-1`（≈ 0.6896227），則 `s = max / 127.0f = 0x1.63ddf6p-8`。對 x = `0x1.b1b682p-4`（≈ 0.10588694）：

| 寫法 | 中間值（float） | `std::round` |
|---|---|---|
| `x / s`（契約） | 19.499998092651367 | **19** |
| `x * (1.0f / s)`（禁止） | 19.5 | **20** |

兩種寫法的量化結果差 1，會讓 bitwise gate 失敗。這是用 IEEE float32 實際算出來的反例（numpy `float32`，與 C++ `float` 的除法、乘法同為 correctly rounded）。

### 6.4 INT8 kernel 的累加語意與 K 上界

- 1×3 · 3×1，acc 起始值 $acc^{(0)} = -1000$：`xq = [127, -127, 3]`、`wq = [2, 1, -5]ᵀ`。乘積和 = 254 − 127 − 15 = 112，所以 acc = −1000 + 112 = **−888**。
  前提檢查：$|acc^{(0)}| + K\cdot127^2 = 1000 + 3\cdot16129 = 49387 \le$ `INT32_MAX`。
- K 上界：$133144 \cdot 16129 = 2{,}147{,}479{,}576 \le 2{,}147{,}483{,}647$；$133145 \cdot 16129 = 2{,}147{,}495{,}705$ 超過。所以 `validate_k_bound(133144)` OK、`validate_k_bound(133145)` → `kRangeViolation`（E0-U-I8-04／05）。

### 6.5 Spawn：worker 與 region 的對應

CPU map `"0,2,4,6"`、capacity 4、N 分工、N = 10、P = 4：

| participant | 誰 | region（n 範圍） | pin 到 | `worker_requested_cpu[r]` / `worker_observed_cpu[r]` |
|---|---|---|---|---|
| 0 | caller（已由 `CallerPlacement` pin） | [0, 3) | CPU 0 | （caller 不在 report 內） |
| 1 | 本次新建 thread 1 | [3, 6) | CPU 2 | 2 / 2 |
| 2 | 本次新建 thread 2 | [6, 8) | CPU 4 | 4 / 4 |
| 3 | 本次新建 thread 3 | [8, 10) | CPU 6 | 6 / 6 |

成功的一次 `run()`：`threads_created = 3`、`threads_joined = 3`、`generation = 0`、`worker_affinity_report().workers = 3`。
同一個 executor 改用 M = 1 的 M 分工 plan：`active_p = 1`，caller fast path，`threads_created = 0`（E0-I-M1-01 由 C 撰寫，你的實作要讓它通過）。

失敗路徑（E0-S-FAULT-03 的一種情境）：active_p = 4，第 2 次 thread 建立被注入失敗 → 已建的 thread 1 被喚醒並 join → `run()` 回傳
`kThreadCreateFailed` → `live_worker_threads() == 0`、ProbeJob 的 region 0 執行次數為 0 → 下一次正常的 `run()` 成功。

---

## 7. 測試契約（你的 E0 IDs）

Registry（`tests/e0_registry.tsv`）的 `owner` 欄為 A 的 IDs 共 60 個；其中 18 個是 Starter 已 PASS 的工具 cases
（E0-U-STATUS-01、CFG-01～03、RAW-01～04、SHA-01、STUB-01～04、GATE-01～05；STUB 與 GATE 是 FIXTURE PASS）。下表是你要寫的部分。

| E0 ID | 白話 | CTest 執行檔 | Required variants | 什麼時候才可能真的 PASS |
|---|---|---|---|---|
| E0-U-Q-01 | 全零 tensor：scale = 1、q 全 0 | `quant_test` | dev-debug、dev-asan、candidate | A1 完成 |
| E0-U-Q-02 | max\|x\| 在頭、尾、中間、負值：scale bitwise = max/127.0f | `quant_test` | 同上 | A1 |
| E0-U-Q-03 | NaN／±Inf 在不同位置（含第一個）：`kNonFiniteInput` | `quant_test` | 同上 | A1 |
| E0-U-Q-04 | subnormal 讓 scale 下溢：`kInvalidScale` | `quant_test` | 同上 | A1 |
| E0-U-Q-05 | scale = 1 時 ±0.5、±1.5、±2.5 → ±1、±2、±3 | `quant_test` | 同上 | A1 |
| E0-U-Q-06 | 結果全在 [−127, 127]、沒有 −128 | `quant_test` | 同上 | A1 |
| E0-U-Q-07 | 多量級隨機 tensor：與參考量化器 bitwise 相同 | `quant_test` | 同上 | A1 + **B4** |
| E0-U-Q-08 | padding 放超大值與 NaN：scale 不受影響、padding 不變 | `quant_test` | 同上 | A1 |
| E0-U-Q-09 | scale 非 finite 或 ≤ 0：`kInvalidScale` | `quant_test` | 同上 | A1 |
| E0-U-Q-10 | scale 乘積下溢或溢位：`kInvalidScale` | `quant_test` | 同上 | A1 |
| E0-U-Q-11 | `prepare_w8a8_weights`：W 含 NaN、K 超過上界 | `quant_test` | 同上 | **A3**（+ B1 的 `validate_finite`、`Matrix`） |
| E0-U-Q-12 | 同一輸入量化 100 次都 bitwise 相同 | `quant_test` | 同上 | A1 |
| E0-U-DQ-01 | 反量化與 `float(acc) * scale_xw` bitwise 相同 | `quant_test` | 同上 | A1（參考比對用 B4） |
| E0-U-DQ-02 | \|acc\| > 2^24 的捨入；finite scale 但輸出溢位 → `kNonFiniteOutput` | `quant_test` | 同上 | A1 |
| E0-U-DQ-03 | padded Y 的 padding 不變 | `quant_test` | 同上 | A1 |
| E0-U-I8-01～02 | 隨機與極值 INT8：與 INT64 reference 完全相等 | `kernel_i8_test` | 同上 | A2 + **B4** |
| E0-U-I8-03 | padded ld、子 region、非零起始值累加 | `kernel_i8_test` | 同上 | A2 + B4 |
| E0-U-I8-04 | K = 133144、全 127：acc = 2,147,479,576 | `kernel_i8_test` | 同上 | A2（+ B4） |
| E0-U-I8-05／06 | `validate_k_bound`、`validate_symmetric_int8` 的 `kRangeViolation` | `kernel_i8_test` | 同上 | A1 |
| E0-U-JOB-01 | 三個 factory 的欄位正確、同一 dtype 回傳同一個 `fn` | `compute_job_test` | 同上 | **共用**：B3 + A2 + C2a |
| E0-U-JOB-02 | `validate_job` 的錯誤與正例 | `compute_job_test` | 同上 | `validate_job` + **B2** |
| E0-U-JOB-03 | 逐一呼叫 `fn` 跑完整 plan = 單一 region 結果 | `compute_job_test` | 同上 | **共用**：B3 + A2 + B2 |
| E0-I-OPF32-01～06 | FP32 operator：容差、padded、parity、輸出先填 NaN、錯誤分類、runner 拒絕非 finite 輸入 | `operator_test` | 同上 | A3 + B1／B3 + **三種 executor**（OPF32-06 走 runner） |
| E0-I-OPW8-01～05 | W8A8 operator：bitwise、padded、compute scope exact、acc 先填垃圾、NaN 在 scan 被擋與 $2^{65}$ 溢位 | `operator_test` | 同上 | A1–A3 + B4 + 三種 executor |
| E0-I-SCOPE-01 | operator scope 的 trace 事件順序，FP32 與 W8A8 **兩種都過**才算 | `scope_test` | trace | A3 + runner W6（`timer_*` 尚未埋點） |
| E0-I-SCOPE-02／03 | compute scope 的事件；Pool 不 lazy create | `scope_test` | trace | A3 + runner + C3 |
| E0-I-REL-01 | formal candidate 對 164 個主配置做 setup／validation／teardown | `release_test` | candidate | 全部核心完成、reference platform |
| **E0-I-AFF-02** | Spawn 每次 `run()`：每個 worker 回讀 = `cpu[r]`；placement sidecar 有記錄 | **`spawn_test`** | dev-debug、dev-asan、candidate | 你的 Spawn + C1／C2a；sidecar 部分要等 runner W7 |
| **E0-S-REPEAT-02** | 同一個 Spawn 連續 1,000 次 jobs（交替 shape、dtype、partition、active_p、輸入、輸出 buffer）：每次 `threads_created == threads_joined == active_p−1` 且結果正確 | **`spawn_test`**（label 仍是 `stress`） | dev-debug、dev-asan | Spawn + **B3、A2 的 kernels 與 oracles**（ProbeJob 部分可先做） |
| **E0-S-FAULT-03** | Spawn `run()`：第 k 次建立失敗、第 r 個 worker pin 失敗 → 回傳對應錯誤、全部 join、caller 不做 region 0、下一次 `run()` 正常 | **`spawn_test`**（label 仍是 `stress`） | dev-debug、dev-asan | Spawn + **C 的 fault hooks** |

**你自己的 Spawn 檢查 vs C 的跨 executor 驗證**

- 你寫 `spawn_test.cpp` 的 3 個 Spawn 專屬 cases。
- C 寫 `executor_test.cpp` 與 `tests/stress/*` 中所有跨 executor 的 cases（E0-I-COVER-01～04、M1-01、AFF-01、AFF-03、AFF-04、SHUT、BUSY、TSAN-01…），它們用參數跑 Direct、Spawn、Pool。
  你的 Spawn 要通過這些 cases 的 Spawn 參數組，但這些 ID 的撰寫與驗收由 C 負責。
- 例如 E0-I-COVER-04 整個 ID 要 Direct、Spawn、Pool 都完成才可能 PASS；Spawn 單獨完成時，C 的 case 仍可能因 Pool 尚未完成而回報 NOT_RUN，這是正確的。

**PASS 的判讀規則**

- 一個 case 至少要執行一個 `CPULP_CHECK*`；0 個 check → FAIL。
- 呼叫別人尚未完成的函式時，用 `CPULP_REQUIRE_IMPLEMENTED(status)`；遇到 `kNotImplemented` 會變成 NOT_RUN。`void` stub（例如 B 的 kernel）會讓整個 process 以 77 結束。
- 共用 ID 的「部分完成」只算你那部分的元件檢查，**不能**寫成整個 ID PASS（[WORK_PACKAGES §1 第 7 條](../process/WORK_PACKAGES.md)）。
- 目前 Starter 的 33 passed／101 skipped 只是用來確認環境一致的例子；你開始改程式之後，自己模組的 tests 會先從 Skipped 變成 Failed，再變成 Passed。

---

## 8. 指令（WSL2 Ubuntu，在 repo 根目錄執行）

```bash
export CPULP_ARTIFACTS_ROOT="$HOME/cpulp-artifacts"
cmake --preset dev-debug
cmake --build --preset dev-debug -j
ctest --preset dev-debug -R '^E0-U-(Q|DQ)-' --output-on-failure
ctest --preset dev-debug -R '^E0-U-I8-' --output-on-failure
ctest --preset dev-debug -R '^E0-U-JOB-' --output-on-failure
ctest --preset dev-debug -R '^E0-I-OP' --output-on-failure
ctest --preset dev-debug -R '^E0-(I-AFF-02|S-REPEAT-02|S-FAULT-03)$' --output-on-failure
```

上面每個 `-R` 的數量（`ctest -N -R` 核對）：Q／DQ 15、I8 6、JOB 3、OP 11、Spawn 3。實作完成前它們會顯示 *Skipped*；**Skipped 不算 PASS**。

直接執行單一 case（看完整輸出）：

```bash
build/dev-debug/bin/tests/quant_test --list
build/dev-debug/bin/tests/quant_test --case E0-U-Q-05 --variant dev-debug
build/dev-debug/bin/tests/spawn_test --list
build/dev-debug/bin/tests/spawn_test --case E0-S-FAULT-03 --variant dev-debug
```

目前的輸出是 `[NOT_RUN] … reason=test not written: …`，exit code 77。

ASan、trace、TSan 與 release：

```bash
cmake --preset dev-asan && cmake --build --preset dev-asan -j && ctest --preset dev-asan -R '^E0-U-(Q|DQ|I8)-'
cmake --preset dev-tsan && cmake --build --preset dev-tsan -j && ctest --preset dev-tsan -R '^E0-(I-AFF-02|S-REPEAT-02|S-FAULT-03)$'
cmake --preset trace && cmake --build --preset trace -j && ctest --preset trace -R '^E0-I-SCOPE-0[123]$'
cmake --preset release-portable && cmake --build --preset release-portable -j && ctest --preset release-portable -R '^E0-U-(Q|DQ|I8)-'
```

（registry 對 Spawn 的 3 個 cases 不要求 `dev-tsan`；TSan 對 Spawn 的正式要求來自 C 的 E0-S-TSAN-01。自己先跑一次 TSan 是好習慣，不是 gate。）

交付前的範圍與 stub 檢查：

```bash
python3 -B scripts/check_responsibilities.py --wp WP-A1 --files src/quant/quantization.cpp tests/unit/quant_test.cpp
python3 -B scripts/check_responsibilities.py --wp WP-C2b --files src/runtime/spawn.cpp tests/integration/spawn_test.cpp
python3 -B scripts/check_stubs.py --build-dir build/dev-debug --list
```

在自己的 Git 分支上，也可以用 `--range origin/main..HEAD` 取代 `--files`（[CONTRIBUTING §4](../../CONTRIBUTING.md)）。

Codegen 證據（WP-A2 驗收要附）：`release-portable` build 完成後檢查 kernel 的指令，並另開一個只用來看 vectorization report 的 build 目錄
（不是 preset，也不是正式 build；只作記錄）：

```bash
mkdir -p "$CPULP_ARTIFACTS_ROOT"
objdump -d --no-show-raw-insn build/release-portable/src/kernels/CMakeFiles/cpulp_kernels.dir/i8_region.cpp.o > "$CPULP_ARTIFACTS_ROOT/i8_region.objdump.txt"
cmake -S . -B build/vecinfo -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS="-fopt-info-vec-optimized"
cmake --build build/vecinfo --target cpulp_kernels 2>&1 | grep 'i8_region'
```

目前 kernel 還是 stub，所以這些輸出現在沒有意義；實作後再附在 REVIEW.md。

---

## 9. 交付物、審查清單、除錯、teach-back

**每個 WP 交付**：patch（或 bundle／PR）＋ `REVIEW.md`（[BUILD_AND_WORKFLOW §9.3](../process/BUILD_AND_WORKFLOW.md) 模板）＋ CTest log；A2、A1 另附 vectorization／`objdump` 摘錄；Spawn 附一張一次 `run()` 的時間線圖與失敗路徑說明。

**Reviewer 會檢查（你先自己檢查）**

- [ ] 沒有乘倒數；`std::round`；先 clamp 再轉型；scale scan 明確檢查 NaN（不是只靠 `std::max`）
- [ ] 量化與反量化只碰邏輯元素；padding 不變
- [ ] `dequantize` 的 finite 判斷與乘法在同一趟，沒有第二趟掃描
- [ ] Operator 的次序與 5 類錯誤的輸出狀態完全符合 API C5
- [ ] 每次 operator 呼叫與每次 Spawn `run()` 都沒有 heap 配置（Spawn 的 OS thread 除外）
- [ ] Spawn：所有 `pthread_*` 與 affinity 回傳值都有檢查；任何失敗都 join 每一個已建 thread；caller 在失敗時不做 region 0
- [ ] Spawn：start barrier 在部分建立失敗時不會讓已建 threads 永遠卡住
- [ ] 測試真的檢查了東西（每個 case 都有 check）；NOT_RUN 沒有被寫成 PASS
- [ ] 沒有修改 C 的 `worker_start.*`、`executor.cpp`、`pool.cpp`、`fault_injection.*`

**常見失敗與除錯**

| 症狀 | 可能原因 |
|---|---|
| E0-U-Q-03 沒有回傳 `kNonFiniteInput` | 用 `std::max(m, std::fabs(x))` 找最大值：NaN 的比較永遠是 false，會被默默略過 |
| Q-07 偶爾差 1 | 用了乘倒數，或 compiler 被允許改寫除法（檢查 flags 沒有 fast-math） |
| Q-05 得到 2.5 → 2 | 用了 `std::nearbyint`／`lrint`（half-to-even），不是 `std::round` |
| I8 測試在 ASan 下報 overflow | 非零起始值違反 $|acc^{(0)}| + K\cdot127^2$ 前提，或 kernel 先以 int8 相乘 |
| OPF32-04 失敗（輸出含 NaN） | operator 沒有先清零 y |
| OPW8-05 的 `xq` 被改動 | 量化在 scan 完成前就開始了（scan 與量化必須分開兩步） |
| Spawn 測試卡住、watchdog FAIL | barrier 在第 k 次建立失敗後仍等待 `active_p − 1` 個 workers；或 abort 沒有喚醒已在等待的 threads |
| E0-S-REPEAT-02 偶爾 `threads_joined` 少 1 | 某條錯誤路徑提早 return，沒有 join |
| ASan 報 heap-use-after-free | worker 在 `run()` 返回後仍讀 `job.ctx`；或 `run()` 在 join 前就返回 |

**10 分鐘 teach-back 題目**（合併前對 B、C 講解）

1. 為什麼禁止 `x * (1/s)`？用 §6.3 的反例說明。
2. 為什麼 NaN 必須明確檢查？K 上界 133144 從哪裡來？`int32 → float` 何時不精確？
3. 畫出 `linear_w8a8` 的步驟，指出每一步出錯時 y、xq、acc 的狀態。
4. operator scope 和 compute scope 的差別是什麼？為什麼 $O - C$ 不是純量化成本？
5. 畫出 Spawn 一次 `run()` 的時間線；第 2 個 thread 建立失敗時，你怎麼保證每個已建 thread 都被 join、而且 caller 不做 region 0？

---

## 10. 和實驗設計與結果解讀的連結

**E3 的設計（RQ3）**：q-like、M ∈ {1, 8, 128}、FP32 與 W8A8；策略為 Direct1、Pool-M-P、Pool-N-P，P ∈ {4, 8}（M = 1 只有 N）。
Compute scope 的 26 個配置是新增的；operator scope 的對照沿用 E1。主要對照：q-like、M = 8、P = 4，M 與 N plan 分開（[BENCHMARK §3.6](../contracts/BENCHMARK.md)）。

| 固定 | 變動 |
|---|---|
| shape family（q-like）、輸入 X／W（同一 process block 共用）、kernel、Pool runtime、CPU map、build | scope（compute vs operator）、策略（Direct1、Pool-M、Pool-N）、P、dtype、M |

**主要分析量**（同一 session 內配對；不確定度對 session 層級的 $D_{p,s}$、$B_{C,s}$、$B_{O,s}$ 做 block bootstrap）：
$B_C = C_1 - C_p$、$B_O = O_1 - O_p$、$D_p = O_p - C_p$、$\hat A = \mathrm{mean}_p D_p$（報告未截斷值）、residual $r_p = D_p - \hat A^+$、$D_p - D_1$。
$B_O/B_C$ 只在 $S_C$ 的 interval 完全落在 [0.95, 1.05] 之外時才回報，否則標 `undefined/unstable`。

**計算範例（虛構數字，只示範公式，不是任何量測結果）**：某 session、W8A8、M = 8、P = 4，單位 µs：

| 策略 | $C_p$ | $O_p$ | $D_p$ | $B_C$ | $B_O$ | $S_C$ | $S_O$ |
|---|---|---|---|---|---|---|---|
| Direct1 | 1000 | 1400 | 400 | 0 | 0 | 1 | 1 |
| Pool-M-4 | 300 | 700 | 400 | 700 | 700 | 3.333 | 2.000 |
| Pool-N-4 | 320 | 760 | 440 | 680 | 640 | 3.125 | 1.842 |

- $\hat A = (400 + 400 + 440)/3 = 413.3$；residual：−13.3、−13.3、+26.7；$D_p - D_1$：0、0、40。
- 稀釋預測：$f = \hat A^+/(\hat A^+ + C_1) = 413.3/1413.3 = 0.2925$；Pool-M 的預測 $S_O = 1/(f + (1-f)/S_C) = 1.981$（實測 2.000），Pool-N 預測 1.927（實測 1.842）。
- 判讀：Pool-N 多出 40 µs 的 $D_p - D_1$，**不能**直接說「N 分工的量化比較慢」（量化是 caller 串行做的，與 partition 無關）。要先檢查 cache 狀態、scope 邊界、計時擾動、執行順序，再提出機制假說。單一 session 也不能下結論，要看全部 session 點與 bootstrap interval。

**統計注意事項**

- 同一 process 內的重複呼叫不是獨立樣本；單位是 session median。
- 模型「無法拒絕」不等於「已驗證」；不准事後調整斜率或門檻去保住模型。
- 跨 dtype 的 compute-scope 比值只作診斷；跨 dtype 誤差（NUMERICAL §4）只描述合成輸入，不是模型品質證據。
- Spawn 的資料屬於 RQ2：你提供 executor，不負責解讀 E2／E2a；但你的實作若有額外的每次呼叫成本（例如 barrier 設計），會直接出現在 Spawn 的延遲裡，所以設計要在 REVIEW.md 說清楚。
