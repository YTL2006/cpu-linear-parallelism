# 02 — Public API Contract v0.1（SSOT：型別、簽章、前後條件、錯誤、同步責任）

狀態：**Draft v0.1 + Revision R1（PROPOSED），待 Contract Review**；審核通過後改為 v1.0 並凍結（`08` §6）。R1 修訂處以〔R1〕標示。

- 本文件只定義**介面與可觀測行為**，不含演算法實作。
- 數值公式寫在 `03_Numerical_Contract.md`，這裡只引用。
- 測試 ID 定義在 `05_E0_Test_Plan.md`。
- 程式碼區塊是可直接轉成 C++17 header 的宣告；函式本體只出現在極少數「一行 accessor」。

共同規則（適用於所有 API）：

| 規則 | 內容 |
|---|---|
| 語言 | C++17（`-std=c++17`，無 GNU extension），Linux + Pthreads |
| 例外 | 函式庫 API 全部 `noexcept`；不拋例外、不讓例外跨越 thread。錯誤以 `Status` 回傳。〔R1〕`noexcept` 的配置函式一律使用不拋例外的配置方式（`posix_memalign`、`new (std::nothrow)`），失敗回傳 `kAllocationFailed`；`src/bench` 的內部函式**不是** `noexcept`（會用 `std::string`、`std::vector`），例外只在 `main` 統一攔截（C6） |
| 記憶體 | 熱路徑（kernel、`Executor::run`、operator 呼叫）**不配置記憶體**。配置只發生在 setup（`Matrix::allocate`、`make_executor`、`start`、prepare/workspace 函式）。Spawn 每次建立 thread 的作業系統資源是唯一例外，計入 Spawn 的 per-call 成本 |
| 借用 | `MatrixView`、`ComputeJob::ctx`、`ComputeJob::plan` 都是借用指標。呼叫端保證它們在同步呼叫返回前有效；被呼叫端保證返回後不再引用 |
| 索引 | row-major；元素 `(i,j)` 位於 `data[i*ld + j]`；`ld` 以**元素**計、`ld >= cols`；region 只改變存取範圍，從不改變 `ld` |
| 名稱 | namespace `cpulp`；常數 `kXxx`；型別 `PascalCase`；函式 `snake_case` |

---

## C0. `status.hpp` / `version.hpp`（Owner：A〔組長，Starter〕）

```cpp
// include/cpulp/version.hpp
namespace cpulp {
inline constexpr char kApiContractVersion[]      = "cpulp_api_v0.1";
inline constexpr char kFp32NumericalContract[]   = "fp32_ikj_v1";
inline constexpr char kW8A8NumericalContract[]   = "symmetric_w8a8_tensor_v1";
inline constexpr char kRawSchemaVersion[]        = "raw_v1";
inline constexpr char kMatrixVersion[]           = "matrix_v1";
}  // namespace cpulp

// include/cpulp/status.hpp
#include <cstdint>
namespace cpulp {
enum class ErrorCode : std::uint16_t {
  kOk = 0,
  kNotImplemented,         // 只允許出現在 skeleton stub；E0 視為 NOT RUN
  kInvalidArgument,        // 空指標、非法 enum
  kInvalidShape,           // 任一維度為 0；M/K/N 不一致
  kInvalidStride,          // ld < cols
  kSizeOverflow,           // extent 或 bytes 的 size_t 溢位
  kInsufficientCapacity,   // view 超出擁有者 buffer
  kAliasing,               // 輸出與輸入或 workspace 記憶體重疊
  kInvalidPlan,            // plan 不完整、重疊、空 region、active_p > capacity
  kNonFiniteInput,         // NaN / ±Inf 輸入
  kNonFiniteOutput,        // NaN / ±Inf 輸出：validation 發現，或 W8A8 dequantize 回報（03 §3.5）
  kInvalidScale,           // scale 下溢為 0、非 finite、scale 乘積下溢或溢位
  kRangeViolation,         // K 超過 INT32 上界；INT8 值為 -128
  kAllocationFailed,
  kExecutorNotStarted,
  kExecutorStopped,
  kBusy,                   // 同一個 owner thread 重入 run()（例如在 region 內呼叫 run）
  kWrongThread,            // 〔R1〕不是 owner thread 呼叫 start/run/stop（優先於 kBusy，見 C4.2）
  kThreadCreateFailed,
  kAffinityInvalidMap,     // CPU map 重複、超出 allowed set、長度不足
  kAffinitySetFailed,
  kAffinityVerifyFailed,   // 回讀的 mask 不是要求的單一 CPU
  kAffinityRestoreFailed,
  kSyncPrimitiveFailed,    // mutex / condvar / join 回傳錯誤
  kGenerationExhausted,
  kWorkerFailed,
  kPoisoned,               // 無法證明 threads 已停止；呼叫 fail_stop
  kValidationFailed,       // benchmark 或測試的正確性比對失敗
  kInternal
};

struct Status {
  ErrorCode code = ErrorCode::kOk;
  int sys_errno = 0;            // pthread_* / sched_* 回傳碼；沒有則為 0
  const char* site = nullptr;   // 靜態字串，例如 "pool.start.create"
  constexpr bool ok() const noexcept { return code == ErrorCode::kOk; }
};

const char* to_string(ErrorCode code) noexcept;

// 印出 reason 後呼叫 std::abort()。只用於「無法證明所有 threads 已停止」的情況。
[[noreturn]] void fail_stop(const Status& reason) noexcept;

// 〔R1／R1.1, F05／N03〕Skeleton 未實作標記。兩種 stub 都只能用專用巨集撰寫（定義於 status.hpp）：
//   CPULP_STUB("WP-B3 fp32_region_accumulate");          // 無回傳值或 noexcept void 函式
//     → not_implemented(what)：stderr 印出 "CPULP_NOT_IMPLEMENTED: <what>"，std::_Exit(77)
//   CPULP_STATUS_STUB("WP-A1 compute_symmetric_scale");  // 回傳 Status 的函式
//     → return Status{ErrorCode::kNotImplemented, 0, "WP-A1 compute_symmetric_scale"};
// 兩個巨集都另外產生一個 static 字串常數 "CPULP_STUB_MARKER:<what>"（標記為 used，保留在 binary 中），
// 讓 check_stubs.py 能同時在 source 與 binary 中找到它（07 §5.1）。
// 除了巨集定義本身與 tests/，src/ 中任何直接寫 ErrorCode::kNotImplemented 的地方都會被 check_stubs.py 拒絕。
inline constexpr int kExitNotImplemented = 77;   // CTest SKIP_RETURN_CODE → Not Run
[[noreturn]] void not_implemented(const char* what) noexcept;
}  // namespace cpulp
```

| 項目 | 說明 |
|---|---|
| Why | 統一錯誤表示，讓 worker 端錯誤能完整傳回 caller，並讓 raw data 記錄 `error_code` |
| I/O | `Status` 是值型別；`site` 必須是字面值，避免懸空指標 |
| 錯誤合併 | 一個呼叫遇到多個錯誤時，`Status` 保留**第一個**；清理過程的錯誤另放在 `ExecutionInfo::cleanup_status` |
| E0 | E0-U-STATUS-01（每個 code 都有字串、`fail_stop` 在 death test 中 abort） |
| Dependency | 無 |

---

## C1. `matrix.hpp` — MatrixView / Matrix / Shape（Owner：B）

```cpp
#include <cstddef>
#include <cstdint>
#include "cpulp/status.hpp"
namespace cpulp {

template <class T>
struct MatrixView {
  T* data = nullptr;          // 借用；唯讀輸入用 const T
  std::size_t rows = 0;
  std::size_t cols = 0;
  std::size_t ld = 0;         // leading dimension，單位：元素；row-major
};
using F32View      = MatrixView<float>;
using ConstF32View = MatrixView<const float>;
using I8View       = MatrixView<std::int8_t>;
using ConstI8View  = MatrixView<const std::int8_t>;
using I32View      = MatrixView<std::int32_t>;
using ConstI32View = MatrixView<const std::int32_t>;

struct Shape { std::size_t m = 0, k = 0, n = 0; };

// 一行 accessor（唯一在 header 內有本體的函式）
template <class T>
MatrixView<const T> as_const(const MatrixView<T>& v) noexcept {
  return MatrixView<const T>{v.data, v.rows, v.cols, v.ld};
}

// (rows-1)*ld + cols，含溢位檢查；rows/cols 為 0 → kInvalidShape；ld < cols → kInvalidStride
Status required_extent(std::size_t rows, std::size_t cols, std::size_t ld,
                       std::size_t* elements) noexcept;

// view 的 extent 必須 <= capacity_elements（從 v.data 起算）
template <class T>
Status validate_view(const MatrixView<T>& v, std::size_t capacity_elements) noexcept;

// GEMM 一致性：x.cols == w.rows、y.rows == x.rows、y.cols == w.cols；
// 輸出不得與任一輸入重疊；回傳 shape
Status validate_gemm_fp32(const ConstF32View& x, const ConstF32View& w,
                          const F32View& y, Shape* shape) noexcept;
Status validate_gemm_i8(const ConstI8View& xq, const ConstI8View& wq,
                        const I32View& acc, Shape* shape) noexcept;

// 記憶體範圍 [begin, begin+bytes) 與重疊判斷（非 template，供 operator 檢查 workspace）
struct ByteRange { const void* begin = nullptr; std::size_t bytes = 0; };
template <class T>
Status view_byte_range(const MatrixView<T>& v, ByteRange* out) noexcept;
bool ranges_overlap(const ByteRange& a, const ByteRange& b) noexcept;

// 只把邏輯元素（每列前 cols 個）設為 0；不碰 padding
template <class T>
void zero_logical(const MatrixView<T>& v) noexcept;

// 〔R1, F04〕逐元素檢查邏輯元素皆為 finite；任一 NaN / ±Inf → kNonFiniteInput。
// O(rows*cols)；只在 setup 使用（FP32 X、W 與 W8A8 的 W），不在 operator 計時內。
Status validate_finite(const ConstF32View& v) noexcept;

// 擁有者：64-byte 對齊；不可複製、可移動；allocate 後內容未初始化
template <class T>
class Matrix {
 public:
  static constexpr std::size_t kAlignmentBytes = 64;
  Matrix() noexcept = default;
  Matrix(const Matrix&) = delete;
  Matrix& operator=(const Matrix&) = delete;
  Matrix(Matrix&& other) noexcept;
  Matrix& operator=(Matrix&& other) noexcept;
  ~Matrix();

  // capacity = rows * ld 元素；ld >= cols。〔R1, F12〕語意：
  //  - out 必須非空且 out->empty()，否則 kInvalidArgument（不隱性釋放既有資料）
  //  - rows*ld*sizeof(T) 溢位 → kSizeOverflow；posix_memalign 失敗 → kAllocationFailed
  //  - 任何失敗時 *out 保持不變；成功時內容未初始化（first-touch 由呼叫端負責）
  static Status allocate(std::size_t rows, std::size_t cols, std::size_t ld,
                         Matrix* out) noexcept;
  MatrixView<T> view() noexcept;
  MatrixView<const T> view() const noexcept;
  std::size_t capacity_elements() const noexcept;
  bool empty() const noexcept;
 private:
  T* data_ = nullptr;
  std::size_t rows_ = 0, cols_ = 0, ld_ = 0;
};
}  // namespace cpulp
```

**Template 實作位置**：除 `as_const` 外，header 只放宣告；所有 template 都在 `src/core/matrix.cpp` **明確實例化**（explicit instantiation）。這樣 B 實作時不必修改由組長守門的 header。實例化的範圍依「是否寫入元素」區分：

- 唯讀的 `validate_view`、`view_byte_range`：`float`、`std::int8_t`、`std::int32_t` 及其 `const` 版本（const view 也需要驗證與計算範圍）。
- 會寫入元素的 `zero_logical`，以及擁有記憶體的 `Matrix<T>`：只有非 const 的 `float`、`std::int8_t`、`std::int32_t`。
- **沒有** `Matrix<const T>`。唯讀存取一律經由 `Matrix<T>::view() const` 取得 `MatrixView<const T>`。

| 項目 | 說明 |
|---|---|
| Why | 一種表示法涵蓋 contiguous 與 padded 矩陣，並把「global stride 不可改」寫進型別使用方式 |
| Inputs / Outputs | View 不擁有記憶體；`Matrix` 擁有並負責釋放 |
| Preconditions | `rows, cols > 0`；`ld >= cols`；view 的 extent 不超過擁有者容量 |
| 〔R1, F12〕Capacity 責任 | `MatrixView` **不攜帶容量**，所以 `validate_gemm_*` 與 operator 的 O(1) 檢查**無法**驗證容量。契約：傳入 kernel、executor 與 operator 的每個 view，必須在 setup 時以 `Matrix::view()` 取得，或已用 `validate_view(v, capacity)` 對其擁有者容量驗證過；這是呼叫端的 precondition。違反時屬 undefined behaviour，由 E0 的 `GuardedMatrix` canary 與 ASan 偵測 |
| 〔R1, F04〕Finite 責任 | `validate_finite` 是 FP32 輸入 finite 要求的**唯一**執行點（`03` §5）；呼叫端在 setup 呼叫一次，之後輸入不得再被寫入 |
| Postconditions | `validate_*` 不修改任何資料；`zero_logical` 只寫邏輯元素 |
| Ownership / lifetime | 借用的 view 必須在使用它的同步呼叫返回前有效；`Matrix` 移動後原物件為 empty |
| Global stride | 子區域由 `Region` 表達，**從不**建立「ld = tile 寬度」的 view |
| Contiguous vs padded | contiguous：`ld == cols`（正式量測固定使用）；padded：`ld > cols`（只在 E0 測試，padding 填 sentinel 檢查未被讀寫） |
| Synchronization | 無；多 thread 同時讀同一 view 安全，寫入範圍由 plan 保證 disjoint |
| Errors | `kInvalidShape`、`kInvalidStride`、`kSizeOverflow`、`kInsufficientCapacity`、`kAliasing`、`kAllocationFailed`、`kInvalidArgument`（allocate 到非空物件）、`kNonFiniteInput`（`validate_finite`）。〔釐清〕`kSizeOverflow` 有兩個不同的條件：`required_extent` 檢查 `(rows-1)*ld + cols`；`Matrix::allocate` 檢查容量 `rows*ld` 與位元組數 `rows*ld*sizeof(T)`。前者不溢位時後者仍可能溢位，例如 64-bit `size_t` 下 rows=2、cols=1、ld=2^63（E0-U-MAT-04） |
| E0 | E0-U-MAT-01～10 |
| Dependency | `status.hpp` |

---

## C2. `partition.hpp` — Region / PartitionPlan（Owner：B）

```cpp
#include <array>
#include <cstddef>
#include "cpulp/matrix.hpp"
namespace cpulp {

inline constexpr std::size_t kMaxParticipants = 64;

enum class PartitionKind : std::uint8_t {
  kNone,   // Direct 1T：requested_p 必須為 1，單一 region = 全部輸出
  kM,      // 沿 output rows 切；每個 region 含全部 N
  kN       // 沿 output columns 切；每個 region 含全部 M
};

// half-open：[m_begin, m_end) × [n_begin, n_end)；K 一律是完整的 [0, K)
struct Region {
  std::size_t m_begin = 0, m_end = 0;
  std::size_t n_begin = 0, n_end = 0;
};

struct PartitionPlan {
  Shape shape;
  PartitionKind kind = PartitionKind::kNone;
  std::size_t requested_p = 0;   // 使用者要求的 participants 數（含 caller）
  std::size_t active_p = 0;      // 實際參與者數 = kNone:1, kM:min(P,M), kN:min(P,N)
  std::array<Region, kMaxParticipants> regions{};  // [0, active_p) 有效；region 0 = caller
};

Status make_plan(const Shape& shape, PartitionKind kind,
                 std::size_t requested_p, PartitionPlan* out) noexcept;

// 覆蓋完整、無重疊、無空 region、索引在 shape 內、active_p 規則正確
Status validate_plan(const PartitionPlan& plan) noexcept;
}  // namespace cpulp
```

**分工規則（凍結候選，`08` D-04、D-05）**

設被切的維度長度為 `L`（kM 時 `L = M`，kN 時 `L = N`），`a = active_p = min(requested_p, L)`，`q = L / a`，`r = L % a`：

- participant `i`（`0 <= i < a`）分到長度 `q + (i < r ? 1 : 0)` 的連續區段，依 `i` 遞增排列。
- 區段的起點是前面所有區段長度的總和。
- 另一個維度完整覆蓋。
- `participant 0` = caller。

| 項目 | 說明 |
|---|---|
| Why | 把「誰寫哪些 output」變成可窮舉驗證的資料，executor 只負責把 region `i` 交給 participant `i` |
| Inputs | `shape`（各維 > 0）、`kind`、`requested_p ∈ [1, kMaxParticipants]` |
| Outputs | `out->regions[0..active_p)` |
| Preconditions | `kNone` 需 `requested_p == 1` |
| Postconditions | 每個 output element 恰好屬於一個 region；每個 region 非空；不切 K；`requested_p` 與 `active_p` 都保存 |
| Requested vs Active | `M=1` 的 kM plan 得到 `active_p = 1`（退化控制，只在 E0 使用）；`requested_p > L` 時 `active_p = L` |
| Ownership | Plan 是值型別，由 caller 擁有；executor 只借用 |
| Synchronization | Plan 在 setup 建立後不可修改；多 thread 只讀 |
| Errors | `kInvalidShape`、`kInvalidArgument`（requested_p 越界或 kNone 的 P≠1）、`kInvalidPlan`（validate 失敗） |
| E0 | E0-U-PLAN-01～07 |
| Dependency | `matrix.hpp` |

---

## C3. Kernel 與 ComputeJob

### C3.1 `compute_job.hpp`（Owner：A〔組長，契約檔〕；factory 由各 kernel owner 定義）

```cpp
#include "cpulp/partition.hpp"
namespace cpulp {

// 由 participant 呼叫：處理 region 內所有 output、完整 K。
// 必須 noexcept；不得配置記憶體、加鎖、等待或寫入 region 以外的 output。
using RegionFn = void (*)(const void* ctx, const Region& region) noexcept;

enum class JobKind : std::uint8_t { kFp32, kI8, kEmpty, kTestProbe };

struct ComputeJob {
  RegionFn fn = nullptr;               // 同一 datatype 的三種 executor 收到同一個函式指標
  const void* ctx = nullptr;           // 借用：Fp32RegionArgs / I8RegionArgs / nullptr(empty)
  const PartitionPlan* plan = nullptr; // 借用
  JobKind kind = JobKind::kEmpty;
};

struct Fp32RegionArgs { ConstF32View x; ConstF32View w; F32View y; };
struct I8RegionArgs   { ConstI8View xq; ConstI8View wq; I32View acc; };

// 宣告在此；定義分別在 src/kernels/fp32_region.cpp（B）、i8_region.cpp（A）、
// src/runtime/empty_job.cpp（C）。args 與 plan 必須活到 Executor::run 返回。
ComputeJob make_fp32_job(const Fp32RegionArgs* args, const PartitionPlan* plan) noexcept;
ComputeJob make_i8_job(const I8RegionArgs* args, const PartitionPlan* plan) noexcept;
ComputeJob make_empty_job(const PartitionPlan* plan) noexcept;

// 只檢查可觀測的欄位：fn、plan 非空；*plan 通過 validate_plan；kind 是宣告的 JobKind 值；
// kFp32／kI8／kTestProbe 的 ctx 非空（kEmpty 的 ctx 可為 nullptr）。ctx 實際指向的型別與存活期間
// 無法在執行期驗證，屬於 factory 與呼叫端的前提（見下表）。
Status validate_job(const ComputeJob& job) noexcept;
}  // namespace cpulp
```

**`validate_job` 的檢查範圍**〔釐清〕：`ctx` 是型別抹除的 `const void*`，執行期看不到它指向什麼型別。本契約不為了「驗證」而加入 tag、magic number 或 `std::variant`，也不 reinterpret `ctx` 去猜它的型別。

| 項目 | 處理 | 失敗時 |
|---|---|---|
| `fn == nullptr`、`plan == nullptr` | 檢查 | `kInvalidArgument` |
| `validate_plan(*plan)` 失敗 | 檢查 | `kInvalidPlan` |
| `kind` 不是宣告的 `JobKind` 值 | 檢查 | `kInvalidArgument` |
| `kind` 為 `kFp32`、`kI8` 或 `kTestProbe`，但 `ctx == nullptr` | 檢查 | `kInvalidArgument` |
| `fn` 是否為該 kind 的 factory trampoline | 可以檢查，但不強制；不得因此讓 `src/core` 依賴 kernels 或 runtime library；`kTestProbe` 的 `fn` 由測試提供，不比對 | `kInvalidArgument` |
| `ctx` 實際指向的型別、物件是否仍存活 | **不檢查**（無法檢查） | 呼叫端前提：job 只能由對應的 factory（或 ProbeJob）建立；args 與 plan 活到 `run()` 返回 |

實作位置：`src/core/compute_job.cpp`（A，見 `06` §4「Starter 補完」）。

### C3.2 `kernel_fp32.hpp`（Owner：B）

```cpp
namespace cpulp {
inline constexpr char kFp32KernelId[] = "fp32_ikj_unpacked_v1";

// 對 region 內每個 (i,j)：y[i][j] += Σ_{k=0}^{K-1} x[i][k] * w[k][j]，
// 以 i → k → j 的迴圈次序（ikj），k 嚴格遞增。數值規則見 03 §2。
void fp32_region_accumulate(const ConstF32View& x, const ConstF32View& w,
                            const F32View& y, const Region& region) noexcept;
}  // namespace cpulp
```

### C3.3 `kernel_i8.hpp`（Owner：A）

```cpp
namespace cpulp {
inline constexpr char kI8KernelId[] = "i8i8i32_ikj_unpacked_v1";

// 對 region 內每個 (i,j)：acc[i][j] += Σ_k int32(xq[i][k]) * int32(wq[k][j])，ikj 次序。
// 數值規則見 03 §3.4。
void i8_region_accumulate(const ConstI8View& xq, const ConstI8View& wq,
                          const I32View& acc, const Region& region) noexcept;
}  // namespace cpulp
```

| 項目 | 說明 |
|---|---|
| Why | 「共用 arithmetic」靠同一個函式指標實現；kernel 不知道自己被哪種 executor 呼叫 |
| Inputs / Outputs | 借用的三個 view 與一個 region；只寫 region 範圍內的輸出元素 |
| Preconditions | 由**呼叫鏈上游**保證，kernel 不檢查（debug build 以 `assert` 檢查）：views 通過 `validate_gemm_*`；region 屬於已驗證的 plan；**region 內的輸出已清零**（若要得到 `XW`）；INT8 路徑另需 `K <= 133144` 且輸入不含 -128。〔釐清〕INT8 的 acc 起始值若非零，另需每個 element 滿足 `|acc0| + K*127*127 <= INT32_MAX`（以 int64 計算，`03` §3.4），確保每個前綴都不溢位；kernel 不在熱路徑逐元素檢查 |
| Postconditions | 累加語意：輸出 = 原值 + region 內的乘積和。正確結果需要上游先清零 |
| 輸出初始化責任 | **不屬於 kernel**。Operator scope 由 wrapper 清零；compute scope 由 benchmark 在計時外清零（`04` §2） |
| Shared backend | 三種 executor 只能經由 `make_fp32_job` / `make_i8_job` 取得 job；禁止在 executor 內另寫運算迴圈 |
| Thread safety | 多個 participants 同時以**互不重疊的 region** 呼叫是安全的；同一 region 不可被兩個 thread 同時呼叫 |
| Errors | 無回傳值。非法使用屬於 precondition violation（debug build 中止；release 為 undefined behaviour，由 E0 抓出） |
| 〔R1, F05〕Skeleton stub | `void noexcept` 函式無法回傳 `kNotImplemented`，所以 WP-0 的 stub **不得**是空本體（空本體會讓輸出維持清零狀態，看似成功）。Stub 一律呼叫 `CPULP_STUB("WP-B3 fp32_region_accumulate")`，也就是 `not_implemented()`：印出訊息並以 exit 77 結束 process；回傳 `Status` 的函式則用 `CPULP_STATUS_STUB(...)`。測試因此顯示 Not Run，runner 以非零結束並把 session 標為 `not_run`；兩類 stub 都會被 `check_stubs.py` 計數（〔R1.1, N03〕`07` §5.1） |
| Kernel identity | `kFp32KernelId`、`kI8KernelId` 寫入每筆 raw data。改變迴圈次序、向量化方式或 ISA 旗標都必須升版本並重建所有 matched baselines（P §4.1） |
| E0 | E0-U-F32-01～08、E0-U-I8-01～06、E0-U-JOB-01～03 |
| Owner | FP32：B；INT8：A；`compute_job.hpp` 宣告：組長 |
| Dependency | `matrix.hpp`、`partition.hpp` |

---

## C4. Executor 與 Affinity

### C4.1 `affinity.hpp`（Owner：C）

```cpp
#include <pthread.h>
#include <sched.h>   // cpu_set_t（Linux；需要 _GNU_SOURCE，由 CMake 定義）
#include <array>
#include "cpulp/partition.hpp"
namespace cpulp {

struct CpuSet { cpu_set_t bits; };

struct CpuMap {
  std::size_t size = 0;
  std::array<int, kMaxParticipants> cpu{};   // cpu[0] = caller；cpu[r] = worker r
};

Status get_current_thread_affinity(CpuSet* out) noexcept;
Status set_current_thread_affinity(const CpuSet& set) noexcept;          // 用於恢復
Status pin_current_thread_and_verify(int cpu, CpuSet* observed) noexcept; // 設定 {cpu} 並回讀
Status validate_cpu_map(const CpuMap& map, const CpuSet& allowed,
                        std::size_t participants_needed) noexcept;        // 不重複、在 allowed 內、長度足夠
Status parse_cpu_map(const char* text, CpuMap* out) noexcept;            // 例："0,2,4,6"
Status format_cpu_set(const CpuSet& set, char* buffer, std::size_t size) noexcept; // 寫入 manifest
bool cpu_set_equals_single(const CpuSet& set, int cpu) noexcept;

// 〔R1, F02〕Caller placement 從 executor 拆出，成為獨立的 setup／teardown 步驟，
// 讓 sequence_total_v1 能以「caller affinity 保存」作為第一個計時操作（04 §2.6）。
class CallerPlacement {
 public:
  CallerPlacement() noexcept = default;
  CallerPlacement(const CallerPlacement&) = delete;
  CallerPlacement& operator=(const CallerPlacement&) = delete;
  // 〔R1.1, N01〕affinity 是 per-thread 屬性，只能由 owner thread 恢復：
  //  - 未 acquired，或已 release：無動作
  //  - 仍 acquired 且目前 thread == owner：呼叫 release()；失敗 → fail_stop
  //  - 仍 acquired 且目前 thread != owner：fail_stop（無法替另一個 thread 恢復 mask）
  ~CallerPlacement();

  // 在呼叫它的 thread（即 owner thread）上：
  // 1) 保存原 mask（作為之後所有 worker pinning 的 allowed set）
  // 2) validate_cpu_map(map, 原 mask, participants)
  // 3) pin 到 map.cpu[0] 並回讀
  // 任一步失敗：已改變的 mask 恢復後才返回，物件保持未 acquired。
  Status acquire(const CpuMap& map, std::size_t participants) noexcept;

  // 恢復原 mask 並回讀；重複呼叫為成功 no-op；必須由 owner thread 呼叫（否則 kWrongThread）。
  Status release() noexcept;

  bool acquired() const noexcept;
  const CpuSet& original_allowed() const noexcept;   // 保存的原 mask
  const CpuMap& map() const noexcept;
  pthread_t owner_thread() const noexcept;
  int caller_observed_cpu() const noexcept;          // 回讀後的唯一 CPU；未 acquired 為 -1
};
}  // namespace cpulp
```

### C4.2 `executor.hpp`（共用 Executor 介面：C 實作基底／Direct／Pool；A 實作 Spawn/Join）

```cpp
#include <memory>
#include "cpulp/affinity.hpp"
#include "cpulp/compute_job.hpp"
namespace cpulp {

enum class ExecutorKind : std::uint8_t { kDirect, kSpawn, kPool };
enum class AffinityPolicy : std::uint8_t {
  kPinAndVerify,      // 正式與 E0 唯一允許的設定
  kNoPinDiagnostic    // 只限 diagnostic mode，raw data 必須標示
};

struct ExecutorConfig {
  ExecutorKind kind = ExecutorKind::kDirect;
  std::size_t capacity = 1;          // participants 上限（含 caller）；Direct 必須為 1
  AffinityPolicy affinity = AffinityPolicy::kPinAndVerify;
  // 〔R1〕CPU map 改由 CallerPlacement 提供（start() 的參數），不在 config 中重複
};

struct ExecutionInfo {
  std::size_t requested_p = 0;       // 取自 plan
  std::size_t active_p = 0;          // 取自 plan
  std::size_t threads_created = 0;   // Spawn = active_p - 1；Direct/Pool = 0
  std::size_t threads_joined = 0;    // Spawn 每次呼叫必須等於 threads_created
  std::uint64_t generation = 0;      // Pool 的 job generation；其他為 0
  Status status;                     // 第一個錯誤
  Status cleanup_status;             // 清理期間的第一個錯誤
};

// 〔R1〕只描述 workers；caller 的 placement 由 CallerPlacement 報告
struct WorkerAffinityReport {
  std::size_t workers = 0;           // Pool：start 時；Spawn：最近一次 run
  std::array<int, kMaxParticipants> worker_requested_cpu{};  // 索引 r = participant r（r >= 1）
  std::array<int, kMaxParticipants> worker_observed_cpu{};   // 回讀後的唯一 CPU；失敗為 -1
};

class Executor {
 public:
  // 〔R1.1, N01〕基底解構子不做任何 thread cleanup，也不呼叫任何 virtual 函式（見下方「解構政策」）
  virtual ~Executor() = default;
  virtual ExecutorKind kind() const noexcept = 0;
  virtual std::size_t capacity() const noexcept = 0;
  virtual const char* wait_policy() const noexcept = 0;  // "none" | "spawn_start_barrier_v1+join" | "blocking_condvar_v1"
  virtual const char* sync_impl_id() const noexcept = 0; // 〔R1, F03〕例如 "pool_percv_v1"、"pool_broadcast_v1"；寫入 raw data

  // Setup。placement 必須已 acquired，且呼叫者必須是 placement.owner_thread()（否則 kWrongThread）；
  // placement.map().size >= capacity。Direct／Spawn：只記錄 owner 與 map，不建立 thread。
  // Pool：建立 capacity-1 個 workers；worker r 自行 pin 到 map.cpu[r] 並回讀（以 placement 保存的
  // 原 mask 判斷合法性，不依賴繼承的單 CPU mask），全部 ready 後才返回（不 lazy create）。
  // 失敗：喚醒並 join 已建 workers 後返回錯誤，物件進入 Stopped；caller 的 mask 不受影響。
  // 成功時把 placement.owner_thread()（即呼叫者）記錄為 executor 的 owner thread；失敗時不記錄（見前置檢查表）。
  virtual Status start(const CallerPlacement& placement) noexcept = 0;

  // 同步執行：caller 執行 regions[0]，worker r 執行 regions[r]（1 <= r < active_p）；
  // 全部完成後才返回，返回後任何 thread 都不再引用 job.ctx 或 job.plan。
  virtual Status run(const ComputeJob& job, ExecutionInfo* info) noexcept = 0;

  // Teardown：Pool 喚醒並 join 所有已建 workers。重複呼叫為成功 no-op。
  // 〔R1〕不再恢復 caller mask（由 CallerPlacement::release 負責，必須在 stop 之後呼叫）。
  virtual Status stop() noexcept = 0;

  virtual const WorkerAffinityReport& worker_affinity_report() const noexcept = 0;
};

// 只配置物件（new (std::nothrow)；失敗 → kAllocationFailed），不建立 threads、不改 affinity。
Status make_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;
}  // namespace cpulp
```

**Setup 與 teardown 的唯一順序**〔R1, F02〕（主矩陣與 E2a 共用；計時位置見 `04` §2）

```
placement.acquire(map, P)      // caller 保存、驗證、pin、回讀
  … 配置與 first-touch、weight preparation、plan …
make_executor(config) → executor->start(placement)   // Pool：workers 建立／pin／ready
  … run()* …
executor->stop()                // Pool：shutdown、喚醒、join
  … 釋放 buffers、workspace、prepared weights、executor 物件 …
placement.release()             // 恢復 caller 原 mask 並回讀
```

**解構政策〔R1.1, N01〕**

C++ 規則：在基底類別 `Executor` 的解構子執行時，derived 部分（`PoolExecutor` 的 mutex、condvar、worker handles 等成員）**已經被解構**，物件的動態型別已退回 `Executor`。此時呼叫 virtual 函式只會分派到基底版本；呼叫 pure virtual 的 `stop()` 是 undefined behaviour（常見結果是 "pure virtual method called" 後 abort）。即使改成非 pure，也會在 derived state 已銷毀後才嘗試 join。所以 r0／R1 的「基底解構子呼叫 `stop()`」是錯誤設計。

R1.1 政策：

1. **明確 stop 是必要條件**：owner thread 必須在釋放任何借用資料（job args、plan、輸出、workspace、prepared weights）**之前**呼叫 `stop()`，並確認回傳 OK；之後才可以釋放資源、`placement.release()`、銷毀 executor 物件（順序見上方「唯一順序」）。所有正常與錯誤的 teardown 路徑都必須遵守（`04` §2.3 T1–T3、§2.6 Q8–Q10）。
2. **基底解構子**：`= default`，不做任何 cleanup、不呼叫 virtual 函式。
3. **Derived 解構子**（每個擁有 thread 或同步物件的類別各自定義，例如 `PoolExecutor::~PoolExecutor()`）：
   - 狀態為 `Created`、`Stopped`、或 `start()` 失敗後的 Stopped：此時已證明沒有存活的 worker，只釋放自己的同步物件與控制區塊。可以由任何 thread 執行。
   - 狀態為 `Ready`（沒有呼叫 `stop()`）：**`fail_stop("executor destroyed while Ready")`**。不在解構子裡嘗試 join，原因有二：(a) 解構子可能由非 owner thread 呼叫，違反單一 owner 規則；(b) 走到這裡代表呼叫端的 teardown 順序已經錯了，借用資料可能已被釋放，「默默修好」會掩蓋 bug。Fail-stop 與 P §4.2「若無法確認停止，終止該 benchmark process」一致。
   - 狀態為 `Poisoned`：`fail_stop`（已無法證明 quiescence）。
4. **Spawn 與 Direct**：`run()` 返回後沒有任何存活的 thread，所以它們的 derived 解構子只釋放控制區塊；若在 `run()` 進行中被銷毀（只可能是呼叫端的嚴重錯誤，例如在 region 內銷毀 executor），以 `fail_stop` 處理。
5. **測試**：E0-S-SHUT-05～07（`05` §5）以 death test（在子 process 中執行並檢查 SIGABRT 與訊息）驗證上述行為；E0-U-AFF-07 驗證 `CallerPlacement` 的解構規則。

**狀態機**

```
Created ──start(placement) 成功──► Ready ──run()* ──► Ready ──stop()──► Stopped
   │                                                              ▲
   └──start() 失敗（已 join 所有已建 threads）────────────────────┘
任何無法證明 quiescence 的情況 ──► Poisoned → fail_stop()
在 Ready 狀態被解構 ──► fail_stop()（〔R1.1〕不嘗試隱性 cleanup）
```

〔釐清〕狀態機沒有 Stopped → Ready 的轉移：已 `stop()` 或 `start()` 失敗的物件不再重新啟動，需要再次執行時建立新的 executor（E0-S-SHUT-01 依此定義）。

**三種 executor 的語意**

| 項目 | Direct | Spawn/Join | Persistent Pool |
|---|---|---|---|
| `capacity` | 必須為 1 | P | P |
| `start(placement)` | 驗證 placement 與 owner thread | 同 Direct（不建立 workers） | 同 Direct，另建立 `capacity-1` 個 workers；每個 worker **自行** pin 並回讀，回報 ready；全部 ready 才返回 |
| `run()` 的 plan | `active_p == 1` | `active_p <= capacity` | `active_p <= capacity` |
| 每次 `run()` | caller 直接呼叫 `fn(ctx, regions[0])` | 建立 `active_p-1` 個 threads（thread r 負責 region r）→ 每個自行 pin 並回讀 → 全部 ready 後通過 start barrier → caller 做 region 0 → join 全部 | 發布 job（generation +1）→ 讓 workers 1…active_p−1 得知新 job（通知方式見下）→ caller 做 region 0 → 等待完成計數歸零 |
| `active_p == 1` | — | caller fast path：不建立 thread | caller fast path：不發布 job |
| 閒置 workers | — | — | Pthreads mutex/condvar blocking wait |
| `stop()` | 無資源 | 無常駐資源 | 設 shutdown → 喚醒全部（含從未分到工作的）→ join 每個已建 thread |

**Pool 的 worker 對應與通知（〔R1, F03〕規範性語意）**

1. **外部保證**：在 Pool 的整個生命週期，worker index `r`（1 ≤ r < capacity）是固定的一個 OS thread，且固定 pin 在 `map.cpu[r]`。每次 `run()`，`regions[r]`（1 ≤ r < active_p）由 worker `r` 執行，`regions[0]` 由 caller 執行。
2. **不要求「signal N 次剛好喚醒 workers 1…N」**：POSIX condition variable 不保證被 `pthread_cond_signal` 喚醒的是哪一個 waiter，也可能有 spurious wakeup。因此正確性**不得**依賴喚醒順序或喚醒次數。允許的實作：
   - (a) 每個 worker 一個 condition variable（individual notification）；或
   - (b) 共用 condition variable ＋ `pthread_cond_broadcast`，每個 worker 醒來後以 predicate 判斷「generation 已前進 **且** 自己的 index `r < active_p`」。
   兩者都必須以 predicate 迴圈處理 spurious wakeup。
3. **Inactive workers**（`r >= active_p`）可以被喚醒、可以讀取 executor 自有的控制欄位（generation、active_p、shutdown），但**不得**讀取 `job.ctx`、`job.plan`、或 job 指向的任何借用 buffer，也不得執行任何 region，也不得遞減完成計數。
4. **完成**：只有 active workers 遞減完成計數；caller 在 region 0 完成後等待計數歸零。
5. **效能紀錄**：(a) 與 (b) 的喚醒成本不同，屬於 Pool 實作的一部分。選定的實作以 `sync_impl_id()` 記入每筆 raw data，並在 pilot 前凍結（`08` DF-05）。這不改變研究目標：比較對象仍是 blocking-wait Pool。
6. **Synchronization note**（C 在 WP-C3 交付時必須附上）：mutex／condvar 的數量與保護範圍、每個 wait 的 predicate、job 發布 → worker 讀取 → 完成 → caller 返回的 happens-before 論證、inactive workers 不觸碰借用資料的理由、shutdown 時如何確保每個 worker 都被喚醒。

**`run()` 的前置檢查順序（〔R1, F08〕凍結，先檢查者優先回傳）**

| 順序 | 條件 | 回傳 | 輸出是否被修改 |
|---|---|---|---|
| 1 | 已記錄 owner（`start()` 曾經成功），且呼叫者不是 owner thread（`pthread_equal` 比對） | `kWrongThread` | 否 |
| 2 | 從未成功 `start()`（Created）；`start()` 失敗後或已 `stop()`（Stopped） | `kExecutorNotStarted`；`kExecutorStopped` | 否 |
| 3 | 同一 owner thread 重入（例如在 `regions[0]` 執行中再次呼叫 `run`） | `kBusy` | 否（外層呼叫照常完成） |
| 4 | `validate_job` 失敗；`plan.active_p > capacity`；Direct 收到 `active_p != 1` | `kInvalidArgument`／`kInvalidPlan` | 否 |

說明〔owner 綁定規則；釐清〕：

- **何時記錄 owner**：`start(placement)` **成功**時記錄，值等於 `placement.owner_thread()`，之後不變。所以第 1 步的比對是無競爭的唯讀操作。
- **還沒有 owner 時**：從未成功 `start()` 的 executor 沒有 owner，任何 thread 呼叫 `run()` 都得到 `kExecutorNotStarted`。`start()` 失敗後物件為 Stopped，同樣沒有 owner，`run()` 得到 `kExecutorStopped`。
- **有 owner 之後**：第 1 步優先。另一個 thread 在任何時候呼叫都得到 `kWrongThread`，不論 executor 是否忙碌、是否已 `stop()`。因此 `kBusy` 只會由 owner 重入造成。
- **`stop()`**：套用同一規則。有 owner 時，非 owner 呼叫 → `kWrongThread`。沒有 owner 時（Created，或 `start()` 失敗後），`stop()` 是成功的 no-op，不改變狀態。
- **`start()` 自己的檢查**：呼叫者必須是 `placement.owner_thread()`，否則 `kWrongThread`。

| 項目 | 說明 |
|---|---|
| Why | 三種 runtime 介面完全相同，benchmark loop 只需一份程式；lifecycle 差異完全由實作承擔 |
| 共同 ComputeJob | 所有 executor 只接受 `ComputeJob`，看不到 datatype |
| Synchronous completion | `run()` 返回時，所有 active participants 已完成，且 job 發布與完成之間建立 happens-before：worker 讀到的是本次 job；caller 看到全部輸出 |
| Caller participation | `P = caller + (P-1) workers`，沒有專用 coordinator |
| Thread 規則 | `CallerPlacement::acquire`、`start / run / stop`、`CallerPlacement::release` 必須由同一個 owner thread 呼叫；不支援多 producer、nested dispatch、async cancellation；前置檢查順序見上表 |
| Ownership / lifetime | Executor 擁有 pthread handles 與同步物件；caller 擁有 placement、job、args、plan 與所有 buffers；`run` 返回後 executor 不保留任何借用指標；`placement` 必須活到 `stop()` 之後 |
| Per-call allocation | Direct、Pool：無。Spawn：只有作業系統建立 thread 的資源，計入 Spawn 的 per-call 成本；控制區塊在 `start()` 預先配置 |
| Affinity | caller 由 `CallerPlacement` 固定於 `cpu[0]`；worker `r` 固定於 `cpu[r]`，不依賴繼承的 mask；Pool 的 worker pinning 屬 setup，Spawn 的屬 per-call（P §4.2） |
| 失敗傳遞 | 所有 pthread 與 affinity 回傳值都要檢查。Spawn 第 k 次建立或任一 pin 失敗：設 abort、喚醒所有已建 threads、join 全部，返回錯誤；caller 不做 region 0；executor 仍為 Ready。Pool `start()` 部分失敗：喚醒並 join 已建 workers 後返回錯誤，物件進入 Stopped。兩者都不改變 caller mask；呼叫端之後照常 `placement.release()` |
| Poisoned | lock / condvar / join 失敗而無法證明停止時，`fail_stop()`，不返回、不釋放可能仍被使用的 buffers（P §4.2） |
| 錯誤時的輸出 | 前置檢查錯誤（上表第 1–4 步）保證 `run()` 本身沒有修改輸出；dispatch 後的錯誤視為輸出無效。〔釐清〕這只描述 `run()` 被呼叫當下之後的行為；operator 在呼叫 `run()` 之前已經清零輸出，operator 層的保證見 C5 Errors |
| Generation | 64-bit 單調遞增；理論上耗盡前回傳 `kGenerationExhausted`（實務不會發生，但契約要寫） |
| Internal sync details | mutex/condvar 數量、slot 配置、通知方式 (a)/(b) 由 C 決定（`08` DF-05），只要滿足上面的規範性語意、通過 `05` 的測試並維持 blocking policy |
| Errors | `kWrongThread`、`kInvalidArgument`、`kInvalidPlan`、`kExecutorNotStarted`、`kExecutorStopped`、`kBusy`、`kThreadCreateFailed`、`kAffinity*`、`kSyncPrimitiveFailed`、`kGenerationExhausted`、`kAllocationFailed`、`kPoisoned` |
| E0 | E0-U-AFF-01～07、E0-I-COVER-01～04、E0-I-M1-01、E0-I-AFF-01～04、E0-S-REPEAT-01～02、E0-S-UAR-01、E0-S-FAULT-01～06、E0-S-SHUT-01～07、E0-S-BUSY-01～02、E0-S-TSAN-01 |
| Implementation responsibility | C：基底／Direct／Pool；A：Spawn/Join（WP-C2b，C 審查）。檔案對應以 `docs/MODULE_RESPONSIBILITIES.tsv` 為準。 |
| Dependency | `partition.hpp`、`compute_job.hpp`、`affinity.hpp`；實作期間以 ProbeJob 測試，不依賴 kernel |

---

## C5. `linear_operator.hpp` — Operator（Owner：A）

```cpp
#include "cpulp/executor.hpp"
#include "cpulp/quantization.hpp"
namespace cpulp {

// ---- W8A8 一次性準備（setup）----
struct W8A8PreparedWeights {
  Matrix<std::int8_t> wq;        // K × N，ld = N（contiguous）
  float scale_w = 0.0f;          // 完整 W 的 per-tensor scale
  std::uint64_t w_hash = 0;      // 來源 FP32 W 的內容 hash（由 bench 提供或計算）
};
// 驗證 W 全部 finite 與 K 上界 → 計算 scale_w → 配置並量化 wq
Status prepare_w8a8_weights(const ConstF32View& w, W8A8PreparedWeights* out) noexcept;

// ---- W8A8 可重用 workspace（setup：配置 + first-touch）----
struct W8A8Workspace {
  Matrix<std::int8_t> xq;        // M × K
  Matrix<std::int32_t> acc;      // M × N
};
Status make_w8a8_workspace(const Shape& shape, W8A8Workspace* out) noexcept;

struct OperatorCallInfo {
  float scale_x = 0.0f;          // 本次呼叫重新計算的 activation scale（FP32 路徑為 0）
  float scale_xw = 0.0f;         // float(scale_x * scale_w)
  ExecutionInfo exec;
};

// ---- operator_preallocated_v1 的本體（計時由 benchmark 包在外面）----
// FP32：zero_logical(y) → run(make_fp32_job)
Status linear_fp32(const ConstF32View& x, const ConstF32View& w, const F32View& y,
                   const PartitionPlan& plan, Executor& executor,
                   OperatorCallInfo* info) noexcept;

// W8A8：zero(acc) → 完整 X 的 scale scan（含 finite 檢查）→ quantize(X→xq)
//       → run(make_i8_job) → combine_scales → dequantize(acc→y)
Status linear_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights,
                   const F32View& y, W8A8Workspace& workspace,
                   const PartitionPlan& plan, Executor& executor,
                   OperatorCallInfo* info) noexcept;

// ---- compute_prequantized_v1 的計時外準備 ----
Status prepare_compute_fp32(const F32View& y) noexcept;                // 清零 y
Status prepare_compute_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights,
                            W8A8Workspace& workspace, float* scale_x) noexcept; // 清零 acc + 量化 X
}  // namespace cpulp
```

| 項目 | 說明 |
|---|---|
| Why | 把 P 規定的串行次序（zeroing → quantization → compute → dequantization）集中在一處，讓 operator scope 的定義可以被審查與追蹤 |
| Inputs | FP32 `x`（M×K）、FP32 `w` 或 prepared weights、輸出 `y`（M×N，FP32）、workspace、plan、已 `start(placement)` 的 executor |
| Outputs | `y`；`info` 記錄本次 scale 與執行資訊 |
| Preconditions | Plan 的 shape 與 views 一致；executor capacity ≥ `plan.active_p`；views 互不重疊（輸出與 workspace 不得與輸入重疊）；prepared weights 與 workspace 由同一 shape 建立；所有 views 符合 C1 的 capacity 責任。〔R1, F04〕**FP32 路徑另外要求**：`x` 與 `w` 已在 setup 通過 `validate_finite`，且從那之後到本次呼叫返回前沒有被寫入（immutability precondition） |
| Postconditions（成功時） | FP32：`y = XW`（數值規則見 `03` §2）。W8A8：`y = float(acc) * scale_xw`，其中 `acc` 是量化後 X 與 W 的精確 INT32 乘積和（`03` §3）；回傳 OK 時 y 的每個邏輯元素都是 finite（`03` §3.5） |
| 每次呼叫的檢查 | 只做 O(1) 的 metadata 檢查（shape、plan、executor capacity），屬於 operator 成本的一部分 |
| 〔R1, F04〕Finite 保證的範圍 | `linear_fp32` **不保證**在每次呼叫偵測非 finite 輸入；這不是降低要求，而是把 Proposal「非有限輸入須明確拒絕」放在唯一的執行點：setup 的 `validate_finite`（失敗即回報 `kNonFiniteInput`，該配置不進入任何計時）。若違反 immutability precondition，輸出可能非 finite，會在 untimed validation 被偵測為 `kNonFiniteOutput`／`kValidationFailed`；benchmark 另於 block 結束時重算輸入 hash 以偵測輸入被改寫（`04` §2.4）。W8A8 的 activation 則因 Proposal 要求每次重新量化，scale scan 本身就會在每次呼叫檢查 finite（`03` §3.1） |
| Prepared weights | `prepare_w8a8_weights` 屬 setup（`setup_v1`、`sequence_total_v1` 計入）；FP32 路徑直接借用 W |
| Activation | **每次呼叫**都重新掃描完整 X、重新計算 `scale_x` 並量化；所有 participants 共用同一對 scale，不逐 region 重算 |
| Resource ownership / reuse | Caller 擁有 x、y、weights、workspace；workspace 在 setup 配置並 first-touch，之後每次呼叫重用；呼叫期間不得被其他 job 使用；不 resize、不釋放 |
| Synchronization | 前後處理由 caller 串行；同步只發生在 `Executor::run` 內 |
| Errors（〔R1, F06〕依發生位置；〔釐清〕分開「operator 自己能檢查的錯誤」與「只有 executor 能偵測的錯誤」） | **(1) operator 自己的 metadata 檢查**，在任何寫入之前（shape、plan、aliasing、`executor.capacity() >= plan.active_p`；`kInvalidShape`、`kInvalidPlan`、`kAliasing`、`kInvalidArgument`）：`y`、workspace 都**未被修改**。**(2) W8A8 的 scale scan**：NaN／±Inf 是在**掃描 X 時**被偵測（`kNonFiniteInput`），或 `max/127` 下溢（`kInvalidScale`）；此時 `acc` 已被清零，但**尚未量化**，`xq` 與 `y` 都未被修改。**(3) `executor.run()` 回傳的任何錯誤**：包括只有 executor 能判斷的前置檢查（`kWrongThread`、`kExecutorNotStarted`、`kExecutorStopped`、`kBusy`，C4.2）與 dispatch 後的失敗。此時 operator 已清零 FP32 的 `y`，或 W8A8 的 `acc`（且 `xq` 已寫入），所以 FP32 的 `y` 與 W8A8 的 workspace **無效**（可能已清零或部分更新）。Operator 不另外查詢 executor 的狀態：public API 沒有這個介面，本契約也不新增。**(4) `combine_scales` 失敗**（`kInvalidScale`）：`acc` 已含本次乘積，`y` 未被修改。**(5) dequantization 回報非 finite**（`kNonFiniteOutput`，`03` §3.5）：`y` 的邏輯元素內容未定義（可能部分寫入），padding 不變。任何非 OK 的呼叫：錯誤照常記錄（`error_code`、`error_site`），該 sample 標 `invalid`；除了第 (1) 類，`y` 與 workspace 內容在下一次成功呼叫前都視為未定義 |
| E0 | E0-U-Q-01～12、E0-U-DQ-01～03、E0-I-OPF32-01～06、E0-I-OPW8-01～05、E0-I-SCOPE-01～04 |
| Owner | A |
| Dependency | `matrix`、`partition`、`compute_job`、`quantization`、`executor`（整合測試初期可只用 Direct） |

### C5.1 `quantization.hpp`（Owner：A）

```cpp
namespace cpulp {
inline constexpr int kInt8SymmetricMax = 127;
inline constexpr std::size_t kMaxKForInt32 = 133144;  // floor(INT32_MAX / 127^2)

// 掃描完整邏輯 tensor 的 max|x|：任一元素非 finite → kNonFiniteInput；
// 全零 → 1.0f；否則 max/127.0f，若下溢為 0 → kInvalidScale。公式見 03 §3.1。
Status compute_symmetric_scale(const ConstF32View& x, float* scale) noexcept;

// q = clamp(std::round(x / scale), -127, 127)；scale 必須 finite 且 > 0（否則 kInvalidScale）。
// 前提：x 已通過 finite 掃描，量化期間不被寫入（03 §3.2）；違反時 q 未指定，不保證回報錯誤。
Status quantize_symmetric(const ConstF32View& x, float scale, const I8View& q) noexcept;

// scale_xw = scale_x * scale_w（float 乘法）；結果須 finite 且 > 0
Status combine_scales(float scale_x, float scale_w, float* scale_xw) noexcept;

// y = float(acc) * scale_xw，逐元素。同一趟迴圈判斷 finite（乘法與走訪順序不變）；
// 任一結果非 finite → kNonFiniteOutput，y 的邏輯元素視為無效（可能部分寫入），padding 不變（03 §3.5）。
Status dequantize(const ConstI32View& acc, float scale_xw, const F32View& y) noexcept;

Status validate_k_bound(std::size_t k) noexcept;                 // k <= kMaxKForInt32
Status validate_symmetric_int8(const ConstI8View& q) noexcept;   // 不得含 -128（測試與外部輸入用）
}  // namespace cpulp
```

說明：這些只是簽章；量化演算法的實作是 A 的 WP-A1，本設計不提供。

---

## C6. Benchmark（Starter 內部 API，不是 public API；Owner：組長〔Starter〕＋ 指定擴充點）

```cpp
// src/bench/*.hpp — 內部；namespace cpulp::bench
namespace cpulp::bench {

enum class Mode : std::uint8_t { kE0, kPilot, kFormal, kDiagnostic };
enum class DType : std::uint8_t { kFp32, kW8A8 };
enum class Scope : std::uint8_t {
  kComputePrequantizedV1, kOperatorPreallocatedV1, kSetupV1,
  kTeardownV1, kRuntimeEmptyV1, kSequenceTotalV1
};
// 〔R1, F07〕與 04 §5.2 的 sample_kind 一一對應（對照表見 04 §5.6）
enum class SampleKind : std::uint8_t {
  kValidationPre, kWarmup, kTimed, kValidationPost,
  kSetupComponent, kSetupTotal, kTeardown, kEmpty, kSequence, kSequenceReplay
};
enum class SetupComponent : std::uint8_t {   // sample_kind == setup_component 時的 component 欄位
  kCallerAffinity, kAllocFirstTouch, kWeightPrep, kPlan, kExecutorStart
};
enum class RecordStatus : std::uint8_t { kValid, kInvalid, kNotRun };      // status 欄位
enum class Correctness : std::uint8_t { kPass, kFail, kNotChecked };       // correctness 欄位

struct ConfigRow {                 // 對應 configs/generated/*.tsv 的一列（欄位見 04 §3.3）
  std::string config_id;
  std::string experiments;         // 例如 "E1;E2;E3"
  std::string family;              // "q" | "up" | "down"
  Shape shape;
  DType dtype;
  ExecutorKind executor;
  PartitionKind partition;
  std::size_t requested_p;
  Scope scope;
  int warmups;                     // 主矩陣 5；E2a 0
  int timed;                       // 主矩陣 >= 10
  std::size_t sequence_r;          // 只有 E2a；其他 0
};

struct SessionContext {
  Mode mode;
  std::string campaign_id, replicate_id, process_block_id, session_id;
  std::string day_id, time_window_id, manifest_id;
  // 〔R1, F01〕build identity 三元組（定義見 07 §5）
  std::string source_rev;          // 完整 40 字元 Git SHA（dirty 時加註，formal 拒絕）
  std::string build_variant_id;    // compiler／flags／ISA／options 的雜湊
  std::string binary_sha256;       // 本 process 的 cpulp_bench 執行檔
  std::string e0_group_id;         // formal 時必填：通過 gate 的 E0 evidence group
  std::uint64_t input_seed;
  CpuMap cpu_map;
};

// 單調時鐘（std::chrono::steady_clock），前後加 std::atomic_signal_fence(seq_cst)
std::int64_t now_ns() noexcept;

Status load_config_table(const char* path, std::vector<ConfigRow>* rows);  // 可配置（不在熱路徑）

class RawWriter {                                     // raw_v1 CSV，欄位見 04 §5
 public:
  Status open(const char* path, const SessionContext& session);
  Status write(const struct SampleRecord& record);
  Status close();
};

// Starter：主矩陣配置的完整流程（setup → validation → warmups → timed → validation → teardown）
// 〔R1, F12〕bench 函式不是 noexcept：std::string／std::vector 可能拋 std::bad_alloc，
// 只在 main 統一攔截，該 session 以非零結束並標記失敗；絕不在 worker thread 內拋出。
Status run_config(const ConfigRow& row, const SessionContext& session, RawWriter& out);

// C（WP-C5）：E2a 一個 sequence 的 sequence_total_v1（流程見 04 §2.6）
Status run_sequence_cell(const ConfigRow& row, const SessionContext& session,
                         std::uint32_t sequence_index, RawWriter& out);
}  // namespace cpulp::bench
```

| 項目 | 說明 |
|---|---|
| Why | 計時位置只由 runner 決定，函式庫本身不含 timer；所有 scope 的起訖點集中在 `scopes.cpp` 方便審查 |
| Configuration | 只讀 `configs/generated/*.tsv`；不在 C++ 端重新推導實驗矩陣 |
| Timing scope | 每筆 raw data 的 `scope` 欄位帶版本（例如 `operator_preallocated_v1`）；語意改變必須升版本 |
| Session identity | `SessionContext` 由 `run_campaign.py` 以 CLI 參數傳入，runner 不自行猜測 day 或 window。〔R1, F01〕runner 啟動時自行計算本身執行檔的 SHA-256，必須等於 CLI 傳入的 `binary_sha256`；formal 時還必須等於 E0 report 的 `candidate.binary_sha256`（`05` §7.2），否則拒絕執行。〔R1.1, N05〕計算方式：讀取 `/proc/self/exe`（正在執行的檔案本身，而不是 PATH 上同名的檔案），以 repo 內的 SHA-256 實作（`src/bench/sha256.cpp`，Starter，依 FIPS 180-4，用標準測試向量與 Python `hashlib` 交叉驗證，E0-U-SHA-01）計算；不新增任何套件；在任何 setup 或計時開始之前完成 |
| Per-call samples | 每一次呼叫一列，包含 warmup 與 validation（以 `sample_kind` 區分）；不只留 median |
| Experiment metadata | 平台、build、placement 寫入 manifest 與 placement sidecar，以 ID 與 raw 列連結 |
| Error states | 每列 `status ∈ {valid, invalid, not_run}` 與 `error_code`、`error_site`；無效樣本保留，不刪除（`04` §5） |
| Enum 對照 | 每個 C++ enum 與 CSV 字串值的對照以 `04` §5.6 為 SSOT |
| E0 | E0-U-CFG-01～03、E0-U-RAW-01～04、E0-U-SHA-01、E0-U-STUB-01～04、E0-U-GATE-01～05、E0-I-SCOPE-01～04、E0-I-REL-01～02 |
| Owner | Starter（組長建立）；`run_sequence_cell` 由 C 實作；RQ 分析腳本各自負責 |
| Dependency | 全部 public API |
