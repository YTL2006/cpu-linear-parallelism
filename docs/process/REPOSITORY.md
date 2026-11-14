# Repository — 目錄責任、資料管理與 traceability（規劃編號 `01`）

本文件定義 `cpu-linear-parallelism` repository 的目錄結構、各目錄責任、哪些內容進 Git，以及從圖表追溯回原始碼的方法。
檔案層級的主要實作者與 reviewer 以 `docs/MODULE_RESPONSIBILITIES.tsv` 為準（`06` §7）。

**§1 的目錄樹寫於設計階段；與目前 repo 的差異**：

- 已存在但樹中未列出：`src/core/compute_job.cpp`、`trace.*`、`stub_hook.hpp`；`src/bench/` 的 `artifacts`、`block_plan`、`csv_enums`、`json_util`、`types`、`validation`；`tests/support/py_cases.py`、`infra_cases.py`；`scripts/formal_preflight.py`；`CONTRIBUTING.md`、`docs/README.md`、`docs/GETTING_STARTED.md`、`docs/EXPERIMENTS.md`、`docs/GLOSSARY.md`、`docs/decisions/README.md`、`docs/decisions/M1_CONTRACT_ERRATA.md`、`docs/decisions/TRANSCRIPTION_SHA256.tsv`。
- 尚未建立：`docs/decisions/adr/`、`docs/decisions/ccr/`、`docs/platform/`、`analysis/` 的子目錄與 `requirements.txt`、`results/` 的子目錄、`docs/process/pool_sync_note.md`（WP-C3 交付）。
- 已改變：`configs/generated/order_<campaign>.tsv` 不再進 source tree，改存於各 campaign 目錄（R2-E4）；`docs/ARCHITECTURE.md` 改寫為目前架構，原 `00` 逐字移至 `docs/decisions/ARCHITECTURE_DECISIONS.md`；責任表為 `docs/MODULE_RESPONSIBILITIES.tsv`（原 `docs/OWNERSHIP.tsv`）。

文中 `00`–`09` 是規劃文件編號，對照見 `docs/GLOSSARY.md` §4。

---

## 1. 目錄樹（提議）

```
cpu-linear-parallelism/
├── CMakeLists.txt                 # 頂層 build；只 add_subdirectory 與全域選項
├── CMakePresets.json              # dev-debug / dev-asan / dev-tsan / trace / release-portable / release-avx2
├── README.md                      # 專題簡介 + Quickstart（草稿見 07 §6）
├── .gitignore                     # 內容見 07 §7
├── cmake/                         # 編譯旗標、sanitizer、build_info 產生
│   ├── CpulpFlags.cmake
│   └── BuildInfo.cmake
├── include/cpulp/                 # ★ Public API（契約見 02）
│   ├── version.hpp                #   契約版本字串
│   ├── status.hpp                 #   ErrorCode / Status / fail_stop
│   ├── matrix.hpp                 #   MatrixView / Matrix / Shape / 驗證
│   ├── partition.hpp              #   Region / PartitionPlan / make_plan
│   ├── compute_job.hpp            #   RegionFn / ComputeJob / typed args
│   ├── kernel_fp32.hpp            #   FP32 region kernel
│   ├── kernel_i8.hpp              #   INT8×INT8→INT32 region kernel
│   ├── quantization.hpp           #   scale / quantize / dequantize / 驗證
│   ├── affinity.hpp               #   CpuSet / CpuMap / pin / restore
│   ├── executor.hpp               #   Executor / Direct / Spawn / Pool 工廠
│   └── linear_operator.hpp        #   FP32 / W8A8 operator、prepared weights、workspace
├── src/
│   ├── core/                      # status.cpp, matrix.cpp, partition.cpp
│   ├── kernels/                   # fp32_region.cpp, i8_region.cpp（各自含 job factory）
│   ├── quant/                     # quantization.cpp
│   ├── runtime/                   # affinity_linux.cpp（含 CallerPlacement）, executor.cpp（基底與 make_executor）,
│   │                              # worker_start.cpp（Spawn/Pool 共用的 worker 啟動 helper）,
│   │                              # direct.cpp, spawn.cpp, pool.cpp, empty_job.cpp,
│   │                              # fault_injection.hpp/.cpp（只在測試 build 啟用）
│   ├── operator/                  # linear_operator.cpp
│   └── bench/                     # ★ Starter：runner 主程式與內部 headers（不是 public API）
│       ├── main.cpp               #   CLI：--mode, --plan, --session ...
│       ├── config_table.hpp/.cpp  #   讀 configs/generated/*.tsv
│       ├── inputs.hpp/.cpp        #   決定性輸入產生、hash
│       ├── timing.hpp/.cpp        #   steady_clock 包裝、trace hook
│       ├── scopes.hpp/.cpp        #   各 timing scope 的執行流程
│       ├── raw_writer.hpp/.cpp    #   raw_v1 CSV
│       ├── manifest.hpp/.cpp      #   session manifest JSON
│       ├── sequence.hpp/.cpp      #   E2a sequence_total_v1 driver
│       └── sha256.hpp/.cpp        #   〔R1.1, N05〕repo 內 SHA-256（FIPS 180-4），runner 雜湊 /proc/self/exe
├── tests/
│   ├── support/                   # ★ Starter：極小 test harness、guarded matrix、deterministic RNG、probe job
│   ├── reference/                 # 獨立 oracles（由「非該模組主要實作者」撰寫，見 06）
│   │   ├── fp64_gemm.hpp/.cpp     #   FP32 kernel 的 FP64 reference（A 撰寫）
│   │   ├── int64_gemm.hpp/.cpp    #   INT8 kernel 的 INT64 reference（B 撰寫）
│   │   ├── quant_reference.hpp/.cpp # 逐字依 03 實作的參考量化器（B 撰寫）
│   │   └── fp32_tolerance.hpp/.cpp  # 固定容差與 γ_{2K} 界（B 撰寫）
│   ├── unit/                      # 單一模組測試（檔名前綴 = 模組）
│   ├── integration/               # 跨模組：operator × executor × partition、scope trace、affinity
│   ├── stress/                    # 重複 jobs、use-after-return、fault injection、shutdown
│   ├── fixtures/                  # 〔R1.1〕gate／stub 負面測試用的合成資料（不被編進任何 target）
│   ├── e0_registry.tsv            # 〔R1.1, N04〕E0 ID → 執行檔／case／必跑 variants（05 §7.4）
│   └── CMakeLists.txt             # 依 registry 每個 E0 ID 註冊一個 CTest test
├── configs/
│   ├── matrix_v1.json             # 實驗矩陣的人可讀規格（SSOT 內容見 04 §3）
│   ├── generated/                 # expand_matrix.py 產生、進 Git、hash 凍結
│   │   ├── main_matrix_v1.tsv     #   164 列
│   │   ├── e2a_cells_v1.tsv       #   18 列
│   │   └── order_<campaign>.tsv   #   各 replicate 的 balanced execution order
│   └── platform/
│       └── reference_manifest.template.json
├── scripts/                       # Python orchestration（只用標準函式庫，見 07 §4）
│   ├── expand_matrix.py           #   展開並驗證 164 / 18
│   ├── make_order.py              #   產生 balanced order
│   ├── capture_platform.py        #   reference manifest（lscpu、allowed mask、compiler…）
│   ├── run_campaign.py            #   依 order 啟動 fresh processes
│   ├── validate_raw.py            #   schema / identity collision / duplicate 檢查
│   ├── e0_gate.py                 #   彙整多個 variants 的 CTest 結果 → e0_report.json（05 §7）
│   ├── build_info.py              #   source_rev、build_variant_id、binaries SHA-256（07 §5）
│   ├── check_stubs.py             #   〔R1／R1.1〕計算 CPULP_STUB 與 CPULP_STATUS_STUB（source＋binary）（07 §5.1）
│   ├── check_source_clean.py      #   〔R1.1〕clean-tree、無被 ignore 的 source、source_tree_sha256 重算（07 §5）
│   ├── import_results.py          #   〔R1.1〕從 artifacts root 匯入 results/ 並核對 SHA-256（07 §5.2）
│   └── check_responsibilities.py  #   patch 修改路徑 ⊆ 該 WP 在責任表中的路徑
├── analysis/                      # Python 分析（可用經核准的 numpy/pandas/matplotlib）
│   ├── requirements.txt           #   版本釘死（需團隊核准，見 07 §4）
│   ├── common/                    #   載入、session median、paired ratio、bootstrap、5% 分類
│   ├── rq1/  rq2/  rq3/           #   各 RQ 的分析與圖
│   └── README.md
├── results/                       # 〔R1.1, N02〕只放「事後由 A 匯入」的資料；執行期間不寫入
│   ├── README.md                  # 資料政策（本文件 §6）
│   ├── campaigns/<campaign_id>/   # 正式資料（進 Git，附 IMPORT_MANIFEST.json）
│   ├── e0/<e0_group_id>/          # E0 evidence group 報告（進 Git）
│   ├── diagnostics/<diag_id>/     # 診斷資料（進 Git，明確標示 diagnostic）
│   ├── pilot/<pilot_id>/          # pilot（只進 summary；raw 預設不進 Git）
│   └── scratch/                   # 個人開發（永遠 ignore）
└── docs/                          # 〔R1, F10〕Contract Freeze 後唯一的 SSOT（對照見 §7）
    ├── ARCHITECTURE.md            # 目前架構說明（原 00 已逐字移至 decisions/ARCHITECTURE_DECISIONS.md）
    ├── contracts/                 # API.md ← 02、NUMERICAL.md ← 03、BENCHMARK.md ← 04、E0_TESTS.md ← 05
    ├── process/                   # REPOSITORY.md ← 01、WORK_PACKAGES.md ← 06、BUILD_AND_WORKFLOW.md ← 07、
    │                              # ROADMAP.md ← 09、pool_sync_note.md（WP-C3 交付）
    ├── decisions/                 # DECISIONS.md ← 08 §1–§4、RISKS.md ← 08 §5、CHANGELOG.md、adr/、ccr/
    ├── MODULE_RESPONSIBILITIES.tsv # 主要實作者／reviewer／WP 的機器可讀 SSOT（原 OWNERSHIP.tsv，由 06 §7 轉寫）
    ├── PROVENANCE.md              # 若重用任何既有程式碼，逐項聲明來源
    └── platform/                  # 選定平台的 inventory 與決策紀錄
```

## 2. 各目錄的責任與設計理由

| 目錄 | 負責什麼 | 為什麼這樣切 |
|---|---|---|
| `include/cpulp/` | 唯一的 public API。每個 header 對應一個模組、一位主要實作者 | 介面與實作分開，組員可以先對著 header 寫測試與呼叫端，不必等實作完成 |
| `src/core/` | 狀態碼、矩陣、分工計畫 | 所有模組都依賴它，必須最先穩定 |
| `src/kernels/` | 兩個 region kernel 與它們的 job factory | 「共用 arithmetic」的唯一位置；FP32 與 INT8 分檔，B 與 A 不會改到同一檔 |
| `src/quant/` | 量化、反量化、scale 驗證 | 數值規則集中一處，方便與 reference 做 bitwise 比對 |
| `src/runtime/` | affinity 與三種 executor | Pthreads 與同步的所有細節都封裝在這裡，對外只有 `executor.hpp` |
| `src/operator/` | 把 zeroing、量化、executor、反量化串成完整 operator | operator 的串行次序是 E3 的研究條件，集中在一個檔案方便審查 |
| `src/bench/` | 量測流程、計時、raw 輸出 | 量測邏輯和函式庫分開：函式庫不知道自己被計時，timer 位置只由 runner 決定 |
| `tests/reference/` | 獨立 oracles | 由非主要實作者撰寫，避免「同一個人寫錯兩次而互相印證」 |
| `tests/unit|integration|stress/` | 依測試層級分開 | CTest label 可分層執行；stress 與 sanitizer 不會拖慢日常開發 |
| `configs/` | 實驗矩陣與平台 manifest 範本 | 實驗定義是資料，不是程式碼；生成檔進 Git 才能凍結 hash |
| `scripts/` | 實驗 orchestration 與驗證工具 | Proposal 規定 Python 只負責 orchestration、raw data 驗證、統計與繪圖 |
| `analysis/` | 統計與圖表 | 與 `scripts/` 分開，因為分析可以使用經核准的第三方套件，而 gate 相關腳本不行 |
| `results/` | 依資料性質分層 | formal、E0、diagnostic、pilot、scratch 的可信度不同，不能混在同一資料夾 |
| `docs/` | 凍結契約、決策紀錄、責任表、provenance | 讓 final report 的方法章節有可引用的來源 |

## 3. Public API 與內部檔案

| 類別 | 檔案 | 規則 |
|---|---|---|
| **Public API** | `include/cpulp/*.hpp` | 修改即為契約變更，必須走 Contract Change Request（`07` §9.4）並升版本；header 與 `docs/contracts/API.md` 必須一致 |
| Starter 內部 API | `src/bench/*.hpp`、`tests/support/*.hpp` | 可由 Starter 的主要實作者（A）在不改語意的前提下調整；語意變更同樣要 CCR |
| 模組內部 | `src/<module>/*.cpp`、`src/runtime/fault_injection.hpp` | 由主要實作者自由實作，只要滿足 `02` 的可觀測契約與 `05` 的測試 |

## 4. 平行開發與整合順序

**可以同時開發**（skeleton 完成後；每項只依賴 header 與 stub）：

- B：`matrix` → `partition` → `kernel_fp32`；同時撰寫 `tests/reference/int64_gemm`、`quant_reference`、`fp32_tolerance`。
- A：`quantization`、`kernel_i8`；同時撰寫 `tests/reference/fp64_gemm`。
- C：`affinity`＋`CallerPlacement` → executor 基底＋`Direct` → 〔R1, F14〕`Pool`；`Spawn`（WP-C2b）由 A 平行實作、C 審查。兩者全程用 `tests/support` 的 **ProbeJob**（記錄實際執行的 thread 與 CPU），不需要等任何 kernel。

**必須先完成才能整合**（關鍵路徑，詳見 `09`）：

1. `status`、`matrix`、`partition`（B1、B2）：所有人依賴的型別與 plan。
2. Executor 基底＋`Direct`（WP-C2a）：A 的 operator 整合測試最早可用的 executor，也是 Spawn 與 Pool 的共同前提。
3. `kernel_fp32` + FP64 reference：第一條垂直切片（FP32 Direct）的條件。
4. `linear_operator`（A3）：benchmark runner 的 scope 流程依賴它。
5. `Pool`（C3）：E1 的主要 runtime，也是最長的工作。

## 5. 如何避免成員互相修改同一份 source

1. **每個路徑一位主要實作者**：`docs/MODULE_RESPONSIBILITIES.tsv` 列出每個路徑的主要實作者（`implementer`）與 reviewer（**目前**就以 TSV 為唯一 SSOT；`WORK_PACKAGES.md` §7 的表格由 `check_responsibilities.py --render` 產生，不手動維護）。
2. **header 由主要實作者實作、變更由 A 協調**：public header 的宣告在 skeleton 階段就由 A 依本契約寫好；之後只有經核准的 CCR 才能修改。
3. **共用檔案最少化**：真正會被多人碰到的只有 `CMakeLists.txt`（各子目錄有自己的 `CMakeLists.txt`）、`tests/CMakeLists.txt`（每人一個 `tests/unit/<module>_*.cpp`，註冊用 glob 或分檔 include 避免同時改同一行）、`docs/decisions/CHANGELOG.md`（由 A 編輯）。
4. **本機檢查**：`scripts/check_responsibilities.py` 讀取 patch 的修改路徑，若包含不屬於該 WP 的檔案就回報 FAIL；附上 `--ccr` 編號時工具只記錄，由 reviewer 與 A 人工核對 CCR。
5. **需要別人的東西時**：寫在自己測試檔裡的 test double（例如 probe job、serial loop），不要去改別人的實作。

## 6. 結果資料管理

〔R1.1, N02〕**執行期間所有輸出都寫到 source checkout 之外的 artifacts root**（`<artifacts-root>/{e0,campaigns,pilot,diagnostics}/…`，`07` §5.2）。這樣 formal 的 clean-tree 檢查（每個 session 啟動前都做）不會因為前一個 session 的輸出而失敗。下表的「路徑」是**匯入後**在 repo 中的位置；匯入由 A 以 `scripts/import_results.py` 手動執行，逐檔核對 SHA-256 並寫入 `IMPORT_MANIFEST.json`，再由 A commit。

### 6.1 資料分類

| 類別 | 路徑（匯入後） | 產生者 | 進 Git？ | 可用於正式結論？ |
|---|---|---|---|---|
| Formal raw | `results/campaigns/<campaign_id>/raw/<session_id>.csv` | `cpulp_bench --mode=formal` | **是** | 是 |
| Session manifest | `results/campaigns/<campaign_id>/manifests/<session_id>.json` | runner + `capture_platform.py` | **是** | 是（身分資料） |
| Placement sidecar | `results/campaigns/<campaign_id>/placement/<session_id>.jsonl` | runner | **是** | 是（affinity 證據） |
| Campaign 定義 | `results/campaigns/<campaign_id>/campaign.json` | `run_campaign.py` | **是** | 是 |
| E0 報告 | `results/e0/<e0_group_id>/e0_report.json` + 各 variant 的 CTest log | `e0_gate.py` | **是** | 是（gate 證據） |
| Diagnostics | `results/diagnostics/<diag_id>/` | `--mode=diagnostic` | 是（標示 diagnostic） | 只能描述，不能替代 formal |
| Pilot | `results/pilot/<pilot_id>/` | `--mode=pilot` | 只進 `summary.md`；raw 預設 ignore | **否** |
| Derived tables / figures | `results/campaigns/<campaign_id>/derived/` | `analysis/` | 只進 final report 實際使用的版本，並附 `PROVENANCE.json` | 是（可由 raw 重建） |
| Scratch | `results/scratch/` | 個人 | **永遠不進** | 否 |

估計資料量（DERIVED）：主矩陣每個 session 約 164 個配置 ×（2 次 validation + 5 warmup + 10 timed）≈ 2,800 列；6 個 replicate 約 1.7 萬列，加上 E2a 與 diagnostics，CSV 約數 MB，適合直接進 Git。

### 6.2 Traceability 鏈〔R1, F01：identity 改為三層，定義見 `07` §5〕

```
source_rev（完整 Git SHA ＋ dirty ＋ source_tree_sha256）
   ├──► 多個 build variants（build_variant_id：compiler／flags／ISA／options）
   │        └──► binaries（每個執行檔的 SHA-256）
   └──► E0 evidence group（e0_group_id）：同一 source_rev 的所有 variants 的測試結果
                └──► formal candidate：某個 release variant 的 cpulp_bench binary_sha256
                                ▼
campaign.json（matrix／order hash、source_rev、build_variant_id、binary_sha256、e0_group_id、platform_id）
        ▼
session manifest（platform、allowed mask、CPU map、時間窗、seed、runner 自行計算的 binary_sha256）
        ▼
raw CSV 每一列（config_id、session_id、source_rev、build_variant_id、binary_sha256、e0_group_id、manifest_id、input hashes、status）
        ▼
artifact_index.jsonl（每個輸出檔的 SHA-256，session 結束後寫入）→ 匯入時的 IMPORT_MANIFEST.json（〔R1.1〕）
        ▼
derived/PROVENANCE.json（分析腳本的 source_rev、輸入檔 SHA-256、輸出檔 SHA-256）
        ▼
final report 的圖表
```

規則：

1. Formal mode 只接受：`dirty = false`，且 runner 自行計算的 `binary_sha256` 等於 E0 evidence group 的 formal candidate（`04` §1.1、`05` §7）。Git short SHA 單獨不足以識別 binary。
2. 每一列 raw data 都能單獨對應回一個 config、一個 session、一個確切的 binary 與一份 manifest；不靠檔名猜測。
3. 分析腳本只讀 raw 與 manifest，不手動修改 raw；任何排除都以「規則 + 列出被排除的 row ID」記錄在 derived 結果中。
4. 正式 campaign 開始與結束時，由 A 手動建立 annotated tag（例如 `campaign-<id>-start`）。

## 7. 正式 repository 的文件 SSOT〔R1, F10〕

r0 只說「凍結後把 02–05 複製到 `docs/contracts/`」，留下兩個問題：(1) 01、06、07、08、09 中同樣具規範性的內容（目錄規則、責任分工、build identity、決策狀態）沒有正式歸屬；(2) 規劃目錄與 repo 會同時存在兩份可編輯的版本。R1 的規則：

| 本規劃文件 | 凍結後在 repo 中的唯一 SSOT | 備註 |
|---|---|---|
| `00_Architecture_Overview.md` | `docs/decisions/ARCHITECTURE_DECISIONS.md`（逐字；`docs/ARCHITECTURE.md` 另寫目前架構） | Inventory（§2）屬歷史紀錄 |
| `01_Repository_Structure.md` | `docs/process/REPOSITORY.md` | 含本節對照表 |
| `02_API_Contract.md` | `docs/contracts/API.md` | 與 `include/cpulp/*.hpp` 不一致時，以 API.md 為準並修正 header（經 CCR） |
| `03_Numerical_Contract.md` | `docs/contracts/NUMERICAL.md` | — |
| `04_Benchmark_Contract.md` | `docs/contracts/BENCHMARK.md` | §5.6 的 enum 對照同時是 `validate_raw.py` 的來源 |
| `05_E0_Test_Plan.md` | `docs/contracts/E0_TESTS.md` | — |
| `06_Team_Work_Packages.md` | `docs/process/WORK_PACKAGES.md`；**責任表改由 `docs/MODULE_RESPONSIBILITIES.tsv` 為 SSOT** | WORK_PACKAGES.md 的表格由 `check_responsibilities.py --render` 從 TSV 產生，不手改 |
| `07_GitHub_and_Build_Workflow.md` | `docs/process/BUILD_AND_WORKFLOW.md` | — |
| `08_Risks_and_Open_Decisions.md` | `docs/decisions/DECISIONS.md`（§1–§4）、`docs/decisions/RISKS.md`（§5） | Checklist（§6）完成後作為凍結紀錄存入 CHANGELOG |
| `09_Implementation_Roadmap.md` | `docs/process/ROADMAP.md` | — |

規則：

1. **凍結當下一次性轉寫**；轉寫 commit 之後，repo 外的規劃目錄成為唯讀的歷史設計紀錄，**不再修改**。所有後續變更只在 repo 內、經 CCR（`07` §9.4）進行。
2. 轉寫只改檔名與 repo 內的相對連結，不改規範內容；轉寫 commit 的訊息列出每份檔案的 SHA-256 對照，方便審查。
3. Repo 中的文件以 SSOT 為唯一定義；`README.md` 只放命令與連結。
