# Work Packages — 工作包與驗收條件（規劃編號 `06`）

本文件保留開發階段的工作包規劃與驗收條件。最終實驗結果見 [FINAL_RESULTS.md](../FINAL_RESULTS.md)。

## 先看這裡

| 我是 | 依序要做的工作包 | 第一個檔案 | 先跑的 tests |
|---|---|---|---|
| A | Quantization（WP-A1）、FP64 Reference（WP-A4）→ INT8 Region Kernel（WP-A2）→ Operator 整合（WP-A3）→ RQ3 分析（WP-A5）；WP-C2a 可用後：Spawn/Join Executor（WP-C2b，C 審查） | `src/quant/quantization.cpp` | `ctest --preset dev-debug -R '^E0-U-(Q|DQ)-'` |
| B | Matrix and Views（WP-B1）→ Partition Planner（WP-B2）→ FP32 Region Kernel（WP-B3）；平行：獨立 Oracles（WP-B4）；之後分析核心＋RQ1（WP-B5） | `src/core/matrix.cpp` | `ctest --preset dev-debug -R '^E0-U-MAT-'` |
| C | Affinity＋CallerPlacement（WP-C1）→ Executor 基底＋Direct（WP-C2a）→ Persistent Pool（WP-C3）→ 壓力測試與跨 Executor 整合（WP-C4）→ E2a＋RQ2（WP-C5）；審查 A 的 Spawn/Join（WP-C2b） | `src/runtime/affinity_linux.cpp`、`src/runtime/direct.cpp` | `ctest --preset dev-debug -R '^E0-U-AFF-'` |

**目前狀態**：共用基礎設施（WP-0）已完成並整合為開發版 Starter；其餘工作包尚未開始（對應函式都是 stub，tests 為 NOT_RUN）。
每個 WP 的「Exact files」「Required tests」「Acceptance」是合併前的檢查依據；檔案層級的權威對應在 `docs/MODULE_RESPONSIBILITIES.tsv`（§7）。
入門與測試指令見 [`../GETTING_STARTED.md`](../GETTING_STARTED.md)，協作流程見 [`../../CONTRIBUTING.md`](../../CONTRIBUTING.md)；給每位成員的作業說明見 [`../team/README.md`](../team/README.md)。

**WP 代號不是永久的人員指派**。2026-11-14 的分工調整把 Spawn/Join Executor 從 C 移給 A，代號仍為 WP-C2b（避免全域改名）；本文件中 WP-C2b 的內容、相依與驗收條件都不變，只有主要實作者（A）與 reviewer（C）改變。

文中 `02`、`03`… 是規劃文件編號（`02` = `docs/contracts/API.md`，對照見 `docs/GLOSSARY.md` §4）；「P」指課程 Proposal。

---

## 0. 背景

形式比照 PP Homework：**Starter（WP-0）提供管線、介面與測試框架；各工作包實作研究核心**。Starter 只提供宣告、stub（回傳 `kNotImplemented`）與共用工具，**不含任何 WP 的演算法**。

---

## 1. 原則

1. **分工**：A＝W8A8／RQ3（另負責共用基礎設施與整合協調，以及 Spawn/Join Executor WP-C2b）；B＝FP32 kernel／partition／RQ1；C＝Pthreads runtime（affinity、executor 基底、Direct、Pool、壓力測試）／RQ2。這取代 PL `team_project_brief.md` 的舊 A–E 工作包（`08` C-03）。
2. **A 親自實作 W8A8 核心**：量化、INT8 kernel、dequantization、operator 整合，本設計只給介面與數值契約。
3. **Oracle 由非主要實作者撰寫**：FP64 reference（A 寫，給 B 用）；INT64 reference、參考量化器、容差工具（B 寫，給 A 用）。
4. **每個 WP 都要有實質程式工作**，並由另一位成員 review。
5. **每人負責一個 RQ 的分析與報告章節**，另一位成員交叉審閱；三人共同參與實驗執行與最終報告。
6. **既有程式碼**（任何成員的個人研究 repo）預設不複製；若經 A 核准並告知 B、C 而重用，必須記入 `docs/PROVENANCE.md`（`08` D-20）。
7. **部分檢查不等於整個 ID PASS**：有些 E0 ID 需要多個 WP 的程式，例如：
   - E0-U-JOB-01／03 需要三個 factory 或兩個 kernel；
   - E0-I-SCOPE-01 需要 FP32 與 W8A8 兩種 dtype；
   - E0-U-MAT-10 需要 fault hook。

   各 WP 交付時通過的只是自己那部分的元件檢查。缺少的部分仍是 stub 時，case 回報 NOT_RUN，不得改寫成 PASS。所有部分都完成、case 結果為 PASS，整個 ID 才算通過。

## 2. 工作量評估與調整

估計包含實作、測試、文件與 review 修正，單位為小時，**只是粗估**（UNVERIFIED，依個人經驗會有很大差異）。

| 成員 | 原始指派 | 估計 | 評估 |
|---|---|---|---|
| A | A1 量化 8–12、A2 INT8 kernel 4–6、A3 operator 整合 10–14、A4 FP64 reference 3–4、A5 RQ3 分析 10–14；另有 Starter 審查與整合 15–20 | 50–70 | 偏重，主要來自整合協調工作 |
| B | B1 matrix 6–8、B2 planner 6–8、B3 FP32 kernel 4–6、B4 oracles 8–12、B5 分析核心＋RQ1 14–20 | 38–54 | 合理 |
| C | C1 affinity＋CallerPlacement 7–10、C2a 基底＋Direct 5–7、C2b Spawn 6–9、C3 Pool 16–24、C4 stress／fault tests 10–14、C5 E2a＋平台擷取＋campaign 執行＋RQ2 12–18 | 56–82 | **明顯過重**；Pool 與失敗清理是全專題最難的同步程式 |

**建議調整（不改變 A 親自做 W8A8）**

1. `scripts/capture_platform.py` 與 `scripts/run_campaign.py` 的骨架移入 **WP-0 Starter**；C 只負責 E2a sequence driver 與 RQ2 分析。正式 campaign 的**執行**由三人輪值（排程見 `09`）。
2. 分析共用核心（session median、paired ratio、bootstrap、5% 分類）由 **B** 負責（WP-B5），C 與 A 的 RQ 分析直接使用。
3. 調整後 C 約 47–68 小時，仍是最重，但 C 的工作集中在 RQ2 本身。若進度落後，第一個可移出的是 **E0-S-FAULT 測試中的 restore 注入與 Spawn 注入**（改由 A 撰寫測試、C 實作 hook），其次是 **WP-C2b Spawn**（由 B 使用 C2a 的 worker 啟動 helper 實作；R1 拆分後它與 Pool 互不依賴，可以交給別人）。這兩個退路寫在 `09` §5。
4. （已完成）WP-0 已整合為開發版 Starter，A 已逐檔審查。
5. （2026-11-14 採用）第 3 點的第二個退路已提前採用，但改為由 **A**（而非 B）實作 WP-C2b Spawn，C 審查。粗估因此變為 A 約 56–79 小時、C 約 41–59 小時（只是把 C2b 的 6–9 小時從 C 移到 A，仍是 UNVERIFIED 粗估；這不是量化的平衡，A 刻意承擔較多）。C 的 Pool 與失敗清理仍是全專題最難、最獨立的同步工程。Spawn 的三個專屬 E0 cases（E0-I-AFF-02、E0-S-REPEAT-02、E0-S-FAULT-03）隨之移到 `tests/integration/spawn_test.cpp`，registry 的 `owner` 欄改為 A；其他 runtime 與跨 Executor 的 cases 仍屬 C。

---

## 3. 共用基礎設施（WP-0 Starter Skeleton）— 主要實作者：A；狀態：已完成

| 欄位 | 內容 |
|---|---|
| Prerequisites | Contract Review 通過（`08` §6 全部勾選） |
| Exact files | 頂層 `CMakeLists.txt`、`CMakePresets.json`、`cmake/*`、`.gitignore`、`README.md`；`include/cpulp/*.hpp`（**全部宣告**，依 `02`）；`src/*/` 的 stub `.cpp`（〔R1／R1.1, F05／N03〕回傳 `Status` 者一律 `CPULP_STATUS_STUB("WP-xx name")`；其他一律 `CPULP_STUB("WP-xx name")`；**禁止空本體與手寫 `kNotImplemented`**，`07` §5.1）；`src/bench/*`（runner 管線，含〔R1.1〕`sha256.cpp`）；`tests/support/*`（含 `CPULP_CASE` 與 case 結果輸出）；`tests/CMakeLists.txt`（依 registry 每個 E0 ID 註冊一個 CTest）、`tests/e0_registry.tsv`（105＋R1.1 新增 IDs 全部列出）、`tests/fixtures/*`，以及每個測試檔的空殼（case 以 NOT_RUN 回報）；`configs/matrix_v1.json`；`scripts/expand_matrix.py`、`make_order.py`、`validate_raw.py`、`e0_gate.py`、`build_info.py`、`check_responsibilities.py`（原 `check_ownership.py`）、`check_stubs.py`、`check_source_clean.py`、`import_results.py`、`capture_platform.py`、`run_campaign.py`（骨架）；`docs/` 下 `01` §7 所列的全部文件（一次性轉寫）、`docs/MODULE_RESPONSIBILITIES.tsv`（原 `docs/OWNERSHIP.tsv`）、`docs/PROVENANCE.md`（空表） |
| Provided API | `02` 的全部宣告；`src/bench` 的內部 API |
| Required implementation | 只有基礎設施：build、presets、build_info、test harness、GuardedMatrix、ProbeJob、Watchdog、trace recorder、TSV reader、RawWriter、manifest writer、scope 流程骨架（呼叫各 WP 的函式）、config 展開與驗證、order 產生、raw 驗證、E0 報告彙整、責任範圍檢查 |
| **不得包含** | 量化、INT8／FP32 kernel 迴圈、planner 演算法、executor 同步、operator 次序的實作 |
| Required tests | E0-U-STATUS-01、E0-U-CFG-01～03、E0-U-RAW-01～04、〔R1.1〕E0-U-SHA-01、E0-U-STUB-01～04、E0-U-GATE-01～05 必須 PASS；其他所有 cases 必須能編譯並回報 NOT_RUN；`check_stubs.py` 回報的 stub 數等於 WP 函式總數（兩類 stub 都計入） |
| Acceptance | 六個 presets 都能 configure、build 並以 `ctest --preset <p>` 執行；`ctest` 顯示「PASS 只有 Starter 自己的 cases，其餘全部 Not Run，沒有 FAIL」；`e0_gate.py --check-registry` 通過；`e0_gate.py` 對此 skeleton 的判定為 **FAIL**（因為有 NOT_RUN 與 stub，這是正確結果）；`expand_matrix.py --check` 輸出 164／18；README 的命令逐條可執行 |
| Integration | A 審查後合併進 `main`（已完成）；之後各 WP 以此為基準 |
| Teaching | A 向 B、C 說明 build presets、測試結果的三種狀態、如何新增測試檔 |
| Contribution | 共同基礎設施（final report 標為 Starter，不計入任何 RQ 核心貢獻） |

---

## 4. Member A — W8A8 / Operator / RQ3 / Spawn

### Quantization（WP-A1）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0；WP-B1（`MatrixView`、`zero_logical`） |
| Exact files | `src/quant/quantization.cpp`；`tests/unit/quant_*.cpp` |
| Provided API | `02` C5.1 的宣告 |
| Required implementation | `compute_symmetric_scale`（含明確 finite 檢查）、`quantize_symmetric`、`combine_scales`、`dequantize`、`validate_k_bound`、`validate_symmetric_int8`，全部依 `03` §3 |
| Required tests | E0-U-Q-01～10、E0-U-Q-12、E0-U-DQ-01～03。E0-U-Q-11 測的是 `prepare_w8a8_weights`（WP-A3 實作），列在 WP-A3 的驗收 |
| Acceptance | 上列測試在 `dev-debug`、`dev-asan`、`release-portable` 全部 PASS；與 B 的參考量化器 bitwise 一致；`dequantize` 的非 finite 回報依 `03` §3.5；vectorization report 附在 review 中（只作記錄） |
| Integration | 見 `07` §9 |
| Teaching | 能解釋：為什麼禁止乘倒數、為什麼 NaN 需要明確檢查、K 上界從何而來、`int32→float` 何時不精確 |
| Contribution | W8A8 數值管線的實作與驗證 |

### INT8 Region Kernel（WP-A2）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0；WP-B1、WP-B2 |
| Exact files | `src/kernels/i8_region.cpp`（含 `make_i8_job` 與 entry trampoline）；`tests/unit/kernel_i8_*.cpp` |
| Provided API | `02` C3.1、C3.3 |
| Required implementation | `i8_region_accumulate`：未 packing、compiler-vectorized ikj、INT32 累加；不得手寫 intrinsics（P §4.1） |
| Required tests | E0-U-I8-01～06、E0-U-JOB-01～03（INT8 部分） |
| Acceptance | 與 B 的 INT64 reference 完全相等；附 `-fopt-info-vec` 與 `objdump` 摘錄（記錄實際 codegen，`08` R-06） |
| Teaching | 能說明 ikj 對 row-major 的存取模式，以及 compiler 對 int8×int8→int32 實際產生的指令 |
| Contribution | INT8 compute path 的實作與 codegen 證據 |

### Operator Integration（WP-A3）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-A1、WP-A2、WP-B3、WP-C2a 的 Direct（Spawn／Pool 完成後再擴充同一組測試） |
| Exact files | `src/operator/linear_operator.cpp`；`tests/integration/operator_*.cpp`；`tests/unit/quant_test.cpp` 中的 E0-U-Q-11 |
| Provided API | `02` C5 |
| Required implementation | `prepare_w8a8_weights`、`make_w8a8_workspace`、`linear_fp32`、`linear_w8a8`、`prepare_compute_fp32`、`prepare_compute_w8a8`；依 `03` §6 的次序；錯誤時的輸出狀態依 `02` C5 Errors 的分類；trace 埋點（`05` §6） |
| Required tests | E0-U-Q-11、E0-I-OPF32-01～05、E0-I-OPW8-01～05、E0-I-SCOPE-01～02（與 Starter 共同） |
| Acceptance | 對三種 executor 全部 PASS；W8A8 與參考管線 bitwise 一致；每次呼叫無配置（ASan 與 trace 確認） |
| Teaching | 能逐步說明 operator scope 與 compute scope 的差異，以及 $O-C$ 為何不是純量化成本 |
| Contribution | FP32／W8A8 完整 operator 與 scope 邊界 |

### Starter 補完：`validate_job`（A）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0；WP-B2 的 `validate_plan`（合法與非法 plan 的測試需要它） |
| Exact files | `src/core/compute_job.cpp`；`tests/unit/compute_job_test.cpp` 中的 E0-U-JOB-02 |
| Provided API | `02` C3.1（含 `validate_job` 的檢查範圍表） |
| Required implementation | 只檢查 `02` C3.1 表中可觀測的欄位；不推論 `ctx` 指向的型別，不新增 tag 或 library 相依 |
| Required tests | E0-U-JOB-02 |
| Acceptance | **在 WP-C2a 整合之前**完成，因為 C2a 的 `run()` 前置檢查第 4 步會呼叫它；E0-U-JOB-02 在 registry 要求的 variants PASS |
| JOB 的共同相依 | E0-U-JOB-01 需要 `make_fp32_job`（B3）、`make_i8_job`（A2）、`make_empty_job`（C2a）；E0-U-JOB-03 需要 FP32 與 INT8 kernel（B3、A2）。各 WP 只完成自己那部分的元件檢查；所有 factory 與 kernel 都完成後，這兩個 ID 才可能 PASS（§1 第 7 條） |
| Contribution | 共同基礎設施（Starter） |

### FP64 Reference，給 B 的 oracle（WP-A4）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0 |
| Exact files | `tests/reference/fp64_gemm.hpp/.cpp`；`tests/unit/reference_fp64_*.cpp` |
| Required implementation | 依 `03` §2.2 計算 $r_{ij}$ 與 $a_{ij}$（double、k 遞增）；支援 padded ld |
| Required tests | 手算的小例子（例如 2×3×2）完全相等；與 naive 三重迴圈的 long double 版本一致 |
| Acceptance | B 確認能用於 E0-U-F32 |
| Contribution | 獨立 oracle |

### RQ3／E3 分析與跨 dtype 誤差（WP-A5）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-B5（分析核心）、formal 或 pilot 資料（pilot 只用於除錯腳本） |
| Exact files | `analysis/rq3/*` |
| Required implementation | `04` §7.6 全部量；跨 dtype 的 operator 比值與 compute 診斷比值；`03` §4 的誤差指標表 |
| Required tests | 以合成資料（標 `synthetic_fixture`）驗證公式：已知 $A$ 時能回推；$B_C$ 跨 0 時正確標 `undefined/unstable` |
| Acceptance | 報告表格可由 raw 重建；B 審閱 |
| Contribution | RQ3 的答案 |

### Spawn/Join Executor（WP-C2b；primary implementer A，reviewer C）

> 2026-11-14 起由 A 實作、C 審查（代號保留）。worker 啟動 helper（`src/runtime/worker_start.*`）、executor 基底（`executor.cpp`）、fault hooks 與 Pool 仍屬 C（WP-C2a／C3）；A 不修改它們，需要改 helper 介面時向 C 提出。完整作業說明見 [`../team/A_SPEC.md`](../team/A_SPEC.md)。

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-C2a |
| Exact files | `src/runtime/spawn.cpp`；`tests/integration/spawn_*.cpp` |
| Required implementation | 每次 `run()`：以 helper 建立 `active_p-1` 個 threads（thread r 負責 region r）→ `spawn_start_barrier_v1` → caller region 0 → join；失敗清理（abort、喚醒、join 全部） |
| Required tests | **A 自己撰寫**（`tests/integration/spawn_test.cpp`）：E0-I-AFF-02、E0-S-REPEAT-02、E0-S-FAULT-03。**C 撰寫、Spawn 部分由 A 的實作通過**（`executor_test.cpp`，共用 ID）：E0-I-COVER-01～04、E0-I-M1-01、E0-I-AFF-03～04（Spawn）。共用 ID 要等所有 executor 都完成才可能整個 PASS（§1 第 7 條） |
| Acceptance | 上列在 `dev-debug`、`dev-asan` PASS；C 審查通過 |
| Teaching | 能畫出 Spawn 一次呼叫的時間線，並說明失敗時如何保證每個已建 thread 都被 join |
| Contribution | Spawn runtime |

---

## 5. Member B — Matrix / Partition / FP32 / RQ1

### Matrix and Views（WP-B1）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0 |
| Exact files | `src/core/matrix.cpp`（所有 template 在此明確實例化，不修改 header）；`tests/unit/matrix_*.cpp` |
| Provided API | `02` C1 |
| Required implementation | `Matrix` 對齊配置（`posix_memalign`，不拋例外）與 move、`required_extent`、`validate_view`、`validate_gemm_*`、`view_byte_range`、`ranges_overlap`、`zero_logical`、`validate_finite`（〔R1〕） |
| Required tests | E0-U-MAT-01～09；E0-U-MAT-10 的 (a)(b) |
| Acceptance | ASan 無錯；所有溢位情況被拒絕。〔釐清〕E0-U-MAT-10 的 (c)（`posix_memalign` 失敗注入）需要 test-only fault hook，列為**整合驗收**：B1 單獨交付時，MAT-10 在 dev variants 回報 NOT_RUN 是正確結果，不算 FAIL，也不算 PASS；candidate 只要求 (a)(b) |
| MAT-10 fault hook（整合設計） | `Matrix::allocate` 在 `cpulp_core`，而 `cpulp_runtime` 依賴 `cpulp_core`，所以 core **不得**呼叫或依賴 runtime。做法：<ul><li>在 Core 層放一個 test-only 的最小 bool 狀態（bridge），只在 `CPULP_FAULT_INJECTION=ON` 時編譯；放在 `src/core` 的內部 header，不是 public API。</li><li>runtime 的 `set_fault_plan`／`clear_fault_plan` 依 `fail_aligned_alloc` 設定與清除這個 Core 狀態；相依方向仍是 runtime → core。</li><li>`Matrix::allocate` 在真正呼叫 `posix_memalign` 之前讀取它；為 true 時回傳 `kAllocationFailed`，`*out` 不變。</li></ul>分工：A 協調並整合 Core bridge；C 負責 fault plan 的設定、清除與 runtime 端的 faults；B 在 `Matrix::allocate` 中使用這個 hook；C 與 B 以 E0-U-MAT-10 (c) 對照測試兩端（C 的 setter 確實設定與清除 Core 狀態，B 的注入點因此回傳 `kAllocationFailed`）。時間點：WP-B1 與 WP-C2a 正式整合時。正式 build 不含 bridge 與 hook。目前**尚未實作**，CMake 也尚未修改；若新增檔案，要同步更新 `docs/MODULE_RESPONSIBILITIES.tsv` |
| Teaching | 能用 `ld` 解釋 global stride 與 padded matrix，並說明為何不能用 tile 寬度當 stride |
| Contribution | 共同資料表示法 |

### Partition Planner（WP-B2）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-B1 |
| Exact files | `src/core/partition.cpp`；`tests/unit/partition_*.cpp` |
| Provided API | `02` C2 |
| Required implementation | `make_plan`、`validate_plan`，依 `02` C2 的餘數規則 |
| Required tests | E0-U-PLAN-01～07 |
| Acceptance | 窮舉測試全部 PASS |
| Teaching | 能證明分工規則對任意 M、N、P 都恰好覆蓋一次 |
| Contribution | M/N 分工的實作（RQ1 的處理變因） |

### FP32 Region Kernel（WP-B3）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-B1、WP-B2、WP-A4 |
| Exact files | `src/kernels/fp32_region.cpp`（含 `make_fp32_job`）；`tests/unit/kernel_fp32_*.cpp` |
| Provided API | `02` C3.1、C3.2 |
| Required implementation | 未 packing、compiler-vectorized ikj；不得手寫 intrinsics |
| Required tests | E0-U-F32-01～08、E0-U-JOB-01～03（FP32 部分） |
| Acceptance | 固定容差與 γ 界；附 vectorization 證據；確認沒有 FMA 指令（`objdump` 搜尋 `vfmadd`） |
| Teaching | 能解釋為什麼同一份 kernel 在不同 partition 下應 bitwise 相同 |
| Contribution | FP32 compute path |

### Independent Oracles，給 A 的 oracle（WP-B4）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0 |
| Exact files | `tests/reference/int64_gemm.*`、`tests/reference/quant_reference.*`、`tests/reference/fp32_tolerance.*`；`tests/unit/reference_*.cpp` |
| Required implementation | INT64 GEMM；逐字依 `03` §3 的參考量化器與參考管線（`03` §3.6）；固定容差與 γ<sub>2K</sub> 檢查工具 |
| Required tests | 手算例子；half-way、全零、NaN 等 golden vectors（由 B 依 `03` 手算，不參考 A 的實作） |
| Acceptance | A 確認可用於 E0-U-Q、E0-U-I8、E0-I-OPW8 |
| Contribution | 獨立 oracle 與數值驗證工具 |

### Analysis Core + RQ1（WP-B5）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0 的 `validate_raw.py`；`analysis/requirements.txt` 經核准（`08` D-19） |
| Exact files | `analysis/common/*`、`analysis/rq1/*` |
| Required implementation | 讀取並驗證 raw／manifest；session median；paired ratio；幾何平均；session-block bootstrap；5% 分類；day 群聚與 leave-one-day-out（`04` §7）；RQ1 的 $Q_f$、$Q_{up}/Q_{down}$、speedup／efficiency 曲線 |
| Required tests | 合成資料（標 `synthetic_fixture`）：已知比值能回推；interval 剛好跨 1.05 時被分為 unresolved；固定 seed 可重現 |
| Acceptance | A、C 的 RQ 分析可直接使用；C 審閱 |
| Contribution | 統計方法實作與 RQ1 的答案 |

---

## 6. Member C — Runtime / RQ2

### Affinity + CallerPlacement（WP-C1）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0 |
| Exact files | `src/runtime/affinity_linux.cpp`（含〔R1〕`CallerPlacement`）；`tests/unit/affinity_*.cpp` |
| Provided API | `02` C4.1 |
| Required implementation | get／set／pin-and-verify／validate／parse／format；`CallerPlacement::acquire/release` |
| Required tests | E0-U-AFF-01～07 |
| Acceptance | 在 WSL2 開發機與至少一台原生 Linux（若可取得）PASS；限制記錄在 review |
| Teaching | 能說明 allowed set、SMT sibling、WSL2 pinning 的限制，以及為什麼 workers 要用 caller 的「原」mask 判斷合法性 |
| Contribution | CPU placement 控制 |

〔R1, F14〕r0 把 Pool 排在「Spawn 全部完成」之後，使 Pool（最難、最長）被不必要地延後。R1 把 runtime 拆成**共同基礎 → 兩條平行分支**：

```
WP-C1 → WP-C2a（executor 基底 + worker 啟動 helper + Direct + empty job）       [C]
                 ├─► WP-C2b Spawn/Join                                       [A 實作；C 審查]
                 └─► WP-C3  Persistent Pool      （兩者平行；Pool 不等待 Spawn） [C]
```

### Executor Base + Direct + Empty Job（WP-C2a）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-C1、WP-B2；A 的 `validate_job`（§4「Starter 補完」） |
| Exact files | `src/runtime/executor.cpp`（`make_executor`、基底類別、狀態機、前置檢查順序；在 `start(placement)` 成功時記錄 owner thread，`02` C4.2）、`src/runtime/worker_start.hpp/.cpp`（〔R1〕共用 helper：建立一個 worker thread、在 thread 內 pin 到指定 CPU 並回讀、回報 ready；Spawn 與 Pool 共用）、`src/runtime/direct.cpp`、`src/runtime/empty_job.cpp`、`src/runtime/fault_injection.*`；`tests/integration/executor_*.cpp` |
| Provided API | `02` C3.1 的 `make_empty_job`、C4.2 |
| Required implementation | 狀態機；`02` C4.2 前置檢查順序（`kWrongThread` → lifecycle → `kBusy` → job／plan；尚未記錄 owner 時跳過第 1 步）；Direct；worker 啟動 helper 與失敗回報；fault／觀測 hooks（`05` §5.1；其中 `fail_aligned_alloc` 由 `set_fault_plan`／`clear_fault_plan` 設定 Core 層的 test-only bridge，供 E0-U-MAT-10 (c)，見 WP-B1） |
| Required tests | E0-I-COVER-01～03（Direct）、E0-I-AFF-01、E0-I-AFF-03（Direct）、E0-S-SHUT-02～03、E0-S-SHUT-06～07（Direct）、E0-S-BUSY-01～02（Direct）；worker 啟動 helper 的單元測試 |
| Acceptance | **最先交付**：解鎖 A3 的整合測試、M2 垂直切片，以及 C2b 與 C3 的平行開發 |
| Teaching | 能說明前置檢查的順序與理由 |
| Contribution | Executor 共同基礎與 Direct |

### Spawn/Join（WP-C2b）

2026-11-14 起由 A 實作、C 審查；工作內容與驗收條件見 §4「Spawn/Join Executor（WP-C2b；primary implementer A，reviewer C）」。C 保留它依賴的 worker 啟動 helper（WP-C2a）與共用的跨 executor tests（WP-C4）。

### Persistent Blocking Pool（WP-C3）

| 欄位 | 內容 |
|---|---|
| Prerequisites | **WP-C2a**（不需要 C2b） |
| Exact files | `src/runtime/pool.cpp`；`tests/integration/pool_*.cpp`；`docs/process/pool_sync_note.md`（同步說明，見下） |
| Required implementation | `start(placement)`（以 helper 建立 workers、各自 pin、全部 readiness）、`run`（generation、依 `02` C4.2 的規範性語意通知 workers——允許 individual notification 或 broadcast＋predicates——caller region 0、只有 active workers 遞減完成計數）、`stop`（喚醒全部並 join）、失敗清理、`blocking_condvar_v1`、`sync_impl_id()`；〔R1.1, N01〕`PoolExecutor::~PoolExecutor()` 依 `02` C4.2 解構政策（Stopped／Created 才釋放；Ready 或 Poisoned → `fail_stop`），基底解構子不做 cleanup |
| Required tests | E0-I-COVER-01～04（Pool）、E0-I-M1-01、E0-I-AFF-01～04（Pool）、E0-S-REPEAT-01、E0-S-FAULT-01～02、E0-S-SHUT-01、E0-S-SHUT-04～07（含〔R1.1, N01〕Ready 狀態解構的 death test）、E0-S-TSAN-01 |
| Acceptance | 上列全部 PASS（含 ASan）；TSan 若可用必須 PASS；**附 synchronization note**：mutex／condvar 數量與保護範圍、每個 wait 的 predicate、選用的通知方式及理由、happens-before 論證、inactive workers 不觸碰借用資料的理由、shutdown 喚醒所有 workers 的方式；選定的 `sync_impl_id` 登錄於 DF-05 |
| Teaching | 能逐步說明 job 發布到完成的 happens-before，並解釋為何每個 wait 都要以 predicate 重查、為何不能依賴「signal N 次喚醒哪 N 個」 |
| Contribution | Persistent Pool（RQ2 的核心處理變因） |

### Runtime Stress and Fault Tests（WP-C4）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-C2a；各測試隨 WP-C2b、WP-C3 完成而啟用 |
| Exact files | `tests/stress/*` |
| Required tests | E0-S-REPEAT-01、E0-S-UAR-01、E0-S-FAULT-01～02、E0-S-FAULT-04～06、E0-S-SHUT-01～07、E0-S-BUSY-01～02、E0-S-TSAN-01。〔2026-11-14〕E0-S-REPEAT-02 與 E0-S-FAULT-03 是 Spawn 專屬，已移到 WP-C2b（A，`tests/integration/spawn_test.cpp`；registry label 仍為 `stress`），C 審查；SHUT／BUSY 等 cases 的 Spawn 參數組仍由 C 撰寫 |
| Acceptance | 在 `dev-debug`、`dev-asan` PASS；`dev-tsan` PASS 或依 `05` §7.3 waiver |
| Contribution | Runtime 正確性證據 |

### E2a Sequence Driver + RQ2（WP-C5）

| 欄位 | 內容 |
|---|---|
| Prerequisites | WP-0 runner、WP-A3、WP-C3 |
| Exact files | `src/bench/sequence.cpp`（`run_sequence_cell`）；`analysis/rq2/*` |
| Required implementation | `04` §2.6 的 `sequence_total_v1`（Q1–Q10 的唯一序列與失敗清理）；E2 與 E2a 的分析（`04` §7.5） |
| Required tests | E0-I-SCOPE-04、E0-I-REL-02 |
| Acceptance | Trace 證明恰好 R 次呼叫與正確的 timer 邊界 |
| Contribution | RQ2 的答案（lifecycle 與 setup 攤提） |

---

## 7. Module Responsibility Matrix（由 `docs/MODULE_RESPONSIBILITIES.tsv` 產生）

「Implementer」是主要實作者；「Reviewer」必須在合併前審閱；`wp` 欄列出可以修改該路徑的工作包，其他工作包修改需要核准的 CCR（`07` §9.4）。第一個符合的 pattern 生效（例如 `src/runtime/pool.cpp` 先於 `src/runtime/*`）。

權威來源是 TSV；本表由下列命令產生，請勿手改。TSV 修改後重新產生並貼上：

```bash
python3 -B scripts/check_responsibilities.py --render
```

（凍結前的手寫版本是本表的前身；轉寫為 TSV 後以 TSV 為準，`01` §7。）

| Path | Implementer | Reviewer | WP | Note |
|---|---|---|---|---|
| `CMakeLists.txt` | A | C | WP-0 | - |
| `CMakePresets.json` | A | C | WP-0 | - |
| `cmake/*` | A | C | WP-0 | - |
| `.gitignore` | A | B | WP-0 | - |
| `README.md` | A | B | WP-0 | - |
| `CONTRIBUTING.md` | A | B;C | WP-0 | team workflow; changes agreed by all three members |
| `include/cpulp/version.hpp` | A | B;C | WP-0 | - |
| `include/cpulp/status.hpp` | A | B;C | WP-0 | - |
| `include/cpulp/compute_job.hpp` | A | B;C | WP-0 | - |
| `include/cpulp/matrix.hpp` | A | A | WP-0 | declaration A (WP-0); later content changes: B via CCR |
| `include/cpulp/partition.hpp` | A | A | WP-0 | declaration A (WP-0); later content changes: B via CCR |
| `include/cpulp/kernel_fp32.hpp` | A | A | WP-0 | declaration A (WP-0); later content changes: B via CCR |
| `include/cpulp/kernel_i8.hpp` | A | B | WP-0;WP-A2 | - |
| `include/cpulp/quantization.hpp` | A | B | WP-0;WP-A1 | - |
| `include/cpulp/linear_operator.hpp` | A | B | WP-0;WP-A3 | - |
| `include/cpulp/affinity.hpp` | A | A | WP-0 | declaration A (WP-0); later: C via CCR |
| `include/cpulp/executor.hpp` | A | A | WP-0 | declaration A (WP-0); later: C via CCR |
| `src/CMakeLists.txt` | A | C | WP-0 | - |
| `src/*/CMakeLists.txt` | A | C | WP-0 | per-module build files (M1 addition) |
| `src/core/status.cpp` | A | B | WP-0 | - |
| `src/core/stub_hook.hpp` | A | B | WP-0 | M1 addition (internal) |
| `src/core/trace.*` | A | C | WP-0 | M1 addition (CPULP_TRACE, 05 §6) |
| `src/core/compute_job.cpp` | A | B;C | WP-0 | validate_job: A completes it before WP-C2a integration (WORK_PACKAGES §4) |
| `src/core/matrix.cpp` | B | A | WP-B1 | - |
| `src/core/partition.cpp` | B | A | WP-B2 | - |
| `src/kernels/fp32_region.cpp` | B | A | WP-B3 | - |
| `src/kernels/i8_region.cpp` | A | B | WP-A2 | - |
| `src/quant/quantization.cpp` | A | B | WP-A1 | - |
| `src/operator/linear_operator.cpp` | A | C | WP-A3 | - |
| `src/runtime/affinity_linux.cpp` | C | A | WP-C1 | - |
| `src/runtime/spawn.cpp` | A | C | WP-C2b | Spawn/Join moved from C to A (2026-11-14); uses C's worker_start helper (WP-C2a), which stays with C |
| `src/runtime/pool.cpp` | C | A;B | WP-C3 | - |
| `src/runtime/*` | C | A | WP-C2a | executor.cpp, executor_impl.hpp (M1 addition), worker_start.*, direct.cpp, empty_job.cpp, fault_injection.* |
| `src/bench/sequence.*` | C | A | WP-C5 | - |
| `src/bench/*` | A | B;C | WP-0 | - |
| `tests/CMakeLists.txt` | A | B;C | WP-0 | - |
| `tests/e0_registry.tsv` | A | B;C | WP-0 | members add their own rows by patch |
| `tests/fixtures/*` | A | B;C | WP-0 | - |
| `tests/support/*` | A | C | WP-0 | - |
| `tests/reference/CMakeLists.txt` | A | B | WP-0 | - |
| `tests/reference/fp64_gemm.*` | A | B | WP-A4 | - |
| `tests/reference/*` | B | A | WP-B4 | - |
| `tests/unit/matrix_*` | B | A | WP-B1 | - |
| `tests/unit/partition_*` | B | A | WP-B2 | - |
| `tests/unit/kernel_fp32_*` | B | A | WP-B3 | - |
| `tests/unit/quant_*` | A | B | WP-A1;WP-A3 | E0-U-Q-11 (prepare_w8a8_weights) is accepted with WP-A3 |
| `tests/unit/kernel_i8_*` | A | B | WP-A2 | - |
| `tests/unit/reference_fp64_*` | A | B | WP-A4 | - |
| `tests/unit/reference_*` | B | A | WP-B4 | - |
| `tests/unit/affinity_*` | C | A | WP-C1 | - |
| `tests/unit/status_*` | A | B | WP-0 | - |
| `tests/unit/config_*` | A | B | WP-0 | - |
| `tests/unit/raw_*` | A | B | WP-0 | - |
| `tests/unit/sha256_*` | A | B | WP-0 | M1 addition (E0-U-SHA-01) |
| `tests/unit/compute_job_*` | A | B;C | WP-0;WP-B3;WP-A2;WP-C2a | M1 addition: E0-U-JOB cases span the B3/A2/C2a factories |
| `tests/integration/operator_*` | A | C | WP-A3 | - |
| `tests/integration/executor_*` | C | A | WP-C2a;WP-C2b;WP-C3 | shared cross-executor cases (incl. their Spawn variants) stay with C |
| `tests/integration/spawn_*` | A | C | WP-C2b | spawn_test.cpp: E0-I-AFF-02, E0-S-REPEAT-02, E0-S-FAULT-03 |
| `tests/integration/pool_*` | C | A | WP-C3 | - |
| `tests/integration/scope_*` | A | C | WP-0;WP-A3;WP-C5 | - |
| `tests/integration/release_*` | A | C | WP-0;WP-C5 | M1 addition (E0-I-REL-01/02) |
| `tests/stress/*` | C | A | WP-C4 | - |
| `configs/platform/*` | C | A | WP-C1;WP-C5 | - |
| `configs/*` | A | B;C | WP-0 | - |
| `scripts/*` | A | B | WP-0 | - |
| `analysis/rq2/*` | C | B | WP-C5 | - |
| `analysis/rq3/*` | A | B | WP-A5 | - |
| `analysis/*` | B | C | WP-B5 | common/, rq1/, requirements.txt, README.md |
| `results/*` | A | A;B;C | - | generated by the runner; imported by scripts/import_results.py, committed by A (integration) |
| `docs/process/pool_sync_note.md` | C | A;B | WP-C3 | - |
| `docs/*` | A | B;C | - | - |

## 8. 報告與分析分工

| 章節／產出 | 主筆 | 審閱 |
|---|---|---|
| Method：數值契約、operator 與 scopes | A | B |
| Method：partition、FP32 kernel、統計方法 | B | C |
| Method：runtime、affinity、lifecycle | C | A |
| Results：RQ1 | B | A |
| Results：RQ2、E2a | C | B |
| Results：RQ3、跨 dtype 誤差 | A | C |
| Limitations、Related work、每人貢獻 | A（整合） | B、C |
