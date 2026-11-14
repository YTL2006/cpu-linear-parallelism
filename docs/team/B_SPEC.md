# B_SPEC — Member B：Matrix、Partition、FP32 Kernel、獨立 Oracles、RQ1

先讀 [README.md](README.md)（共用導讀）。本文件只講 B 的工作；精確規則以契約為準，引用處都標了章節。
本文件中「目前」指 2026-11-14 的 Starter：你要實作的函式全部是 stub，相關 tests 都是 NOT_RUN。

## 0. 一頁總覽

**你在做什麼**：所有人共用的資料表示（`MatrixView`／`Matrix`）、「誰負責哪一塊輸出」的分工計畫（`PartitionPlan`）、FP32 region kernel，
以及給 A 用的獨立 oracles（INT64 GEMM、參考量化器、FP32 容差工具）和三人共用的統計分析核心；最後用 E1 的資料回答 RQ1。

| 工作 | 代號 | 主要檔案 | Reviewer | 什麼時候可以開始 |
|---|---|---|---|---|
| Matrix and Views | WP-B1 | `src/core/matrix.cpp` | A | **現在**（大家都在等它） |
| Partition Planner | WP-B2 | `src/core/partition.cpp` | A | B1 之後（不需要 B1 的函式也能寫；E0 前置條件列 B1） |
| FP32 Region Kernel | WP-B3 | `src/kernels/fp32_region.cpp` | A | B1、B2，以及 A 的 FP64 reference（WP-A4） |
| 獨立 Oracles（給 A） | WP-B4 | `tests/reference/{int64_gemm,quant_reference,fp32_tolerance}.*` | A | **現在**（與 B1 平行） |
| 分析核心＋RQ1 | WP-B5 | `analysis/common/`、`analysis/rq1/`（之後建立） | C | 合成資料可隨時開始；套件需團隊核准 |

另外你是 **reviewer**：A 的 WP-A1、A2、A4、A5、`validate_job`；C 的 Pool（WP-C3，與 A 一起）與 `docs/process/pool_sync_note.md`；C 的 RQ2 分析。

**最小詞彙表**

| 詞 | 意思 |
|---|---|
| owning `Matrix<T>` | 擁有 64-byte 對齊 buffer 的物件；只能 move；`allocate` 不拋例外 |
| borrowed `MatrixView<T>` | `{data, rows, cols, ld}`；不擁有記憶體，呼叫端保證在同步呼叫返回前有效 |
| `ld`（leading dimension） | 相鄰兩列起點的元素距離；`ld >= cols`；`ld > cols` 時多出來的是 padding |
| extent | `(rows-1)*ld + cols`：view 實際會碰到的元素範圍 |
| capacity | `rows * ld`：`Matrix` 配置的元素數 |
| logical element | 每列前 `cols` 個元素；padding 永遠不參與運算、不被修改 |
| `Region` | half-open 的輸出區塊 `[m_begin, m_end) × [n_begin, n_end)`，K 永遠完整 |
| `requested_p`／`active_p` | 要求的 participants（含 caller）／實際參與的人數 |
| γ 界 | $\gamma_t = tu/(1-tu)$、$u = 2^{-24}$；FP32 的誤差上界 |
| session median、paired ratio | 統計的基本單位與配對比值（BENCHMARK §7.1） |

---

## 1. 你要做什麼、為什麼

**RQ1**：固定 kernel、Pool runtime 與 timing scope，沿 M（output rows）或 N（output columns）切分，哪一種 scaling 較好？與 shape 有何關係？

你的 B2 planner 就是 RQ1 的處理變因；B3 kernel 是三種 executor 共用的 FP32 運算；B1 是所有人使用的資料型別。
Planner 與 kernel 只要有一個錯，所有實驗都不能用，所以它們的測試要求窮舉、bitwise 與容差並用。

**可能的觀察（不是預定結果）**：以 up-like（K = 2048、N = 8192）、M = 8、P = 4 為例：

| | M 分工 | N 分工 |
|---|---|---|
| 每個 worker 的 region | 2 列 × 8192 欄 | 8 列 × 2048 欄 |
| 每個 worker 的乘加數 $M_r \cdot K \cdot N_r$ | 2·2048·8192 = 33,554,432 | 8·2048·2048 = 33,554,432（相同） |
| 每個 worker 碰到的 W 範圍 | 全部 W（64 MiB），4 個 workers 讀**同一份**位址 | W 的 1/4 欄（16 MiB），各 worker **互不重疊** |
| ikj 最內層連續長度（一列 W 的片段） | 8192 floats（32 KiB） | 2048 floats（8 KiB） |

運算量相同，差別在記憶體存取：M 分工可能因為共用 W 而在共享快取受益，也可能因為同時串流同一份 64 MiB 而互相競爭；
N 分工的每個 worker 只碰自己的 W 欄，但內層迴圈較短。down-like（K = 8192、N = 2048）的 N 分工內層只剩 512 floats。
哪個效應占優，取決於平台的 cache 大小與頻寬，實驗可能顯示兩者相當、甚至與直覺相反。
M = 1 時只能做 N 分工（M 分工的 `active_p = 1`），所以 RQ1 的 M 與 N 對照只在 M = 8、128 存在。

---

## 2. 上下游與相依

```
 Starter（WP-0）：headers、test harness、GuardedMatrix、DeterministicRng
        │
        ▼
 B1 Matrix／views ──► A1、A2、A3（workspace、prepared weights、zero_logical、validate_finite、validate_gemm_*）
        │            ► runner（src/bench：配置、validate_finite）、C 的 executor 測試
        ▼
 B2 make_plan／validate_plan ──► A 的 validate_job、C 的 executors（每個 run 都用 plan）、A3、runner
        ▼
 B3 fp32_region_accumulate／make_fp32_job ◄── A4 FP64 reference（A）
        └──► A3 linear_fp32、E0-U-JOB、E0-S-REPEAT-01/02 的 FP32 部分

 B4 oracles（獨立，不讀 A 的程式）──► A 的 E0-U-Q、E0-U-I8、E0-I-OPW8；runner validation（src/bench/validation.cpp）
 B5 分析核心 ──► A 的 RQ3（WP-A5）、C 的 RQ2（WP-C5）
```

**現在就能做**：B1 全部；B4 全部（只依賴 NUMERICAL 的文字與 `MatrixView`）；B2 的程式碼。
**之後**：B3 的容差測試要等 A 的 `fp64_gemm_reference`；E0-U-MAT-10 (c) 要等 Core 的 test-only fault bridge（§4.1）；B5 的真實分析要等 formal 資料。

---

## 3. 提供給你的 API（精確簽章）

以下簽章逐字取自目前的 headers；契約見 [API.md](../contracts/API.md) C1–C3、[NUMERICAL.md](../contracts/NUMERICAL.md) §2–§3。

### 3.1 Matrix and views（你實作；`include/cpulp/matrix.hpp`；API C1）

```cpp
template <class T>
struct MatrixView {
  T* data = nullptr;          // borrowed; const T for read-only inputs
  std::size_t rows = 0;
  std::size_t cols = 0;
  std::size_t ld = 0;         // leading dimension in elements; row-major
};
using F32View      = MatrixView<float>;
using ConstF32View = MatrixView<const float>;
using I8View       = MatrixView<std::int8_t>;
using ConstI8View  = MatrixView<const std::int8_t>;
using I32View      = MatrixView<std::int32_t>;
using ConstI32View = MatrixView<const std::int32_t>;

struct Shape { std::size_t m = 0, k = 0, n = 0; };

template <class T>
MatrixView<const T> as_const(const MatrixView<T>& v) noexcept;   // the only body in the header

Status required_extent(std::size_t rows, std::size_t cols, std::size_t ld,
                       std::size_t* elements) noexcept;
template <class T>
Status validate_view(const MatrixView<T>& v, std::size_t capacity_elements) noexcept;
Status validate_gemm_fp32(const ConstF32View& x, const ConstF32View& w,
                          const F32View& y, Shape* shape) noexcept;
Status validate_gemm_i8(const ConstI8View& xq, const ConstI8View& wq,
                        const I32View& acc, Shape* shape) noexcept;
struct ByteRange { const void* begin = nullptr; std::size_t bytes = 0; };
template <class T>
Status view_byte_range(const MatrixView<T>& v, ByteRange* out) noexcept;
bool ranges_overlap(const ByteRange& a, const ByteRange& b) noexcept;
template <class T>
void zero_logical(const MatrixView<T>& v) noexcept;
Status validate_finite(const ConstF32View& v) noexcept;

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
```

| 函式 | 規則（API C1；E0_TESTS §3.1） | 錯誤 |
|---|---|---|
| `required_extent` | `(rows-1)*ld + cols`，含溢位檢查 | rows 或 cols 為 0 → `kInvalidShape`；`ld < cols` → `kInvalidStride`；溢位 → `kSizeOverflow` |
| `validate_view` | view 的 extent ≤ `capacity_elements`（從 `v.data` 起算） | `kInsufficientCapacity`（以及 extent 本身的錯誤） |
| `validate_gemm_fp32`／`_i8` | `x.cols == w.rows`、`y.rows == x.rows`、`y.cols == w.cols`；輸出不得與任一輸入重疊；回傳 `*shape` | 形狀錯 → `kInvalidShape`；重疊 → `kAliasing` |
| `view_byte_range` | view 的位元組範圍 `[begin, begin + bytes)` | extent 的錯誤 |
| `ranges_overlap` | 兩個 half-open 範圍是否相交 | 無（`bool`） |
| `zero_logical` | 只把每列前 `cols` 個元素設 0；不碰 padding | 無（`void`） |
| `validate_finite` | 每個**邏輯**元素都 finite；只有 padding 是 NaN 時 OK。只在 setup 使用 | `kNonFiniteInput` |
| `Matrix::allocate` | `posix_memalign` 64-byte 對齊；capacity = `rows * ld`；成功時內容未初始化 | `out` 為 null 或非 empty → `kInvalidArgument`；`rows*ld` 或 `rows*ld*sizeof(T)` 溢位 → `kSizeOverflow`；`posix_memalign` 失敗 → `kAllocationFailed`。**任何失敗時 `*out` 不變**；不拋例外 |
| move／`empty()` | move 後原物件 `empty()` 為 true | — |

**Template 實例化**：header 只有宣告；所有 template 在 `src/core/matrix.cpp` 明確實例化（檔案底部已列好）。唯讀函式
（`validate_view`、`view_byte_range`）實例化 `float`、`int8_t`、`int32_t` 及其 `const` 版本；會寫入的 `zero_logical` 與 `Matrix<T>`
只有非 const 版本；**沒有** `Matrix<const T>`。你不需要、也不應該修改 header。

契約沒有逐字規定的細節（例如 `validate_view` 收到 `data == nullptr`、`ranges_overlap` 遇到 0 bytes 的範圍）：選一個合理行為、寫在 REVIEW.md，並和 A 確認；不要讓別人的測試依賴未規定的行為。

### 3.2 Partition（你實作；`include/cpulp/partition.hpp`；API C2）

```cpp
inline constexpr std::size_t kMaxParticipants = 64;

enum class PartitionKind : std::uint8_t {
  kNone,   // Direct 1T: requested_p must be 1; single region = whole output
  kM,      // split along output rows; each region covers all N
  kN       // split along output columns; each region covers all M
};

struct Region {
  std::size_t m_begin = 0, m_end = 0;
  std::size_t n_begin = 0, n_end = 0;
};

struct PartitionPlan {
  Shape shape;
  PartitionKind kind = PartitionKind::kNone;
  std::size_t requested_p = 0;   // participants requested (incl. caller)
  std::size_t active_p = 0;      // kNone:1, kM:min(P,M), kN:min(P,N)
  std::array<Region, kMaxParticipants> regions{};  // [0, active_p) valid; region 0 = caller
};

Status make_plan(const Shape& shape, PartitionKind kind,
                 std::size_t requested_p, PartitionPlan* out) noexcept;
Status validate_plan(const PartitionPlan& plan) noexcept;
```

分工規則（API C2，凍結候選 D-04／D-05）：被切的維度長度 L（kM 為 M、kN 為 N），`a = active_p = min(requested_p, L)`，
`q = L / a`、`r = L % a`；participant `i` 分到長度 `q + (i < r ? 1 : 0)` 的連續區段，依 i 遞增；另一個維度完整覆蓋；participant 0 是 caller。

| 函式 | 錯誤 |
|---|---|
| `make_plan` | 任一維度為 0 → `kInvalidShape`；`requested_p` 不在 [1, 64]，或 `kNone` 但 P ≠ 1 → `kInvalidArgument` |
| `validate_plan` | 覆蓋不完整、重疊、空 region、越界、`active_p` 不符規則 → `kInvalidPlan` |

Plan 是值型別，由 caller 擁有；executor 只借用，建立後不得修改。

### 3.3 FP32 kernel 與 job（你實作；`include/cpulp/kernel_fp32.hpp`、`compute_job.hpp`；API C3；NUMERICAL §2）

```cpp
inline constexpr char kFp32KernelId[] = "fp32_ikj_unpacked_v1";
// For each (i,j) in region: y[i][j] += sum_{k=0}^{K-1} x[i][k] * w[k][j],
// loop order i -> k -> j (ikj), k strictly increasing. Numerical rules: 03 §2.
void fp32_region_accumulate(const ConstF32View& x, const ConstF32View& w,
                            const F32View& y, const Region& region) noexcept;

struct Fp32RegionArgs { ConstF32View x; ConstF32View w; F32View y; };
ComputeJob make_fp32_job(const Fp32RegionArgs* args, const PartitionPlan* plan) noexcept;
```

- **累加語意**：kernel 不清零；正確的 $XW$ 需要上游先清零（operator 由 A 清零，compute scope 由 runner 在計時外清零）。
- 只寫 region 內的輸出；不驗證、不配置、不上鎖、不拋例外；同一 region 不可被兩個 thread 同時呼叫。
- `make_fp32_job` 回傳 `{fn = trampoline, ctx = args, plan = plan, kind = JobKind::kFp32}`，**每次都回傳同一個 `fn`**。
- 乘與加分開（`-ffp-contract=off`，不得形成 FMA）；k 嚴格遞增；不 reassociate；不手寫 intrinsics；不 packing。
  這些不只是 build flag 的問題：你的程式碼也不能自己把 k 迴圈拆成多個部分和。

### 3.4 Oracles（你實作；`tests/reference/*`；NUMERICAL §2.2、§3）

這三個 header 是 WP-0 留下的 **PROPOSED placeholder** 簽章（header 註解原文：the owner may revise it before use）。
它們也被 `src/bench/validation.cpp`（A 的檔案）呼叫；如果你修改簽章，要和 A 在同一個 patch 中更新 `validation.cpp`。

```cpp
// tests/reference/int64_gemm.hpp — acc[i*ld + j] = sum_k int64(xq[i][k]) * int64(wq[k][j]); ld >= wq.cols.
Status int64_gemm_reference(const ConstI8View& xq, const ConstI8View& wq, std::int64_t* acc,
                            std::size_t ld) noexcept;

// tests/reference/quant_reference.hpp — written literally from 03 §3, without reading WP-A1 code.
Status reference_symmetric_scale(const ConstF32View& x, float* scale) noexcept;   // 03 §3.1
Status reference_quantize(const ConstF32View& x, float scale, const I8View& q) noexcept;  // 03 §3.2
// y = float(acc) * (scale_x * scale_w), the 03 §3.5 order; acc must fit in int32.
Status reference_dequantize(const std::int64_t* acc, std::size_t ld_acc, float scale_x,
                            float scale_w, const F32View& y) noexcept;

// tests/reference/fp32_tolerance.hpp
struct ToleranceReport {
  std::size_t checked = 0;
  std::size_t non_finite = 0;
  std::size_t gamma_violations = 0;
  std::size_t fixed_violations = 0;   // only when small_fixture (K <= 64, D-09)
};
Status check_fp32_result(const ConstF32View& y, const double* r, const double* a,
                         std::size_t ldr, std::size_t k, bool small_fixture,
                         ToleranceReport* report) noexcept;
```

- **獨立性**：參考量化器逐字依 NUMERICAL §3 撰寫，**不讀 A 的 WP-A1 程式**。golden vectors 由你依契約手算。
- `check_fp32_result`：每個元素 finite 且 $|y - r| \le \gamma_{2K} a + 10^{-5}$；`small_fixture`（K ≤ 64）時另加 $|y-r| \le 10^{-5} + 10^{-4}|r|$。
  $\gamma_{2K}$ 只在 $2Ku < 1$（$K \le 8{,}388{,}607$）時有定義，超出要回傳錯誤（例如 `kInvalidArgument`），不能用負值或無窮大的界判定通過。
- **E0-U-F32-04 需要非零起始值的界**：$|y - r'| \le \gamma_{2K+2}(|y^{(0)}| + a) + 10^{-5}$，$r' = \mathrm{double}(y^{(0)}) + r$，不用固定容差（NUMERICAL §2.2.1）。
  目前的 `check_fp32_result` 沒有 $y^{(0)}$ 參數；你可以擴充 placeholder（它是你的檔案），或在測試裡另寫一個小 helper，在 REVIEW.md 說明。

### 3.5 你會用到的 A／Starter 函式

| 來自 | 函式 | 用途 |
|---|---|---|
| A4 `tests/reference/fp64_gemm.hpp` | `Status fp64_gemm_reference(const ConstF32View& x, const ConstF32View& w, double* r, double* a, std::size_t ldr) noexcept;` | E0-U-F32 的 $r$ 與 $a$ |
| `tests/support/guarded_matrix.hpp` | `GuardedMatrix<T>(rows, cols, ld, padding_sentinel)`、`view()`、`intact()` | 前後 4 KiB canary、padding sentinel；證明沒有越界、沒碰 padding。它**不依賴**你的 `Matrix` |
| `tests/support/deterministic_rng.hpp` | `DeterministicRng`（SplitMix64） | 可重現的 fixture |

---

## 4. 依 Work Package 的 TODO

### 4.1 WP-B1 Matrix and Views — 先做

| | 內容 |
|---|---|
| 現有 | `src/core/matrix.cpp`：16 個 stub（`required_extent`、`validate_view`、`validate_gemm_fp32`、`validate_gemm_i8`、`view_byte_range`、`ranges_overlap`、`zero_logical`、`validate_finite`、`Matrix` 的 move ctor、move assign、dtor、`allocate`、`view`、`view const`、`capacity_elements`、`empty`）；`tests/unit/matrix_test.cpp`（E0-U-MAT-01～10 的殼） |
| 驗收 | MAT-01～09 與 MAT-10 的 (a)(b) 在 `dev-debug`、`dev-asan`、candidate PASS；ASan 無錯；所有溢位被拒絕 |
| MAT-10 (c) | `posix_memalign` 失敗注入需要 Core 層的 test-only bridge：**A 協調並整合 bridge；C 的 `set_fault_plan`／`clear_fault_plan` 依 `fail_aligned_alloc` 設定與清除它；你在 `Matrix::allocate` 呼叫 `posix_memalign` 之前讀取它**，為 true 時回傳 `kAllocationFailed`、`*out` 不變。bridge 只在 `CPULP_FAULT_INJECTION=ON` 時編譯，放在 `src/core` 的內部 header（不是 public API），`cpulp_core` 不得依賴 `cpulp_runtime`。時間點：WP-B1 與 WP-C2a 正式整合時；**目前尚未實作** |

MAT-10 在 bridge 出現前的建議寫法：(a)(b) 照常 `CPULP_CHECK`；在 `#if defined(CPULP_FAULT_INJECTION)` 的分支中，bridge 尚不可用時呼叫
`CPULP_TEST_NOT_WRITTEN("MAT-10 (c) waits for the Core fault bridge")`。如此 dev variants 回報 NOT_RUN（正確：不算 FAIL，也不算 PASS），
candidate（沒有 fault injection）只跑 (a)(b) 並可 PASS。前面的 check 若有失敗，結果仍是 FAIL（harness 規則：FAIL 優先於 NOT_RUN）。

### 4.2 WP-B2 Partition Planner

| | 內容 |
|---|---|
| 現有 | `src/core/partition.cpp`：2 個 stub（`make_plan`、`validate_plan`）；`tests/unit/partition_test.cpp`（PLAN-01～07） |
| 驗收 | 窮舉測試（M、N ∈ [1, 17]，K ∈ {1, 3}，P ∈ [1, 9]）全部 PASS |

### 4.3 WP-B3 FP32 Region Kernel

| | 內容 |
|---|---|
| 現有 | `src/kernels/fp32_region.cpp`：2 個 stub（`fp32_region_accumulate`、`make_fp32_job`）；`tests/unit/kernel_fp32_test.cpp`（F32-01～08）；`tests/unit/compute_job_test.cpp` 的 JOB-01／03（FP32 部分；該檔的 registry owner 是 A） |
| 驗收 | 固定容差與 γ 界；附 vectorization 證據；確認沒有 FMA 指令（`objdump` 搜尋 `vfmadd`） |

### 4.4 WP-B4 獨立 Oracles

| | 內容 |
|---|---|
| 現有 | `tests/reference/int64_gemm.cpp`（1 stub）、`quant_reference.cpp`（3 stubs：`reference_symmetric_scale`、`reference_quantize`、`reference_dequantize`）、`fp32_tolerance.cpp`（1 stub：`check_fp32_result`） |
| 新建 | `tests/unit/reference_*_test.cpp`（TSV 已預留 `tests/unit/reference_*`；`reference_fp64_*` 屬 A） |
| 驗證 | 手算例子；half-way、全零、NaN 等 golden vectors；參考管線（NUMERICAL §3.6） |
| 注意 | Oracle 自我測試**不是 E0 ID**，CTest 不會自動執行；新檔案會被編成執行檔，請直接用 `--list`／`--case` 執行。這些 oracles 也連結進 `cpulp_bench`，它們的 stub 計入 formal candidate 的 stub 數（errata C2） |
| 交付 | A 確認可用於 E0-U-Q、E0-U-I8、E0-I-OPW8 |

### 4.5 WP-B5 分析核心＋RQ1

| | 內容 |
|---|---|
| 新建 | `analysis/common/*`、`analysis/rq1/*`、`analysis/requirements.txt`（目前都沒有追蹤的檔案） |
| 內容 | 讀取並驗證 raw／manifest；session median；paired ratio；幾何平均；session-block bootstrap（B = 10,000，percentile 95%，seed 記錄在 `campaign.json`）；5% 分類；day 群聚與 leave-one-day-out；RQ1 的 $Q_f$、$Q_{up}/Q_{down}$、speedup／efficiency 曲線（BENCHMARK §7） |
| 測試 | 合成資料（標 `synthetic_fixture`）：已知比值能回推；interval 剛好跨 1.05 時被分為 unresolved；固定 seed 可重現 |
| 套件 | numpy／pandas／matplotlib 需三人核准（D-19）並釘版本；核准前不要安裝。`scripts/` 的 gate 相關程式只准用標準函式庫 |

---

## 5. 固定契約 vs 你的自由

| 固定 | 你可以自己決定 |
|---|---|
| 所有 public header 的簽章；template 在 `matrix.cpp` 明確實例化 | 檢查的內部順序（只要每個 E0 case 的單一錯誤得到正確碼） |
| `Matrix` 不拋例外、64-byte 對齊、失敗時 `*out` 不變、move 後原物件 empty | 內部 helper（例如溢位檢查函式）的名稱 |
| 分工規則（前 `L % a` 人各多 1、依 index 遞增、region 0 給 caller、不切 K） | `validate_plan` 的檢查演算法（只要能抓出重疊、缺口、空 region、越界、錯的 `active_p`） |
| FP32：ikj、k 遞增、無 FMA、無 reassociation、無手寫 intrinsics、無 packing、累加語意 | 讓 compiler 容易向量化的語言層寫法（不改運算與次序），並附 codegen 證據 |
| Region 只改變存取範圍，**永遠用全域 `ld`**；不建立「ld = tile 寬度」的 view | oracle placeholder 的介面細節（改了要同步 `validation.cpp`） |
| Oracle 獨立於 A 的實作；γ 界的定義域檢查 | 統計程式的組織方式 |

---

## 6. 手算範例（數值都已用 IEEE float32／double 重新計算過）

### 6.1 Padded `ld` 與 extent

`Matrix<float>::allocate(2, 3, 4, &m)`：rows = 2、cols = 3、ld = 4。

```
index:   0   1   2   3 | 4   5   6   7
        [a00 a01 a02 P ] [a10 a11 a12 P ]       P = padding
```

| 量 | 值 |
|---|---|
| capacity（`rows * ld`） | 8 個元素 = 32 bytes |
| `required_extent(2, 3, 4)` | (2−1)·4 + 3 = **7**（最後一個 padding，index 7，不在 extent 內） |
| 元素 (1, 2) | `data[1*4 + 2] = data[6]` |
| `zero_logical` 寫入的 index | 0、1、2、4、5、6（不碰 3、7） |
| `view_byte_range` | `begin = data`、`bytes = 7 * 4 = 28` |
| Region `[1,2) × [1,3)` 碰到的 index | `data[1*4+1] = data[5]`、`data[6]`（仍用 ld = 4，不是 tile 寬度 2） |

### 6.2 三個溢位情況（64-bit `size_t`）

| Case | 參數 | 結果 |
|---|---|---|
| MAT-04 (a) `required_extent` | rows = 2、cols = 1、ld = `SIZE_MAX` | (2−1)·SIZE_MAX + 1 溢位 → `kSizeOverflow` |
| MAT-04 (b) `Matrix::allocate` | rows = 2、cols = 1、ld = 2^63 | extent = 2^63 + 1 可表示；capacity `rows*ld` = 2^64 溢位 → `kSizeOverflow`，`*out` 不變 |
| MAT-10 (b) `Matrix<float>::allocate` | rows = 1、cols = 1、ld = `SIZE_MAX/sizeof(float)+1` = 2^62 | extent = 1、capacity = 2^62 都可表示；bytes = 2^62·4 = 2^64 溢位 → `kSizeOverflow` |

（`SIZE_MAX/4 = 2^62 − 1`，因為 $2^{64} - 1 = 4(2^{62} - 1) + 3$；再加 1 得到 $2^{62}$。）
(b) 這組可以抓出「`allocate` 只重用 extent 公式」的錯誤實作。

### 6.3 Partition

| Shape／kind／P | `active_p` | Regions（被切的維度） |
|---|---|---|
| M = 10、kM、P = 4（PLAN-02） | 4 | rows `[0,3) [3,6) [6,8) [8,10)`（3、3、2、2） |
| N = 10、kN、P = 4 | 4 | cols `[0,3) [3,6) [6,8) [8,10)` |
| N = 3、kN、P = 8（PLAN-03） | 3 | cols `[0,1) [1,2) [2,3)`；`requested_p = 8` 保留 |
| M = 1、kM、P = 4（PLAN-04） | 1 | 唯一 region = 全部輸出（退化控制） |
| M = 1、kN、N = 2048、P = 4 | 4 | cols 各 512：`[0,512) [512,1024) [1024,1536) [1536,2048)` |
| M = 8、kM、N = 8192、P = 4 | 4 | rows 各 2，每個 region 含全部 8192 欄 |
| M = 128、kM、P = 8 | 8 | rows 各 16 |
| kNone、P = 1 | 1 | 全部輸出；kNone 配 P ≠ 1 → `kInvalidArgument` |

PLAN-07 的主矩陣 shapes（M ∈ {1, 8, 128}、N ∈ {2048, 8192}、P ∈ {2, 4, 8}）在實際使用的組合都整除（M = 1 的 kM 不在主矩陣中）。

### 6.4 FP32：一般情況、非零起始值、double 與 float

**一般情況**（與 A 的 FP64 例子同一組，A_SPEC §6.1）：X = [[1, 2, 3], [−1, 0.5, 4]]、W = [[0.5, −1], [2, 0], [−3, 1]]。
從 y = 0 開始，kernel 的 float 結果與 FP64 reference 完全相同：`y = [[-4.5, 2], [-11.5, 5]]`，因為每個乘積與部分和都能用 float 精確表示。
K = 3 ≤ 64，所以固定容差與 γ 界都要查：(0,0) 的 γ 界 = $\gamma_6 \cdot 13.5 + 10^{-5} \approx 1.483\times10^{-5}$，固定容差 = $4.6\times10^{-4}$。

**非零起始值（E0-U-F32-04，Phase 1 新規則）**：K = 1、$y^{(0)} = 2^{20}$、x = `0.1f`、w = `0.2f`。

| 量 | 值 |
|---|---|
| float 乘積 `0.1f * 0.2f` | 0.020000001415610313 |
| $2^{20}$ 處的 ulp | 0.125（半個 ulp = 0.0625） |
| 正確的無 FMA kernel 結果 | $y = 2^{20}$ = 1048576（乘積小於半個 ulp，加法後被捨去） |
| $r = \mathrm{double}(0.1f)\cdot\mathrm{double}(0.2f)$ | 0.020000000596046452 |
| $r' = \mathrm{double}(y^{(0)}) + r$ | 1048576.0200000006 |
| $|y - r'|$ | 0.0200000005 |
| 新界 $\gamma_4(|y^{(0)}| + a) + 10^{-5}$ | ≈ 0.25001 → **通過** |
| 舊界 $\gamma_2 a + 10^{-5}$（錯誤地套用 §2.2） | ≈ 1.0002×10⁻⁵ → 會誤判失敗 |

所以測試必須在呼叫 kernel **之前**保存 $y^{(0)}$ 的副本，並用 §2.2.1 的界；不用固定容差。

### 6.5 INT64 oracle 的小例子（含抵消）

```
xq = [ 127  -127 ]     wq = [ 127   1 ]
     [   1     2 ]          [ 127  -1 ]
```

| (i, j) | 計算 | acc |
|---|---|---|
| (0,0) | 127·127 + (−127)·127 = 16129 − 16129 | 0 |
| (0,1) | 127·1 + (−127)(−1) | 254 |
| (1,0) | 1·127 + 2·127 | 381 |
| (1,1) | 1·1 + 2·(−1) | −1 |

A 的 W8A8 例子（A_SPEC §6.2）也可以拿來對照你的參考管線：`scale_x = 0x1.020408p-7`、`scale_w = 0x1.020408p-6`、
acc = [[−1568, 1520], [9136, −17649]]。但你的 golden vectors 必須依契約自己推導，不參考 A 的程式碼。

---

## 7. 測試契約（你的 E0 IDs）

Registry 中 `owner` 為 B 的 IDs 共 25 個，執行檔與 required variants 如下（unit 類一律 `dev-debug`、`dev-asan`、`candidate`）。

| E0 ID | 白話 | 執行檔 | 什麼時候才可能真的 PASS |
|---|---|---|---|
| E0-U-MAT-01 | `required_extent` 一般值、rows = 1、ld = cols、ld > cols | `matrix_test` | B1 |
| E0-U-MAT-02 | 任一維度為 0 → `kInvalidShape` | `matrix_test` | B1 |
| E0-U-MAT-03 | `ld < cols` → `kInvalidStride` | `matrix_test` | B1 |
| E0-U-MAT-04 | 兩種不同的 `size_t` 溢位（§6.2） | `matrix_test` | B1 |
| E0-U-MAT-05 | view extent 超過 capacity → `kInsufficientCapacity` | `matrix_test` | B1 |
| E0-U-MAT-06 | GEMM 形狀錯 → `kInvalidShape`；部分或完全重疊 → `kAliasing`；合法時回傳 shape | `matrix_test` | B1 |
| E0-U-MAT-07 | 64-byte 對齊、move 後原物件 empty、capacity = rows·ld | `matrix_test` | B1 |
| E0-U-MAT-08 | `zero_logical` 在 padded view：邏輯元素為 0、sentinel 與 canary 不變 | `matrix_test` | B1 |
| E0-U-MAT-09 | `validate_finite`：NaN、±Inf 在頭、尾、中間；只有 padding 是 NaN 時 OK | `matrix_test` | B1 |
| E0-U-MAT-10 | `allocate`：(a) out 非空、(b) bytes 溢位、(c) 注入 `posix_memalign` 失敗 | `matrix_test` | candidate：B1 的 (a)(b)。dev：(a)(b)＋**Core bridge（A 協調、C 設定、B 讀取）**；在那之前 dev 為 NOT_RUN |
| E0-U-PLAN-01 | 窮舉 M、N、K、P、kind：每個元素恰好被一個 region 覆蓋 | `partition_test` | B2 |
| E0-U-PLAN-02 | 餘數分配（M = 10、P = 4 → 3、3、2、2） | `partition_test` | B2 |
| E0-U-PLAN-03 | `requested_p > L`：`active_p = L`、`requested_p` 保留 | `partition_test` | B2 |
| E0-U-PLAN-04 | M = 1 的 kM：`active_p = 1` | `partition_test` | B2 |
| E0-U-PLAN-05 | kNone 且 P ≠ 1、P = 0、P > 64 → `kInvalidArgument` | `partition_test` | B2 |
| E0-U-PLAN-06 | 人工破壞的 plan → `kInvalidPlan` | `partition_test` | B2 |
| E0-U-PLAN-07 | 主矩陣 shapes 全部整除、各 region 相等 | `partition_test` | B2 |
| E0-U-F32-01 | 小 shapes (1,13,17)、(7,13,11)、(5,9,19)、(3,1,5)：固定容差**且** γ 界 | `kernel_fp32_test` | B3 + **A4** + B4 容差工具 |
| E0-U-F32-02 | 同上，padded ld 與 `GuardedMatrix` | `kernel_fp32_test` | 同上 |
| E0-U-F32-03 | 只算子 region：region 外輸出保持原值 | `kernel_fp32_test` | 同上 |
| E0-U-F32-04 | 非零起始值（§6.4）用 $\gamma_{2K+2}$ 的界 | `kernel_fp32_test` | 同上 |
| E0-U-F32-05 | 大 K：M = 2、N = 3、K = 8192，γ 界 | `kernel_fp32_test` | 同上 |
| E0-U-F32-06 | 大量抵消的 fixture，只用 γ 界 | `kernel_fp32_test` | 同上 |
| E0-U-F32-07 | 輸出全部 finite | `kernel_fp32_test` | B3 |
| E0-U-F32-08 | 整個 region vs 多個 region 的 bitwise parity（記錄 match／mismatch；mismatch 不判 FAIL，但要調查） | `kernel_fp32_test` | B3 + B2 |

你的程式也是別人 IDs 的前提：E0-U-JOB-01／03（owner A，需要你的 `make_fp32_job` 與 kernel）、E0-I-OPF32-*（A）、
E0-S-REPEAT-01／02 的 FP32 部分（C／A）。這些 ID 的整個 PASS 要等所有部分都完成；你交付時只算你那部分的元件檢查。

**PASS 的判讀規則**：至少一個 `CPULP_CHECK*`（0 個 → FAIL）；呼叫別人的 stub 用 `CPULP_REQUIRE_IMPLEMENTED` → NOT_RUN；
NOT_RUN **永遠不是 PASS**。目前 Starter 的 33 passed／101 skipped 只是環境一致性的例子；你實作後，`E0-U-MAT-*` 會先從 Skipped 變成 Failed，再變成 Passed。

---

## 8. 指令（WSL2 Ubuntu，在 repo 根目錄執行）

```bash
export CPULP_ARTIFACTS_ROOT="$HOME/cpulp-artifacts"
cmake --preset dev-debug
cmake --build --preset dev-debug -j
ctest --preset dev-debug -R '^E0-U-MAT-' --output-on-failure
ctest --preset dev-debug -R '^E0-U-PLAN-' --output-on-failure
ctest --preset dev-debug -R '^E0-U-F32-' --output-on-failure
```

數量（`ctest -N -R` 核對）：MAT 10、PLAN 7、F32 8。實作完成前顯示 *Skipped*；**Skipped 不算 PASS**。

直接執行單一 case：

```bash
build/dev-debug/bin/tests/matrix_test --list
build/dev-debug/bin/tests/matrix_test --case E0-U-MAT-04 --variant dev-debug
build/dev-debug/bin/tests/partition_test --case E0-U-PLAN-01 --variant dev-debug
```

ASan 與 release（candidate 候選）：

```bash
cmake --preset dev-asan && cmake --build --preset dev-asan -j && ctest --preset dev-asan -R '^E0-U-(MAT|PLAN|F32)-'
cmake --preset release-portable && cmake --build --preset release-portable -j && ctest --preset release-portable -R '^E0-U-(MAT|PLAN|F32)-'
```

確認沒有 FMA、記錄 vectorization（實作後才有意義；`grep -c` 在 0 個匹配時回傳 exit code 1，這正是期待的結果）：

```bash
objdump -d build/release-portable/src/kernels/CMakeFiles/cpulp_kernels.dir/fp32_region.cpp.o | grep -c vfmadd
cmake -S . -B build/vecinfo -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS="-fopt-info-vec-optimized"
cmake --build build/vecinfo --target cpulp_kernels 2>&1 | grep 'fp32_region'
```

（`build/vecinfo` 只用來看報告，不是 preset、不是正式 build。）

範圍檢查：

```bash
python3 -B scripts/check_responsibilities.py --wp WP-B1 --files src/core/matrix.cpp tests/unit/matrix_test.cpp
python3 -B scripts/check_responsibilities.py --wp WP-B4 --files tests/reference/int64_gemm.cpp tests/reference/quant_reference.cpp tests/reference/fp32_tolerance.cpp
```

---

## 9. 交付物、審查清單、除錯、teach-back

**每個 WP 交付**：patch（或 bundle／PR）＋ `REVIEW.md`（[BUILD_AND_WORKFLOW §9.3](../process/BUILD_AND_WORKFLOW.md)）＋ CTest log；B3 另附 vectorization 與 `vfmadd` 檢查。

**Reviewer（A）會檢查**

- [ ] 所有溢位都在乘法**之前**檢查（不是乘完再看結果是否變小）
- [ ] `allocate` 任何失敗都不改 `*out`；不拋例外（`posix_memalign`，不是 `new`）
- [ ] 任何函式都不碰 padding；region 永遠用全域 `ld`
- [ ] `make_plan` 對任意 M、N、P 恰好覆蓋一次；region 依 index 遞增；region 0 給 caller
- [ ] FP32 kernel：ikj、k 遞增、沒有部分和、沒有 FMA；只寫 region 內的輸出
- [ ] Oracles 沒有呼叫任何 `cpulp` kernel 或 A 的量化函式；γ 定義域檢查存在
- [ ] 測試確實檢查了東西；MAT-10 在 bridge 出現前沒有被寫成 PASS

**常見失敗與除錯**

| 症狀 | 可能原因 |
|---|---|
| MAT-04 (b) 沒有回傳 `kSizeOverflow` | `allocate` 只用 extent 公式，沒檢查 `rows*ld` |
| MAT-08 的 sentinel 被改 | `zero_logical` 用 `memset(data, 0, rows*ld*sizeof(T))` |
| F32-02 canary 被破壞 | 子 region 的 stride 用了 region 寬度，不是 `ld` |
| F32-04 用舊界失敗 | 套用了 §2.2 的 $\gamma_{2K}a$；或在呼叫後才保存 $y^{(0)}$ |
| F32-08 mismatch | tail 迴圈與主迴圈的運算不同、FMA contraction、浮點環境被改；mismatch 不判 FAIL，但必須調查並列入報告 |
| PLAN-01 在某些 P 失敗 | 餘數分給了最後幾個 participant，而不是前 `L % a` 個 |
| Debug 正確、release 偏差 | compiler 產生 FMA（檢查 `vfmadd`）或 flags 被覆蓋 |

**10 分鐘 teach-back 題目**（合併前對 A、C 講解）

1. 用 `ld` 解釋 global stride 與 padded matrix；為什麼不能用 tile 寬度當 stride？
2. 證明分工規則對任意 M、N、P 都恰好覆蓋一次。
3. 為什麼同一份 kernel 在 M 分工、N 分工、Direct、Spawn、Pool 下應該 bitwise 相同？
4. 為什麼 F32-04 需要不同的界？用 §6.4 的數字說明。
5. Owning `Matrix` 與 borrowed `MatrixView` 的生命週期責任各是什麼？

---

## 10. 和實驗設計與結果解讀的連結

**E1 的設計（RQ1）**：3 families × 3 M × 2 dtypes；每組含 Direct1 與 Pool 的 M／N 分工 × P ∈ {2, 4, 8}（M = 1 只用 N 分工），共 108 個 operator-scope 配置。

| 固定 | 變動 |
|---|---|
| kernel（`fp32_ikj_unpacked_v1`／`i8i8i32_ikj_unpacked_v1`）、runtime（Pool）、scope（operator）、CPU map、build、同一 process block 的輸入 | partition（M／N）、shape family、M、P、dtype |

**主要對照**（BENCHMARK §3.6，事前指定）：兩個 dtype 各自，up-like 與 down-like，M = 8、P = 4，
$Q_f = T_{M,f}/T_{N,f}$（分子為 baseline：$Q_f > 1$ 表示 N 分工較快），再比較 $Q_{up}/Q_{down}$。其他曲線都屬 exploratory。

**統計方法（你在 WP-B5 實作，A 與 C 直接使用）**：

1. 單位是 session median $m_{c,s}$；少於 10 個 valid timed samples → 該 config-session 為 `not_run`。
2. 配對比值 $\rho_s = m_{a,s}/m_{b,s}$，在同一 session 內計算；跨 shape 的比較先在同一 replicate 內各自取比值再相除。
3. 摘要：幾何平均 $\mathrm{GM} = \exp(\overline{\log\rho_s})$，並同時呈現所有 session 點。
4. 95% session-block bootstrap（對 $\log\rho_s$ 抽樣）只作描述；不以 call 層級的 bootstrap 製造精確度。
5. 5% 工程門檻：interval 全 > 1.05 收益、全 < 0.95 損失、全在 [0.95, 1.05] 近似相當、其他 unresolved。

**計算範例（虛構數字，只示範公式）**：6 個 sessions 的 $\rho_s$ = 1.10、1.20、0.95、1.05、1.15、1.00 → GM = 1.0716。
若 bootstrap interval 是 [1.01, 1.13]，因為跨過 1.05，分類為 **unresolved**，不是「收益」；若是 [1.06, 1.12]，才是「收益」。

**解讀注意**

- Speedup $S = T_{Direct1}/T_p$；efficiency 要分別報 $S/P_{active}$ 與 $S/P_{requested}$，不得混稱；$S > P$ 不直接解讀為平行效率。
- 不混合不同 CPU、node、build 或 placement policy 的資料。
- 不在看到 pilot 或 formal 資料後才修改門檻或主要對照；若要做，另立 analysis version 並標 exploratory。
- §1 的記憶體存取分析是**可能的機制**，結果可能相反；RQ1 的結論要附 session 點、群聚敏感度（day、leave-one-day-out），不能只看 GM。
