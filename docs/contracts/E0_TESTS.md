# 05 — E0 Correctness & Integration Test Plan（SSOT：測試清單與 gate 規則）

依據：Proposal §4.4 E0（P p.3）、§4.2–§4.3；數值規則以 `03` 為準，API 以 `02` 為準。

> **狀態聲明**：本文件只是測試**規劃**。目前沒有任何測試被撰寫或執行，因此沒有任何一項是 PASS。

---

## 1. 原則

| 原則 | 內容 |
|---|---|
| 不以假資料宣稱通過 | Mock、stub 或 synthetic fixture 只能測試「測試工具本身」或明確標示的邊界；不得用它們讓 E0 gate 變成 PASS |
| 誠實的三種結果 | 每個測試只有 `PASS`、`FAIL`、`NOT_RUN` 三種狀態。Skeleton 階段的 stub 依 `07` §5.1：回傳 `kNotImplemented` 的函式由 `CPULP_REQUIRE_IMPLEMENTED` 轉成 exit 77；無回傳值的 stub 直接以 exit 77 結束 process。CTest 以 `SKIP_RETURN_CODE 77` 顯示為 *Not Run*。**NOT_RUN 永遠不等於 PASS** |
| 〔R1, F05〕沒有 silent PASS | (1) 沒有空本體 stub；(2) harness 統計實際執行的 `CPULP_CHECK` 次數，為 0 → FAIL；(3) `e0_gate.py` 把 NOT_RUN 計為未通過，且 `stub_count > 0` 的 variant 不能成為 formal candidate |
| Oracle 獨立 | 驗證某模組的 reference 由**非該模組 owner** 撰寫（FP64 reference：A；INT64 reference、參考量化器、容差工具：B）。owner 自己寫的測試可以用這些 oracle |
| 先 correctness 後效能 | 任何配置在 E0 通過前不得進入 pilot 或 formal（P §4.4） |
| 測試 build 與正式 build | 正確性測試必須在 `dev-debug`、`dev-asan` 與 `release-*`（正式候選 build）都通過；sanitizer binary 永遠不用於計時 |
| Deadlock 偵測 | Watchdog 只用來把「卡住」轉成 FAIL（逾時預設 60 秒，可調），不作為任何同步手段 |

## 2. 測試基礎設施（`tests/support/`，Starter 提供）

| 元件 | 用途 |
|---|---|
| `test_harness.hpp` | `CPULP_CHECK(cond)`、`CPULP_CHECK_OK(status)`、`CPULP_EXPECT_CODE(status, code)`、`CPULP_REQUIRE_IMPLEMENTED(status)`。〔R1.1, N04〕每個 E0 case 以 `CPULP_CASE("E0-U-Q-03") { ... }` 定義；執行檔以 `--case <ID>` 只執行指定 case（未知 ID → exit 2）。每次執行把一筆結構化結果寫到 `$CPULP_E0_RESULTS_DIR/<ID>.<variant>.json`：`{"id","variant","build_variant_id","binary_sha256","result":"PASS|FAIL|NOT_RUN","checks_executed","reason"}`。〔目前規則〕`CPULP_E0_RESULTS_DIR` 是 checkout 外的 `<artifacts-root>/e0-cases/<preset>/`；每筆紀錄另含 `schema_version`、`executable`、`source_rev`、`source_tree_sha256`、`started_utc`、`finished_utc`（errata C1、C3，已接受）。`checks_executed == 0` → FAIL。`main` 回傳 0／1／77（只有 NOT_RUN 時回傳 77） |
| `GuardedMatrix<T>` | 在 buffer 前後各放 4 KiB canary，padding（`ld > cols`）填 sentinel；測試結束檢查 canary 與 sentinel 未被改變，用來證明「沒有越界讀寫、沒碰 padding」 |
| `DeterministicRng` | SplitMix64 與 `04` §4 的映射；產生 fixture |
| `ProbeJob` | 一個 `JobKind::kTestProbe` 的 `RegionFn`。〔R1, F09〕它**不從 plan 推論**誰執行了 region，而是記錄**實際觀測**：對 region 內每個 element 在 `coverage` 陣列做 `atomic fetch_add(1)`；對每個 region 記錄 (a) 執行它的 `pthread_self()`、(b) 執行當下的 `sched_getcpu()`、(c) region 的 index（以 region 起點在 plan 中查表，只用於報告）。測試再把觀測值與「caller thread」、`map.cpu[r]`、以及 executor 的 worker handle（§5.1 測試 hook）比對。讓 executor 測試完全不依賴 kernel |
| `Watchdog` | 以獨立 thread 計時，逾時印出狀態後 `_exit(1)` |
| `ScopeTraceRecorder` | 只在 `CPULP_ENABLE_TRACE=ON` 的 build 啟用，記錄事件序列（§6） |

## 3. Unit Tests（label：`unit`）

### 3.1 Status 與 Matrix（模組 owner：B；status：Starter）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-STATUS-01 | 每個 `ErrorCode` 都有非空字串；`fail_stop` 在子行程中呼叫會 abort | 字串齊全；子行程以 SIGABRT 結束 |
| E0-U-MAT-01 | `required_extent`：一般值、`rows=1`、`ld=cols`、`ld>cols` | 等於 `(rows-1)*ld+cols` |
| E0-U-MAT-02 | 任一維度為 0 | `kInvalidShape` |
| E0-U-MAT-03 | `ld < cols` | `kInvalidStride` |
| E0-U-MAT-04 | 〔釐清〕兩個不同的 `size_t` 溢位條件，分開呼叫兩個函式：(a) `required_extent`：`(rows-1)*ld + cols` 溢位（例如 rows=2、cols=1、ld=`SIZE_MAX`）；(b) `Matrix::allocate`：extent 不溢位、但容量 `rows*ld` 溢位（64-bit 下 rows=2、cols=1、ld=2^63，extent = 2^63+1） | 兩者都回傳 `kSizeOverflow`；(b) 的 `*out` 保持不變。(b) 會抓出「`allocate` 只重用 extent 公式」的實作。位元組數 `rows*ld*sizeof(T)` 的溢位由 E0-U-MAT-10 測試 |
| E0-U-MAT-05 | view extent 超過 capacity | `kInsufficientCapacity` |
| E0-U-MAT-06 | `validate_gemm_*`：K 不一致、Y 形狀錯誤、輸出與輸入重疊（部分重疊、完全相同） | 前兩者 `kInvalidShape`，重疊 `kAliasing`；合法情況回傳正確 shape |
| E0-U-MAT-07 | `Matrix::allocate`：位址 64-byte 對齊；move 後原物件 empty；capacity = rows·ld | 全部成立 |
| E0-U-MAT-08 | `zero_logical` 在 padded view 上 | 邏輯元素全為 0；padding sentinel 與 canary 不變 |
| E0-U-MAT-09 | 〔R1, F04〕`validate_finite`：NaN、+Inf、−Inf 分別放在第一個、最後一個、中間元素；padding 放 NaN | 邏輯元素含非 finite → `kNonFiniteInput`；只有 padding 含 NaN → OK |
| E0-U-MAT-10 | 〔R1, F12〕`Matrix::allocate`：(a) `out` 已非空；(b) `rows*ld*sizeof(T)` 溢位；(c) 以 fault hook 模擬 `posix_memalign` 失敗。〔釐清〕(b) 的 fixture 必須讓 `rows*ld` 可以表示、只有乘上 `sizeof(T)` 才溢位，以便和 MAT-04 (b) 的 `rows*ld` 溢位區分，例如 `Matrix<float>`、rows=1、cols=1、ld=`SIZE_MAX/sizeof(float)+1`（64-bit 下為 2^62） | 依序 `kInvalidArgument`、`kSizeOverflow`、`kAllocationFailed`；三種情況 `*out` 都保持不變；沒有拋出例外。〔釐清〕(c) 需要 test-only fault hook（§5.1，經由 Core 層的 test-only bridge，分工見 `06` WP-B1），hook 只存在於 `CPULP_FAULT_INJECTION=ON` 的 build：dev-debug、dev-asan 必須執行 (a)–(c)；candidate（release，沒有 hook）只執行 (a)(b)，這就是該 variant 的完整要求。dev variants 在 hook 可用之前回報 NOT_RUN；(a)(b) 通過只算元件檢查，不算整個 ID PASS（`06` WP-B1） |

### 3.2 Partition（owner：B）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-PLAN-01 | **窮舉**：M、N ∈ [1, 17]，K ∈ {1, 3}，P ∈ [1, 9]，kind ∈ {M, N} | 每個 `(i,j)` 恰被一個 region 覆蓋；無空 region；`active_p` 符合規則 |
| E0-U-PLAN-02 | 餘數分配（例如 M=10、P=4 → 3,3,2,2） | 符合 `02` C2 規則；region 依 participant index 遞增 |
| E0-U-PLAN-03 | `requested_p > L`（例如 N=3、P=8） | `active_p = 3`，`requested_p = 8` 保留 |
| E0-U-PLAN-04 | M=1 的 kM plan | `active_p = 1`，唯一 region 為全部輸出（退化控制） |
| E0-U-PLAN-05 | kNone 且 P≠1；P=0；P > `kMaxParticipants` | `kInvalidArgument` |
| E0-U-PLAN-06 | `validate_plan` 對人工破壞的 plan（重疊、缺口、空 region、越界、active_p 錯誤） | 全部回傳 `kInvalidPlan` |
| E0-U-PLAN-07 | 主矩陣 shapes（M∈{1,8,128}，N∈{2048,8192}，P∈{2,4,8}） | 全部整除，各 region 大小相等（DERIVED：主配置無餘數） |

### 3.3 FP32 kernel（owner：B；oracle：A 的 FP64 reference、B 的容差工具）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-F32-01 | 小 shapes (1,13,17)、(7,13,11)、(5,9,19)（PL v0.3）與 (3,1,5)，全 region | 固定容差 **且** γ 界（`03` §2.2） |
| E0-U-F32-02 | 同上，以 padded ld 與 `GuardedMatrix` | 同上；canary 與 padding 不變 |
| E0-U-F32-03 | 只計算一個子 region（M 段、N 段、tail） | region 內正確；region 外輸出保持原值 |
| E0-U-F32-04 | 累加語意：輸出預先填非零值 $y^{(0)}$；測試在呼叫 kernel 前保存 $y^{(0)}$ 的副本。必須包含 K=1、$y^{(0)}=2^{20}$、x=`0.1f`、w=`0.2f` 這組（乘積小於 $y^{(0)}$ 的半個 ulp） | 〔釐清〕使用 `03` §2.2.1 的非零起始值 oracle：$r' = \mathrm{double}(y^{(0)}) + r$，$|y - r'| \le \gamma_{2K+2}(|y^{(0)}| + a) + 10^{-5}$；不用固定容差。上面那組在正確的無 FMA kernel 下得到 $y = 2^{20}$，會違反舊的 $\gamma_{2K}a$ 界，但符合新界。這證明測試檢查的是「從原值累加」，而不是錯把起始值當 0 |
| E0-U-F32-05 | 大 K：M=2、N=3、K=8192 | γ 界 |
| E0-U-F32-06 | Cancellation fixture（正負大值抵消） | 只用 γ 界 |
| E0-U-F32-07 | Finite：輸出全部 finite | 是 |
| E0-U-F32-08 | Bitwise parity 診斷：同一輸入以「整個 region」與「切成多個 region」計算 | 記錄 match／mismatch（mismatch 不判 FAIL，但必須在 E0 報告中列出並調查） |

### 3.4 INT8 kernel（owner：A；oracle：B 的 INT64 reference）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-I8-01 | 隨機 INT8（範圍 [−127, 127]）小 shapes 與 tails | 每個 acc 與 INT64 reference **完全相等** |
| E0-U-I8-02 | 全 ±127 極值、交錯正負 | 完全相等 |
| E0-U-I8-03 | Padded ld、子 region、累加語意。〔釐清〕累加語意的起始值 $acc^{(0)}$ 必須滿足 `03` §3.4 的前提 $|acc^{(0)}| + K\cdot127^2 \le$ `INT32_MAX`（以 int64 計算）；fixture 至少含一個非零、正負都有的 $acc^{(0)}$ | 每個 acc 等於 $acc^{(0)}$ + INT64 reference（以 int64 比對，完全相等）；region 外與 padding 不變。從 0 開始的 K 邊界仍由 E0-U-I8-04 負責 |
| E0-U-I8-04 | K 邊界：M=N=1、K=133144、全為 127（acc = 2,147,479,576） | 完全相等，無溢位 |
| E0-U-I8-05 | `validate_k_bound(133144)` 成功；`validate_k_bound(133145)` | 後者 `kRangeViolation` |
| E0-U-I8-06 | `validate_symmetric_int8` 遇到 −128 | `kRangeViolation` |

### 3.5 ComputeJob（owner：Starter／B／A／C 各自的 factory）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-JOB-01 | `make_fp32_job`、`make_i8_job`、`make_empty_job` 的 `fn`、`ctx`、`plan`、`kind` | 正確；同一 dtype 多次呼叫回傳**同一個** `fn` 指標 |
| E0-U-JOB-02 | `validate_job`：`fn` 或 `plan` 為空、plan 非法、kind 不是宣告的值、`kFp32`／`kI8`／`kTestProbe` 的 ctx 為 nullptr；以及正例：`kEmpty` 配 nullptr ctx、各 kind 配非空 ctx | 〔釐清〕依 `02` C3.1 的檢查範圍表回傳 `kInvalidArgument` 或 `kInvalidPlan`；正例回傳 OK。ctx 指向錯誤型別的情況**不在測試範圍**：`const void*` 在執行期無法辨識型別，這是 factory 與呼叫端的前提 |
| E0-U-JOB-03 | 以 serial loop（測試中逐一呼叫 `fn(ctx, regions[i])`）跑完整 plan | 結果等於單一 region 的結果（FP32 bitwise、INT8 exact） |

### 3.6 Quantization 與 dequantization（owner：A；oracle：B 的參考量化器）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-Q-01 | 全零 tensor | scale = 1.0f；q 全為 0 |
| E0-U-Q-02 | max\|x\| 位於第一個、最後一個、中間元素；以及負值為最大絕對值 | scale bitwise 等於 `max/127.0f` |
| E0-U-Q-03 | 含 NaN、+Inf、−Inf（分別放在不同位置，包括第一個元素） | `kNonFiniteInput`（證明掃描沒有默默忽略 NaN） |
| E0-U-Q-04 | 極小 subnormal 使 `max/127` 下溢為 0 | `kInvalidScale` |
| E0-U-Q-05 | Half-way：scale = 1（max = 127），x ∈ {0.5, 1.5, 2.5, −0.5, −1.5, −2.5} | q = {1, 2, 3, −1, −2, −3}（half away from zero） |
| E0-U-Q-06 | 量化結果範圍 | 全部 ∈ [−127, 127]，沒有 −128 |
| E0-U-Q-07 | 隨機 tensor（多種量級，含 1e-30 到 1e30） | `quantize_symmetric` 與參考量化器 **bitwise** 相同 |
| E0-U-Q-08 | Padded ld：padding 填入比真實值大很多的數與 NaN | scale 不受 padding 影響、不回報 NonFinite；padding 不被修改 |
| E0-U-Q-09 | `quantize_symmetric` 收到非 finite 或 ≤ 0 的 scale | `kInvalidScale` |
| E0-U-Q-10 | `combine_scales`：乘積下溢為 0、溢位為 Inf | `kInvalidScale` |
| E0-U-Q-11 | `prepare_w8a8_weights`：W 含 NaN；K 超過上界 | `kNonFiniteInput`；`kRangeViolation`。〔釐清〕`prepare_w8a8_weights` 由 WP-A3 實作，所以本 case 列在 WP-A3 的驗收，不是 WP-A1（ID 與 CTest 註冊不變） |
| E0-U-Q-12 | 決定性：同一輸入重複量化 100 次 | 每次 bitwise 相同 |
| E0-U-DQ-01 | `dequantize` 對隨機 acc 與 scale | 與 `float(acc) * scale_xw` 參考 bitwise 相同 |
| E0-U-DQ-02 | \|acc\| > 2^24 的值；〔釐清〕另含 finite scale 但輸出溢位的 fixture：acc = 16129、`scale_xw` = `0x1.040c2p+116`（等於 X=W=2^65 時的 scale 乘積） | 前者與參考 bitwise 相同（記錄轉換捨入，`03` §3.5）；後者回傳 `kNonFiniteOutput`。這證明「scale finite」不被當成「輸出 finite」 |
| E0-U-DQ-03 | Padded Y | padding 不被修改 |

### 3.7 Affinity（owner：C）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-AFF-01 | `parse_cpu_map`：合法、重複、負值、空字串 | 合法解析；其他回傳錯誤 |
| E0-U-AFF-02 | `validate_cpu_map`：重複 CPU、不在 allowed set、長度不足 | `kAffinityInvalidMap` |
| E0-U-AFF-03 | 在測試 thread 上 save → pin 到 allowed 中的第一個 CPU → 回讀 → restore → 回讀 | 回讀為單一 CPU；restore 後等於原 mask |
| E0-U-AFF-04 | Pin 到不在 allowed set 的 CPU | `kAffinitySetFailed` 或 `kAffinityInvalidMap`；thread mask 不變 |
| E0-U-AFF-05 | `format_cpu_set` 的輸出可再解析 | round-trip 相等 |
| E0-U-AFF-06 | 〔R1, F02〕`CallerPlacement`：acquire → 回讀為 `cpu[0]`；release → 回讀等於原 mask；重複 release 為 no-op；map 含非法 CPU 時 acquire 失敗且 mask 不變；由其他 thread 呼叫 release | 全部符合 `02` C4.1；最後一項回傳 `kWrongThread` |
| E0-U-AFF-07 | 〔R1.1, N01〕`CallerPlacement` 解構（death test，於子 process 執行）：(a) 未 acquired 時解構；(b) acquired 時由 owner 解構；(c) acquired 時由另一個 thread 解構 | (a) 無動作；(b) 自動 release 且回讀等於原 mask；(c) 子 process 以 SIGABRT 結束且 stderr 含 fail_stop 訊息 |

### 3.8 Benchmark 工具（owner：Starter；Python 部分以 `ctest -L config` 執行）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-U-CFG-01 | `expand_matrix.py --check` | E1 108、E2 30、E3 26、主矩陣 164（op 138、cp 26）、E2a 18；`04` §3.4 的四項結構檢查全部通過 |
| E0-U-CFG-02 | C++ `load_config_table` 讀取生成的 TSV | 列數與欄位值和 Python 一致 |
| E0-U-CFG-03 | `make_order.py` 用固定 seed 產生兩次 | 輸出 bitwise 相同；每個 block 每個 replicate 都是完整的 permutation |
| E0-U-RAW-01 | `RawWriter` 寫出的 CSV 由 `validate_raw.py` 讀取 | schema 通過 |
| E0-U-RAW-02 | 人為注入重複 row、identity collision、未知 enum | `validate_raw.py` 全部拒絕 |
| E0-U-RAW-03 | 帶有 invalid 與 not_run 的檔案 | 被保留並正確計數，不被丟棄 |
| E0-U-RAW-04 | 〔R1, F07〕`04` §5.6 每個 enum 值：C++ `to_csv`→`from_csv` round-trip；Python `validate_raw.py` 的允許值集合與 C++ 一致 | 全部一致；未知字串被拒絕 |
| E0-U-SHA-01 | 〔R1.1, N05〕`src/bench/sha256.cpp`：FIPS 180-4 標準測試向量；對 `cpulp_bench` 自身的 `/proc/self/exe` 雜湊結果等於 Python `hashlib.sha256` 與 `build_info.json` 的 `binaries` 值；在 clean build 與 incremental build（只改一個 `.cpp`）後各驗證一次 | 全部相等 |
| E0-U-STUB-01 | 〔R1.1, N03〕負面測試：在一份 fixture source tree（`tests/fixtures/stub_tree/`）中保留一個 `CPULP_STUB(...)`，且沒有任何測試呼叫它 | `check_stubs.py` 回報 `source_stub_count = 1`；以它作為 candidate 的 `e0_gate.py` 輸出 gate = FAIL；`run_campaign.py --mode formal` 拒絕啟動 |
| E0-U-STUB-02 | 〔R1.1, N03〕同上，但殘留的是 `CPULP_STATUS_STUB(...)` | 同上（Status 類 stub 也被計數並拒絕） |
| E0-U-STUB-03 | 〔R1.1, N03〕`src/` 中出現繞過巨集的 `ErrorCode::kNotImplemented` | `check_stubs.py` 以非零結束並指出檔案與行號 |
| E0-U-STUB-04 | 〔R1.1, N03〕以一個含「從未被呼叫的 stub 函式」的小型測試執行檔檢查 binary 掃描 | `binary_stub_markers ≥ 1`；`stub_count` 不為 0 |
| E0-U-GATE-01 | 〔R1.1, N04〕負面測試：合成的 CTest 結果中某個執行檔整體 PASS，但 registry 要求的其中一個 E0 ID **沒有** case 結果檔 | `e0_gate.py` 輸出 gate = FAIL，並列出缺少的 ID |
| E0-U-GATE-02 | 〔R1.1, N04〕同一 (ID, variant) 有兩筆結果；或結果檔的 ID 不在 registry 中 | gate = FAIL（duplicate／unknown） |
| E0-U-GATE-03 | 〔R1.1, N04〕非 TSAN-01 的必要 ID 為 NOT_RUN；或 `checks_executed = 0` 卻標 PASS | gate = FAIL |
| E0-U-GATE-04 | 〔R1.1, N04〕Registry 與本文件（`05`）的 E0 ID 集合不一致（缺少、多出或重複） | `e0_gate.py --check-registry` 以非零結束 |
| E0-U-GATE-05 | 〔R1.1, N04〕結果檔中的 `binary_sha256` 或 `build_variant_id` 與該 variant 的 `build_info.json` 不符；或兩個 variants 的 `source_tree_sha256` 不同 | gate = FAIL |

## 4. Integration Tests（label：`integration`）

每個測試對 **Direct、Spawn、Pool** 都要跑（Spawn／Pool 使用 P ∈ {1, 2, 3, 4, 8}，但不超過可用 CPUs；超過時該參數組標 NOT_RUN 並記原因）。

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-I-COVER-01 | ProbeJob，kind ∈ {M, N}，含不整除與 `requested_p > L` | 每個 element 的 coverage = 1；`ExecutionInfo.active_p` 正確 |
| E0-I-COVER-02 | Caller participation：觀測執行 region 0 的 thread | 必須是呼叫 `run()` 的 owner thread；其他 region 都不是 caller |
| E0-I-COVER-03 | 同步完成：在 `run()` 返回後立刻讀 coverage | 所有 active regions 已完成（不需要額外等待） |
| E0-I-COVER-04 | 〔R1, F09／F03〕**實際的 worker→region 對應**。對每個 r（1 ≤ r < active_p），以 ProbeJob 的**觀測值**檢查：(a) 執行 region r 的 thread 在當下 `sched_getcpu() == map.cpu[r]`；(b) 各 region 的執行 thread 兩兩不同；(c) Pool：該 thread 等於 executor 的 worker handle r（§5.1 hook），且在 100 次連續 job 中**始終相同**；(d) Pool 的 inactive workers（r ≥ active_p）的 job 存取計數為 0、沒有執行任何 region。分別以 active_p ∈ {1, 2, capacity−1, capacity} 執行；Pool 的兩種通知方式 (a)/(b)（`02` C4.2）以實際選用者為準 | 全部成立。只比對 plan index 不算通過（plan 由測試自己建立，無法證明 executor 的實際派工） |
| E0-I-M1-01 | M=1 的 kM plan 交給 Spawn／Pool（capacity 4） | `active_p = 1`；Spawn `threads_created = 0`；Pool 沒有 worker 執行任何 region、job 存取計數全為 0；輸出正確 |
| E0-I-AFF-01 | `placement.acquire` 與每個 executor `start()` 後 | caller 回讀 = `cpu[0]`；Pool 每個 worker 回讀 = `cpu[r]` |
| E0-I-AFF-02 | Spawn 每次 `run()` | 每個 worker 回讀 = `cpu[r]`；placement sidecar 記錄 |
| E0-I-AFF-03 | `stop()` 後 caller mask 仍為 `cpu[0]`；`placement.release()` 後 | release 後 caller mask 等於 acquire 前保存的原 mask（〔R1〕恢復責任在 `CallerPlacement`） |
| E0-I-AFF-04 | 失敗路徑（E0-S-FAULT 各情境）之後，依 `02` C4.2 的順序呼叫 `stop()` 與 `placement.release()` | caller mask 被恢復；若恢復失敗必須回報 `kAffinityRestoreFailed`，不得靜默 |
| E0-I-OPF32-01 | `linear_fp32`：小 shapes＋tails，所有 executor × {M, N} × P | γ 界（K≤64 時另加固定容差） |
| E0-I-OPF32-02 | Padded strides（X、W、Y 各自 padded） | 同上；padding、canary 不變 |
| E0-I-OPF32-03 | Bitwise parity 診斷：同一輸入在所有 executor／partition／P 之間 | 記錄；mismatch 列入報告並調查 |
| E0-I-OPF32-04 | 輸出預先填 NaN 再呼叫 | 結果正確（證明 wrapper 確實清零） |
| E0-I-OPF32-05 | 〔釐清〕錯誤分兩類（`02` C5 Errors）：(a) operator 自己能檢查的 metadata 錯誤：plan shape 與 views 不符、`executor.capacity() < plan.active_p`；(b) 只有 `executor.run()` 能偵測的錯誤：executor 尚未 `start()`、已 `stop()` | (a) 回傳對應錯誤碼；`y` 的邏輯元素、padding 與 canary 都 bitwise 不變。(b) operator 原樣回傳 executor 的錯誤碼（`kExecutorNotStarted`、`kExecutorStopped`）；**不**檢查 `y` 的內容（契約只保證 `y` 無效，因為 operator 已先清零），但 padding 與 canary 仍不變。之後用正常 start 的 executor 呼叫，結果正確 |
| E0-I-OPF32-06 | 〔R1, F04〕Runner 路徑：以含 NaN（以及另一次含 +Inf）的 X 或 W 啟動一個 FP32 process block（`--mode=e0`） | block 開始的 `validate_finite` 回報 `kNonFiniteInput`；該 block 所有配置的列為 `invalid`；**沒有任何 `timed` 或 `warmup` 列被產生**；process 以非零狀態結束 |
| E0-I-OPW8-01 | `linear_w8a8`：小 shapes＋tails，所有 executor × {M, N} × P | 輸出與參考管線 **bitwise** 相同；`scale_x` bitwise 相同（`03` §3.6） |
| E0-I-OPW8-02 | Padded strides | 同上；padding 不變 |
| E0-I-OPW8-03 | Compute scope：`prepare_compute_w8a8` + `run(i8_job)` | acc 與 INT64 reference 完全相等 |
| E0-I-OPW8-04 | Acc 預先填垃圾值再呼叫 operator | 結果仍 bitwise 正確（證明 wrapper 清零 acc） |
| E0-I-OPW8-05 | 〔R1, F06〕X 含 NaN（另一次為 ±Inf）。〔釐清〕另一次：X 與 W 都是 finite 的 $2^{65}$（M=N=K=1） | NaN／Inf：回傳 `kNonFiniteInput`，錯誤在 **scale scan** 階段產生：trace 中有 `scan_begin` 但沒有 `quantize_begin`；`xq` 與 `y` 的內容與呼叫前 bitwise 相同；`acc` 已被清零。$2^{65}$：`prepare_w8a8_weights` 與 scale 都成功，operator 回傳 `kNonFiniteOutput`（來自 dequantization，`03` §3.5），該呼叫不得回傳 OK |
| E0-I-SCOPE-01 | Trace build：operator scope，FP32 與 W8A8 分別檢查。〔釐清〕FP32 沒有量化與反量化步驟 | **FP32**：`timer_start < zero_begin < zero_end < dispatch < caller_region_begin < caller_region_end < completion < timer_end`，而且**沒有** `scan_*`、`quantize_*`、`dequant_*` 事件。**W8A8**：`timer_start < zero_begin < zero_end < scan_begin < scan_end < quantize_begin < quantize_end < dispatch < caller_region_begin < caller_region_end < completion < dequant_begin < dequant_end < timer_end`。兩個 dtype 都通過，本 ID 才 PASS；只做完 FP32 只算元件檢查。`timer_*` 事件由 runner（`src/bench/scopes.cpp`）埋點，目前**尚未**埋點，屬於 runner 的後續修正 |
| E0-I-SCOPE-02 | Trace build：compute scope | zero／quantize 事件在 `timer_start` 之前；`timer_start` 緊接 dispatch |
| E0-I-SCOPE-03 | Trace build：setup 之後的第一個 timed 呼叫 | Pool 不在 timed 呼叫中建立任何 thread（無 lazy create） |
| E0-I-SCOPE-04 | Trace build：`sequence_total_v1` 的 R=1 與 R=3 | 事件順序完全符合 `04` §2.6 的 Q1–Q10：`timer_start < affinity_save < alloc < weight_prep < plan < executor_start_end < 恰 R 次 operator < checksum < executor_stop_end < release < affinity_restore < timer_end`；`affinity_save` 只出現一次；沒有隱藏的 warmup |
| E0-I-REL-01 | **Release correctness（主矩陣）**：以 formal candidate binary（`cpulp_bench --mode=e0`）在 reference platform 上，對 164 個主配置各執行 `04` §2.3 的 setup、`validation_pre`、teardown（不分析時間） | 全部 `correctness=pass`；確認大 shapes 的記憶體配置可行；報告記錄該 binary 的 SHA-256 |
| E0-I-REL-02 | 〔R1, F13〕**Release correctness（E2a）**：同一 binary、同一平台，對 18 個 E2a cells 各執行 1 次完整 `sequence_total_v1` 序列（使用該 cell 自己的 R）＋ untimed replay | 每個 sequence 狀態為 valid；replay 通過 reference 比對；replay checksum == sequence checksum |

## 5. Stress Tests（label：`stress`；sanitizer 相關另有 `tsan` label）

| ID | 測試內容 | Pass 條件 |
|---|---|---|
| E0-S-REPEAT-01 | **同一個 Pool（capacity 8）連續 1,000 個 jobs**，每次交替：shape（含 tails）、dtype（ProbeJob／FP32／W8A8）、partition、active_p ∈ {1…8}、輸入內容（每次改變 X 的版本戳記）、輸出 buffer（在多組 buffer 間輪替） | 每次結果正確；沒有 stale output（讀到舊輸入）；沒有漏做或重做（ProbeJob coverage 恰為 1）；`generation` 嚴格遞增 |
| E0-S-REPEAT-02 | 同上，對 Spawn 跑 1,000 次 | 每次 `threads_created == threads_joined == active_p-1`；結果正確 |
| E0-S-UAR-01 | **No use-after-return**（`dev-asan`）：每次把 job args 與 plan 放在新的 heap 配置中，`run()` 返回後**立刻釋放**，重複 1,000 次 | ASan 沒有回報 heap-use-after-free；任何 worker 在 return 之後讀取 args 都會被抓到 |
| E0-S-FAULT-01 | Pool `start()`：在第 k 次 `pthread_create` 注入失敗（k = 1…capacity−1） | `start()` 回傳 `kThreadCreateFailed`；已建立的 k−1 個 threads 全部被喚醒並 join（存活 thread 計數歸零）；物件為 Stopped；caller mask **未被 start 改變**（仍為 `cpu[0]`），之後 `placement.release()` 成功恢復 |
| E0-S-FAULT-02 | Pool `start()`：第 r 個 worker 的 pin 注入失敗 | 回傳 `kAffinitySetFailed`；其餘同上 |
| E0-S-FAULT-03 | Spawn `run()`：第 k 次建立失敗、第 r 個 worker pin 失敗 | 回傳對應錯誤；所有已建 threads 被 join；caller 不執行 region 0；executor 仍可接受下一次 `run()` |
| E0-S-FAULT-04 | Caller restore 注入失敗 | `placement.release()` 回傳 `kAffinityRestoreFailed`；benchmark 層級把該 session 標為無效並結束 process（後續配置不得承接錯誤的 placement） |
| E0-S-FAULT-05 | 真實（非注入）的 affinity 失敗：CPU map 含不在原 allowed set 的 CPU | `placement.acquire()` 失敗（`kAffinityInvalidMap`），caller mask 不變，沒有建立任何 thread |
| E0-S-FAULT-06 | 〔R1, F06〕W8A8 operator 在 **scale scan** 偵測到 NaN 而失敗之後，executor 的狀態 | executor 仍為 Ready（`run` 根本沒被呼叫）；下一次以正常輸入呼叫，結果 bitwise 正確 |
| E0-S-SHUT-01 | 重複 start／stop 100 次。〔釐清〕指 100 個**新的** executor 物件，各自 `make_executor` → `start(placement)` → `stop()` → 銷毀；不是讓同一個已 stop 的物件重新 `start()`（`02` C4.2 狀態機沒有 Stopped → Ready）。重複 `stop()` 由 SHUT-02 測試 | 沒有 thread 或記憶體洩漏（ASan／存活 thread 計數） |
| E0-S-SHUT-02 | `stop()` 呼叫兩次 | 第二次為成功 no-op |
| E0-S-SHUT-03 | `stop()` 之後 `run()`；`start()` 之前 `run()`。〔釐清〕另加：`start()` 之前由**非** placement owner 的 thread 呼叫 `run()`；`start()` 失敗後呼叫 `run()`；在 Created 與 `start()` 失敗後各呼叫一次 `stop()`，再呼叫 `run()` | `kExecutorStopped`；`kExecutorNotStarted`；非 owner 在 `start()` 之前也得到 `kExecutorNotStarted`（此時還沒有 owner，`02` C4.2）；`start()` 失敗後得到 `kExecutorStopped`；沒有 owner 時 `stop()` 回傳 OK 且不改變狀態，所以之後的 `run()` 仍分別得到 `kExecutorNotStarted`、`kExecutorStopped` |
| E0-S-SHUT-04 | Pool 只用過 `active_p = 1`（workers 從未收到工作）就 `stop()` | 所有 workers 被喚醒並 join，不 hang |
| E0-S-SHUT-05 | 〔R1.1, N01〕Death test：Pool 在 **Ready** 狀態（未呼叫 `stop()`）被解構；分別由 owner thread 與非 owner thread 解構 | 子 process 以 SIGABRT 結束，stderr 含 `executor destroyed while Ready`；沒有呼叫 pure virtual（不出現 "pure virtual method called"） |
| E0-S-SHUT-06 | 〔R1.1, N01〕在 Stopped、Created、`start()` 失敗後三種狀態下解構三種 executor，其中 Stopped 的 Pool 由非 owner thread 解構 | 正常結束；ASan 無洩漏；存活 worker 計數為 0 |
| E0-S-SHUT-07 | 〔R1.1, N01〕錯誤 cleanup 路徑：以 fault injection 讓 `run_config` 在 setup S4、validation、timed 呼叫中途各失敗一次 | 每次都依 T1→T3 先 `stop()` 再釋放資源再 `placement.release()`；沒有 fail_stop；trace 中 `executor_stop_end` 早於任何借用 buffer 的釋放 |
| E0-S-BUSY-01 | 〔R1, F08〕重入：ProbeJob 的 region 0（由 owner thread 執行）內再次呼叫同一 executor 的 `run()` | 內層回傳 `kBusy`；外層 `run()` 照常完成且 coverage 正確 |
| E0-S-BUSY-02 | 〔R1, F08〕`start()` 成功之後，非 owner thread 呼叫 `run()`、`stop()`：分別在 executor 閒置時與另一個 `run()` 進行中時 | 兩種情況都回傳 `kWrongThread`（優先於 `kBusy`，`02` C4.2 前置檢查表）；executor 狀態與進行中的 job 不受影響 |
| E0-S-TSAN-01 | `dev-tsan`：tiny jobs 的 REPEAT-01、SHUT-01、FAULT-01、COVER-04 | TSan 無 data race 報告。若 TSan 在該環境無法執行（見 `08` R-05），標 **NOT_RUN** 並記錄原因，不得標 PASS；是否能以 waiver 通過 gate 依 §7.3 |

### 5.1 Fault injection 介面（owner：C，只在 `CPULP_FAULT_INJECTION=ON` 的測試 build 編入）

```cpp
// src/runtime/fault_injection.hpp — 內部，不在 public API
namespace cpulp::testing {
struct FaultPlan {
  int fail_thread_create_at = -1;   // 第 k 次 pthread_create 回傳 EAGAIN（-1 表示不注入）
  int fail_worker_pin_at = -1;      // 第 r 個 worker 的 pin 失敗
  bool fail_caller_restore = false;
  bool fail_aligned_alloc = false;  // 〔R1〕Matrix::allocate 的 posix_memalign 失敗（E0-U-MAT-10；經 Core 層 test-only bridge，06 WP-B1）
};
void set_fault_plan(const FaultPlan& plan) noexcept;
void clear_fault_plan() noexcept;
std::size_t live_worker_threads() noexcept;   // 目前仍存活的 executor-created threads

// 〔R1, F03／F09〕觀測 hooks（只在測試 build 存在，供 E0-I-COVER-04）
pthread_t worker_thread_handle(const Executor& executor, std::size_t r) noexcept; // Pool：worker r 的 handle
std::size_t worker_job_access_count(const Executor& executor, std::size_t r) noexcept;
void reset_worker_job_access_counts(const Executor& executor) noexcept;
}  // namespace cpulp::testing
```

正式 build 不含此介面；`build_info.json` 必須記錄 `fault_injection: false`，`run_campaign.py` 檢查後才允許 formal。

`worker_job_access_count(r)` 的定義：worker r 在一次 `run()` 中讀取 `job.ctx` 或 `job.plan` 指標的次數，由 executor 在讀取這兩個欄位的唯一位置（C 實作的 accessor）累加。Inactive worker 必須為 0。這是 executor 的自我回報，所以 E0-I-COVER-04 另以 (a)–(c) 的獨立觀測（CPU、thread identity）交叉驗證。

## 6. Scope Tracing（`CPULP_ENABLE_TRACE=ON` 的 build）

- Starter 提供巨集 `CPULP_TRACE(event)`；未啟用時展開為空。
- 事件：`timer_start`、`timer_end`、`zero_begin/end`、`scan_begin/end`、`quantize_begin/end`、`dispatch`、`caller_region_begin/end`、`completion`、`dequant_begin/end`、`affinity_save`、`affinity_restore`、`alloc`、`weight_prep`、`plan`、`release`、`executor_start_begin/end`、`executor_stop_begin/end`、`checksum`、`thread_create`。
- 埋點責任：timer、checksum、alloc、plan、release（Starter）；zero、scan、quantize、dequant、weight_prep（A）；dispatch、caller region、completion、thread create、start／stop、`CallerPlacement` 的 affinity_save／restore（C）。
- Trace build 與正式 build 是不同 binary。因此 E0 另外要求 formal candidate binary 本身通過 E0-I-REL-01／02（§7）。

## 7. E0 Gate〔R1, F01／F13 改寫〕

E0 的證據來自**同一份 source 的多個 build variants**，但正式量測只用**其中一個 release binary**。因此 gate 以「E0 evidence group」為單位，並明確綁定 formal candidate 的 SHA-256（identity 定義見 `07` §5）。

### 7.1 Evidence group 必須包含的 variants

所有 variants 的 `source_rev` 與〔R1.1〕`source_tree_sha256` 必須相同，且 `dirty = false`。每個 E0 ID 實際要在哪些 variants 執行，以 §7.4 registry 的 `required_variants` 為準；下表是各 variant 的最低要求。Python／工具類 cases（CFG、RAW、STUB、GATE、SHA）至少在 `dev-debug` 執行。

| Variant（preset） | 必須 PASS 的 tests | 在哪裡跑 |
|---|---|---|
| `dev-debug` | unit、integration、stress | 任一開發機 |
| `dev-asan`（ASan + UBSan） | unit、integration、stress（含 E0-S-UAR-01） | 任一開發機 |
| `dev-tsan` | tsan（若無法執行，見 §7.3） | 任一開發機 |
| `trace` | E0-I-SCOPE-01～04 | 任一開發機 |
| formal candidate（`release-portable` 或 `release-avx2`，依 DF-03） | unit、integration、**E0-I-REL-01、E0-I-REL-02**（由 candidate 的 `cpulp_bench` 本身執行） | **reference platform** |

說明：dev／sanitizer／trace variants 證明「這份 source 的行為正確」；只有 candidate variant 證明「這個將用於量測的 binary 在這個平台上正確」。兩者缺一不可。

### 7.2 E0 報告（`scripts/e0_gate.py --out <artifacts-root>/e0/<e0_group_id>/e0_report.json`；〔R1.1〕之後由組長匯入 `results/e0/<e0_group_id>/`）

```json
{
  "schema_version": "e0_report_v2",
  "e0_group_id": "e0-<source_rev 12>-<date>-<n>",
  "source_rev": "<40-char sha>", "dirty": false, "source_tree_sha256": "...",
  "variants": [
    { "preset": "dev-asan", "build_variant_id": "bv-...", "platform_id": "dev-...",
      "test_binaries": { "tests/stress/pool_repeat_test": "<sha256>" },
      "counts": { "pass": 0, "fail": 0, "not_run": 0 } }
  ],
  "candidate": { "preset": "release-avx2", "build_variant_id": "bv-...",
                 "binary_sha256": "<cpulp_bench sha256>", "platform_id": "...",
                 "stub_count": 0, "fault_injection": false, "trace": false },
  "tests": [ { "id": "E0-U-Q-03", "preset": "dev-asan", "result": "PASS|FAIL|NOT_RUN", "reason": "" } ],
  "waivers": [ { "test_id": "E0-S-TSAN-01", "status": "NOT_RUN_WAIVED", "reason": "...",
                 "alternative_evidence": ["E0-S-UAR-01@dev-asan", "E0-S-REPEAT-01@dev-asan"],
                 "approved_by": "A", "date": "..." } ],
  "fp32_bitwise_parity": { "match": 0, "mismatch": 0, "mismatch_cases": [] },
  "gate": "PASS|PASS_WITH_WAIVERS|FAIL"
}
```

### 7.3 Gate 規則

1. 所有 variants 同一 `source_rev`、`dirty = false`，且〔R1.1〕`source_tree_sha256` 完全相同並等於 gate 執行當下的重算值；candidate 的 `stub_count = 0`（source 與 binary 兩項，`07` §5）、`fault_injection = false`、`trace = false`。否則 FAIL。
2. 〔R1.1, N04〕依 §7.4 的 registry 逐一核對：每個 (E0 ID, 必跑 variant) 都恰好有一筆 case 結果，且為 PASS → `PASS`。CTest 執行檔層級的 PASS 不能代替 case 層級的結果。
3. 任何 FAIL → `FAIL`。
4. 必須的 test 為 NOT_RUN → `FAIL`，**唯一例外**：E0-S-TSAN-01 因環境限制（`08` R-05）無法執行，且同時滿足：
   - 已嘗試 `07` 記錄的不改系統設定的方法（例如 `setarch -R`）並保存失敗訊息；
   - `waivers` 中列出原因、替代證據（E0-S-UAR-01 與 E0-S-REPEAT-01 在 `dev-asan` PASS）、核准者（組長）與日期；
   - 其餘所有 tests 都 PASS。
   此時 gate 為 **`PASS_WITH_WAIVERS`**（不是 `PASS`），formal 允許進行，但 final report 的限制段落必須揭露。
5. **目前狀態**：TSan 是否能在選定平台執行為 **UNKNOWN**（尚未嘗試）；目前沒有任何 waiver，也沒有任何 gate 結果。
6. Formal runner 只接受 `binary_sha256 == candidate.binary_sha256` 的 binary（`04` §1.1）。重新 build 產生不同 binary → 需要新的 candidate 與新的 E0-I-REL-01／02。
7. 未通過的配置不進入效能分析（P §4.4）。

### 7.4 E0 Case Registry〔R1.1, N04〕

`tests/e0_registry.tsv` 是本文件 E0 清單的**機器可讀版本**（凍結時由本文件轉寫；之後兩者必須一致，由 E0-U-GATE-04 檢查）。每列一個 E0 ID：

| 欄位 | 說明 |
|---|---|
| `id` | E0 ID，全域唯一 |
| `executable` | 實作該 case 的測試執行檔（相對於 `build/<preset>/bin/tests/`），或 Python 腳本 |
| `case_selector` | 傳給執行檔的 `--case` 值（通常等於 `id`） |
| `label` | `unit`／`integration`／`stress`／`tsan`／`config` |
| `required_variants` | 必須執行並 PASS 的 presets，例如 `dev-debug;dev-asan;candidate`（`candidate` 代表 formal candidate variant） |
| `waivable` | 只有 `E0-S-TSAN-01` 為 `tsan_only`，其他一律 `no` |
| `owner` | 撰寫該 case 的成員 |

運作方式：

1. `tests/CMakeLists.txt` 依 registry 為每個 ID 註冊一個 CTest test（`07` §1），所以每個 ID 都是**一次獨立執行**。
2. 每次執行寫出一筆 case 結果檔（§2 `test_harness.hpp`）。
3. `e0_gate.py` 只以 case 結果檔判斷，不以 CTest 的 exit code 或「執行檔整體 PASS」判斷；它拒絕：缺少的 (ID, variant)、重複的結果、registry 以外的 ID、`checks_executed = 0`、不允許的 NOT_RUN、身分（`binary_sha256`、`build_variant_id`、`source_tree_sha256`）不符的結果。〔目前規則〕也拒絕 `source_rev` 與 group 不符，或 `executable` 與 registry 不符的紀錄（errata C3，已接受）。對應負面測試為 E0-U-GATE-01～05。
4. Registry 本身的 owner 為組長；各成員以 patch 新增自己負責的列（每列一行，衝突容易處理）。

## 8. E0 不能證明的事

- 不能證明沒有 data race（TSan 也只是動態偵測）；不能證明在所有平台都正確。
- 不能證明效能量測沒有擾動。
- Reference 通過不等於模型精度；量化誤差指標只描述合成輸入（`03` §4）。
