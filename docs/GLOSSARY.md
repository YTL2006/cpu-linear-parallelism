# Glossary — 術語與代號

依「先查核心術語，再查代號」排列。代號（RQ、E0–E3、WP、D-xx）會在測試、資料與報告中引用，所以保留原樣；
歷史版本與審查代號只為了讀懂 `docs/decisions/` 與契約中的註記。

## 1. 核心術語

| 術語 | 意義 | 在哪裡 |
|---|---|---|
| `MatrixView<T>` | 借用（borrowed）的 row-major 矩陣視圖：`data`、`rows`、`cols`、`ld` | `include/cpulp/matrix.hpp` |
| `Matrix<T>` | 擁有（owning）64-byte 對齊 buffer 的物件，只能 move | 同上 |
| `ld`（leading dimension） | 相鄰兩列起點之間的元素數；可大於 `cols`（padded） | 同上 |
| `Shape` | `{m, k, n}`；$X$：M×K、$W$：K×N、$Y$：M×N | 同上 |
| `Region` | 一個 participant 負責的輸出區塊（half-open），K 永遠完整 | `include/cpulp/partition.hpp` |
| `PartitionPlan` | 所有 Region 的固定陣列＋`kind`（none／M／N）＋`requested_p`／`active_p`；Region 0 給 caller | 同上 |
| P、`requested_p`、`active_p` | P = caller ＋ (P−1) workers；`active_p` 是實際參與人數（M 分工取 min(P, M)） | 同上 |
| `ComputeJob`、`RegionFn` | 「函式指標＋借用 context＋plan」；三種 Executor 呼叫同一個 `RegionFn` | `include/cpulp/compute_job.hpp` |
| Region kernel | `fp32_region_accumulate`／`i8_region_accumulate`：對一個 Region 做 ikj 累加的 `noexcept` 函式 | `kernel_fp32.hpp`、`kernel_i8.hpp` |
| Executor | 同步執行 `ComputeJob` 的抽象介面：`start / run / stop` | `include/cpulp/executor.hpp` |
| Direct | P=1，caller 自己做全部 | 同上 |
| Spawn/Join | 每次 `run()` 建立、pin、join workers | 同上 |
| Persistent Pool（Thread Pool） | setup 時建立 workers，之後以 mutex＋condition variable blocking wait 等工作 | 同上 |
| `CallerPlacement` | 保存 caller 原 CPU mask、把 caller pin 到 `cpu[0]`、結束時恢復 | `include/cpulp/affinity.hpp` |
| CPU map | `cpu[0]` 給 caller、`cpu[r]` 給 worker r 的 CPU 編號清單（例：`0,2,4,6`） | 同上 |
| owner thread | 契約用語：取得 `CallerPlacement`、並成功呼叫 `start(placement)` 的那個 thread；executor 在 `start()` 成功時記錄它，之後只有它能呼叫 `run`／`stop`（技術語意，非人員角色；`start()` 之前的行為見 API.md C4.2） | API.md C4.2 |
| Operator | `linear_fp32`／`linear_w8a8`：清零、（量化）、`run`、（反量化）串成一次完整呼叫 | `include/cpulp/linear_operator.hpp` |
| W8A8 | Weight 8-bit、Activation 8-bit：symmetric per-tensor INT8 量化，INT32 累加，輸出 FP32 | NUMERICAL.md §3 |
| Prepared weights | 事先量化好的 `wq` 與 `scale_w`（setup，不在 operator timer 內） | `linear_operator.hpp` |
| Reference／Oracle | 獨立實作的正確答案：FP64 GEMM（A 寫）、INT64 GEMM 與參考量化器（B 寫） | `tests/reference/` |
| Timing scope | 定義 timer 起訖點的版本化名稱，例如 `operator_preallocated_v1` | BENCHMARK.md §2 |
| Starter（WP-0） | 共用基礎設施：宣告、build、測試框架、runner、scripts；不含任何研究核心演算法 | WORK_PACKAGES.md §3 |
| Stub | 尚未實作的函式：`CPULP_STATUS_STUB` 回傳 `kNotImplemented`；`CPULP_STUB` 以 exit 77 結束 | `include/cpulp/status.hpp` |
| NOT_RUN | 測試無法執行（exit 77；CTest 顯示 Skipped／Not Run）；**永遠不是 PASS** | GETTING_STARTED.md §3 |
| FIXTURE PASS | gate／stub 檢查工具在合成 fixture 上的負面測試通過；不代表 genuine E0 或 formal PASS | `tests/fixtures/` |
| E0 evidence group | 同一份 source 的多個 build presets 的 E0 結果；指定一個 formal candidate binary | E0_TESTS.md §7 |
| Artifacts root | 所有執行期輸出的目錄，必須在 checkout 之外（`CPULP_ARTIFACTS_ROOT`） | BUILD_AND_WORKFLOW.md §5.2 |
| `source_tree_sha256`、`build_variant_id`、`binary_sha256` | 三層 build identity：哪份程式碼、怎麼編、實際哪個檔案 | BUILD_AND_WORKFLOW.md §5 |
| CCR（Contract Change Request） | 修改 public header 或契約的提案流程 | CONTRIBUTING.md |
| Module Responsibility Matrix | `docs/MODULE_RESPONSIBILITIES.tsv`：每個路徑的主要實作者（`implementer`）、reviewer 與 WP | CONTRIBUTING.md |

## 2. 研究問題與實驗

| 代號 | 全名 | 用途 |
|---|---|---|
| RQ1 | 形狀相依的分工效益（Shape-Dependent Parallelization Profitability） | M／N 分工的 scaling 與 shape 的關係（B） |
| RQ2 | Worker lifecycle 與 setup 攤提（Worker Lifecycle and Setup Amortization） | Pool vs Spawn vs Direct；有限次呼叫（C） |
| RQ3 | 從 compute 到 operator 的收益轉移（Compute-to-Operator Benefit Transfer） | 固定成本如何稀釋加速；FP32 vs W8A8（A） |
| E0 | 正確性與整合 gate | 所有效能資料的前提；119 個 E0 IDs |
| E1 | Shape 與分工實驗 | RQ1；108 配置 |
| E2 | Worker lifecycle 實驗 | RQ2；新增 30 個 Spawn 配置 |
| E2a | 有限次呼叫的成本攤提實驗 | RQ2；18 cells，`sequence_total_v1`，R ∈ {1, 16, 256} |
| E3 | Compute 到 operator 的收益轉移實驗 | RQ3；新增 26 個 compute scope 配置 |
| q-like／up-like／down-like | (K, N) = (2048, 2048)／(2048, 8192)／(8192, 2048) | 三種 shape family |
| E0 ID（例 `E0-U-MAT-01`） | `U`＝unit、`I`＝integration、`S`＝stress；中段是模組 | `tests/e0_registry.tsv`、E0_TESTS.md |

## 3. 工作包

| 代號 | 全名 | 主要實作者 |
|---|---|---|
| WP-0 | 共用基礎設施（Starter Skeleton） | A |
| WP-A1 | W8A8 Quantization | A |
| WP-A2 | INT8 Region Kernel | A |
| WP-A3 | Operator 整合 | A |
| WP-A4 | FP64 Reference（給 B 的 oracle） | A |
| WP-A5 | RQ3／E3 分析 | A |
| WP-B1 | Matrix and Views | B |
| WP-B2 | Partition Planner | B |
| WP-B3 | FP32 Region Kernel | B |
| WP-B4 | 獨立 Oracles：INT64 GEMM、參考量化器、容差工具（給 A 的 oracle） | B |
| WP-B5 | 分析核心＋RQ1 | B |
| WP-C1 | Affinity＋CallerPlacement | C |
| WP-C2a | Executor 基底＋Direct＋Empty Job | C |
| WP-C2b | Spawn/Join Executor（代號保留；C 審查） | A |
| WP-C3 | Persistent Blocking Pool | C |
| WP-C4 | Runtime 壓力與失敗注入測試 | C |
| WP-C5 | E2a Sequence Driver＋RQ2 | C |

WP 代號是工作內容的歷史編號，**不是**永久的人員指派；目前的主要實作者以 [MODULE_RESPONSIBILITIES.tsv](MODULE_RESPONSIBILITIES.tsv) 為準（例：WP-C2b 原屬 C，2026-11-14 起由 A 實作）。
詳細條件：[process/WORK_PACKAGES.md](process/WORK_PACKAGES.md)；各人的作業說明：[team/README.md](team/README.md)。

## 4. 規劃文件編號（契約內文使用）

契約與 process 文件內常寫「見 `02` C4.2」「`05` §7.4」，數字是設計階段的規劃文件編號：

| 編號 | 現在的位置 |
|---|---|
| `00` | [decisions/ARCHITECTURE_DECISIONS.md](decisions/ARCHITECTURE_DECISIONS.md)（設計階段架構總覽與 AD-01～AD-21；目前架構見 [ARCHITECTURE.md](ARCHITECTURE.md)） |
| `01` | [process/REPOSITORY.md](process/REPOSITORY.md) |
| `02` | [contracts/API.md](contracts/API.md) |
| `03` | [contracts/NUMERICAL.md](contracts/NUMERICAL.md) |
| `04` | [contracts/BENCHMARK.md](contracts/BENCHMARK.md) |
| `05` | [contracts/E0_TESTS.md](contracts/E0_TESTS.md) |
| `06` | [process/WORK_PACKAGES.md](process/WORK_PACKAGES.md) |
| `07` | [process/BUILD_AND_WORKFLOW.md](process/BUILD_AND_WORKFLOW.md) |
| `08` | [decisions/DECISIONS.md](decisions/DECISIONS.md)（§1–§4）、[decisions/RISKS.md](decisions/RISKS.md)（§5） |
| `09` | [process/ROADMAP.md](process/ROADMAP.md) |
| P | 課程 Proposal（不在 repo 內）；「P §4.3」指 Proposal 第 4.3 節 |
| LR、PL | 文獻回顧與 proposal 撰寫期規劃文件（不在 repo 內） |

## 5. 決策與風險代號

| 代號 | 意義 | 位置 |
|---|---|---|
| F-01～F-20 | Proposal 已固定、不得改動的研究條件 | DECISIONS.md §1 |
| D-01～D-46 | 實作前需決定的設計選項（D-22 已退役） | DECISIONS.md §2 |
| DF-01～DF-10 | 等平台或實作時再決定的項目（例：DF-05 Pool 同步設計） | DECISIONS.md §3 |
| C-01～C-12 | 來源文件之間的差異與處理方式 | DECISIONS.md §4 |
| R-01～R-16 | 風險 | RISKS.md |
| AD-01～AD-21 | 設計階段的架構決策 | decisions/ARCHITECTURE_DECISIONS.md |

## 6. 歷史版本與審查代號

這些代號出現在契約的〔R1〕〔R1.1, N01〕之類註記、`docs/decisions/` 與舊的審查紀錄中。日常開發不需要記。

| 代號 | 意義 |
|---|---|
| M0-A | 契約設計階段（規劃文件 `00`–`09`） |
| r0、R1、R1.1 | 設計稿的初版與兩輪修訂；契約中的〔R1〕〔R1.1〕標示修訂處 |
| F01～F14（M0-A R1） | 設計稿第一輪審查意見（例：F02 把 caller affinity 從 Executor 拆出成 `CallerPlacement`） |
| N01～N08（R1.1） | 設計稿第二輪審查意見（例：N01 解構政策、N02 artifacts root、N04 E0 registry） |
| M1 | 第一個實作里程碑：可編譯、可測試的 Starter skeleton（WP-0） |
| C1～C3（M1 errata） | Starter 實作時對契約的三項釐清：E0 結果寫在 checkout 外、stub 計數範圍、case record 帶 source identity。狀態見 [decisions/M1_CONTRACT_ERRATA.md](decisions/M1_CONTRACT_ERRATA.md) |
| M1-R1，以及其中的 F01 起編號與 N01 | Starter 的基礎設施修正（例：單一 formal 授權、平台綁定、`.gitignore` 誤忽略 `src/core/`）。**與 M0-A 的 F 編號不同組** |
| M1-R2、L1～L6 | Starter 的精簡化審查；實作了 L1、L3 與 L4 的 order 部分 |
| R2-E1～R2-E4 | M1-R2 對應的契約 errata（formal 權責、每個 session 的輕量檢查、`source_rev` 視為 provenance、每個 campaign 凍結 order）。狀態見 [decisions/M1_CONTRACT_ERRATA.md](decisions/M1_CONTRACT_ERRATA.md) |
| M1-R2P1 | 開發版 Starter 的最後一次修補（formal import 需完整、有效的 sessions）；目前 `main` 的基線 |
| `cpulp_api_v0.1` | 目前 public API 的版本字串；正式凍結（`contract-v1.0`）時才改為 v1.0 |
