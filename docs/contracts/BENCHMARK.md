# 04 — Benchmark Contract（SSOT：timing scopes、實驗矩陣、raw schema、統計）

依據：Proposal §4.3–§4.5、Table 1（P p.2–4）；E3 的統計處理採 LR R1（`06_PartV_Hypotheses.md` V.3.4）；process 與 order 設計參考 PL `experiment_plan.md` v0.3（只在與 P 一致時沿用）。

---

## 1. 執行模式（四種，互不混用）

| Mode | 目的 | 允許的前提 | 資料用途 | 執行期輸出（〔R1.1〕artifacts root 內）→ 匯入後的 repo 位置 |
|---|---|---|---|---|
| `e0` | 正確性與整合 gate | 任何 build | 只產生 pass/fail 與 lifecycle 證據，**不畫 speedup** | `<artifacts-root>/e0/<e0_group_id>/` → `results/e0/<e0_group_id>/` |
| `pilot` | 在候選平台上試跑量測流程：時間預算、P 是否可用、timer 解析度、程式是否穩定 | E0 已通過的 build | **不可**用於任何正式結論；**不可**據此修改研究門檻或 hypotheses | `<artifacts-root>/pilot/<id>/` → 只匯入 `results/pilot/<id>/summary.md` |
| `formal` | 正式 campaign | 見 §1.1 | 唯一能支持 RQ1–RQ3 結論的資料 | `<artifacts-root>/campaigns/<id>/` → `results/campaigns/<id>/` |
| `diagnostic` | `runtime_empty_v1`、setup 分解、量化階段分段時間、participant 時間戳、vectorization 證據等 | E0 已通過的 build | 只能描述，不能取代 formal；必須帶 `diagnostic_id` | `<artifacts-root>/diagnostics/<id>/` → `results/diagnostics/<id>/` |

### 1.1 Formal mode 的進入條件（runner 與 `run_campaign.py` 都要檢查）

〔R1, F01〕build identity 的定義見 `07` §5；E0 evidence group 見 `05` §7。正式 gate 綁定**確切的 release binary**，不是 Git short SHA。

〔目前規則〕下列條件由 `run_campaign.py` 在每次執行時完整檢查一次，並寫成授權紀錄；`cpulp_bench` 自己不跑 preflight，只接受帶有該授權的 formal 呼叫，`import_results.py` 匯入時再核對一次（errata R2-E1，已接受）。第 0、2、3 條另有註記。

0. 〔R1.1, N02〕`--artifacts-root` 位於 source checkout 之外；所有輸出只寫入其中（`07` §5.2）。在**每一個** session process 啟動前，`check_source_clean.py` 通過（`07` §5 第 8 條：整個 repo 無變更、source 目錄無被 ignore 的檔案、重算的 `source_tree_sha256` 等於 candidate）。〔目前規則〕完整檢查（含重算 `source_tree_sha256`）每次 `run_campaign.py` 執行時做一次；之後每個 session 啟動前，只確認 bench、plan、order 的 SHA-256 沒變，且 `git status --porcelain` 為空（errata R2-E2）。
1. 以 `--e0-report` 指定的 `<artifacts-root>/e0/<e0_group_id>/e0_report.json` 存在，且 `gate ∈ {PASS, PASS_WITH_WAIVERS}`（waiver 只允許 `05` §7.3 定義的 TSan 情況）。
2. 該報告的 `source_rev` 與 `source_tree_sha256` 等於本次 checkout 的值，且 `dirty = false`。〔目前規則〕formal 進入時必須相符的是 `source_tree_sha256`、`dirty = false`、candidate 的 binary SHA-256 與 `build_variant_id`。若 `source_rev` 不同但 `source_tree_sha256` 相同（例如只改 `docs/` 的 commit），只記為資訊註記。E0 gate 本身仍要求一個 evidence group 只有一個 `source_rev`（errata R2-E3）。
3. 該報告的 `candidate.binary_sha256` **等於** runner 啟動時自行計算的 `cpulp_bench` SHA-256；`candidate.build_variant_id` 等於本次的 `build_variant_id`；`candidate.platform_id` 等於本次 reference platform。〔目前規則〕比對由 `run_campaign.py` 執行；runner 仍自行計算 SHA-256，並寫入每一列 raw data 與 manifest，供匯入時核對（errata R2-E1）。
4. `build_info.json` 中 `fault_injection = false`、`trace = false`、`stub_count = 0`（〔R1.1, N03〕source 與 binary 兩項計數都為 0，`07` §5）。
5. `configs/generated/main_matrix_v1.tsv` 與 `e2a_cells_v1.tsv` 的 SHA-256 等於凍結值（記於 `docs/decisions/CHANGELOG.md`，`01` §7）。
6. Reference platform manifest 已凍結，且本次 `capture_platform.py` 的結果與它相容（CPU model、ISA、topology、allowed set 包含 CPU map）。
7. CPU map 的 participants 數 ≥ 8；若平台不足，依 P §4.5 標記缺測，不以其他配置補替（`08` R-03）。

---

## 2. Timing Scopes

### 2.1 共通規則

| 規則 | 內容 |
|---|---|
| Clock | `std::chrono::steady_clock`，讀取前後加 `std::atomic_signal_fence(std::memory_order_seq_cst)`，防止 compiler 搬移；manifest 記錄 `period` 與實測的最小連續讀取差（不從結果中扣除） |
| 誰讀 timer | 只有 caller thread，只有 `src/bench/scopes.cpp` |
| 單位 | 整數 ns（`elapsed_ns`） |
| 不得扣除 | 不從任何 sample 扣除 timer overhead 或 `runtime_empty_v1`（P §4.3） |
| 不得拼接 | 總時間以整段實測為準，不以 stage medians 相加（P §4.4 E2a） |
| Validation、checksum、logging | 單次 scope 一律在 timer 外；`sequence_total_v1` 的最後 checksum 例外（在內，P §4.4） |
| 失敗樣本 | 呼叫回傳非 OK → 該 sample `status=invalid`，該配置在本 session 停止並標記，繼續下一個配置；不刪除、不重試替換 |

### 2.2 Scope 定義表

| Scope | Timer start（緊接在…之前） | Timer end（緊接在…之後） | 包含 | 排除 |
|---|---|---|---|---|
| `compute_prequantized_v1` | `executor.run(job)` | `run()` 返回 | dispatch、caller 的 region、workers 的 region、completion 同步；Spawn 的 create／pin／start barrier／join | 清零、X 量化、W 準備、dequantization、validation、plan、executor start |
| `operator_preallocated_v1` | `linear_fp32()` 或 `linear_w8a8()` | 該函式返回 | FP32：Y 清零 + run。W8A8：Acc 清零、完整 X 的 scale scan（含 finite 檢查）與量化、run、scale 合成、dequantization（含同一趟的非 finite 判斷，`03` §3.5）。每次呼叫的 O(1) 檢查；Spawn 的 create／pin／join | 輸入產生、prepared weights、buffer 配置、plan 建立、caller affinity setup、executor start、validation、checksum、logging |
| `setup_v1` | 每個 setup 元件各自量測（§2.5） | 同左 | 見 §2.5 | 單次 operator 呼叫 |
| `teardown_v1` | `executor->stop()` 前 | `placement.release()` 返回後 | Pool：shutdown、喚醒、join；釋放該配置的 executor 物件、輸出、workspace、prepared weights；caller affinity 恢復與回讀（順序見 §2.3） | — |
| `runtime_empty_v1` | `executor.run(empty_job)` | `run()` 返回 | 與 compute scope 相同的 dispatch／同步路徑，每個 active participant 執行 no-op region；Spawn 的 create／pin／join | 任何運算；**只描述**，不得從 operator median 相減（P §4.3） |
| `sequence_total_v1` | `placement.acquire()`（caller affinity 保存）之前 | `placement.release()`（caller affinity 恢復並回讀）返回後 | 見 §2.6 的 Q1–Q10 | FP32 X、W 的產生與 finite 檢查；reference validation（另以 untimed replay） |

### 2.3 主矩陣單一配置的流程（`run_config`，Starter 實作）

〔R1, F02〕setup／teardown 的順序與 E2a 相同（`02` C4.2 的唯一順序），只是主矩陣把它們切成元件分別計時。

```
[setup，量測為 setup_v1 元件]
  S0 caller affinity：placement.acquire(map, P)（保存原 mask → 驗證 map → pin cpu[0] → 回讀）
  S1 allocate + first-touch：輸出 Y（FP32 兩路徑）；W8A8 另含 workspace（xq, acc）；在已 pin 的 caller 上 first-touch
  S2 weight preparation：W8A8 → prepare_w8a8_weights；FP32 → 無（借用已驗證的 W）
  S3 plan：make_plan + validate_plan
  S4 executor：make_executor + executor->start(placement)（Pool：workers 建立／各自 pin／全部 ready）
  S5 job args：建立 Fp32RegionArgs / I8RegionArgs（無配置，不計時）
[validation_pre：一次 untimed 呼叫 + 正確性比對（§2.7）；失敗 → 本配置 invalid，跳到 teardown]
[warmups：5 次，與 timed 完全相同的呼叫流程，記錄為 sample_kind=warmup]
[timed：至少 10 次，逐筆記錄]
[validation_post：一次 untimed 呼叫 + 比對]
[teardown，量測為 teardown_v1（一列）]
  T1 executor->stop()（Pool：shutdown、喚醒、join）
  T2 釋放 executor 物件、Y、workspace、prepared weights
  T3 placement.release()（恢復 caller 原 mask 並回讀）
```

任何 setup 步驟失敗：跳過後續 setup 與所有呼叫，仍依 T1→T3 執行已建立部分的清理，並把本配置的列標為 `invalid`。

每個 timed 呼叫的細節：

| Scope | 計時外（每次呼叫前） | 計時內 |
|---|---|---|
| `operator_preallocated_v1` | 無 | `linear_fp32(...)` 或 `linear_w8a8(...)` |
| `compute_prequantized_v1`，FP32 | `prepare_compute_fp32(y)`（清零 Y） | `executor.run(fp32_job)` |
| `compute_prequantized_v1`，W8A8 | `prepare_compute_w8a8(...)`（清零 Acc + 量化 X） | `executor.run(i8_job)` |

〔Freeze D-39〕Compute scope 每次呼叫前都在計時外重做「清零（＋量化）」，而不是只在 setup 做一次。理由：讓 compute scope 計時開始那一刻的工作歷史，盡量接近 operator scope 進入 `run()` 前的狀態，降低兩個 scope 之間的 cache 狀態差異。這不會讓 $O-C$ 變成純量化成本（P §4.4 E3 已說明），只是減少一個已知的混雜來源。

### 2.4 Process block 與共享資源

- 一個 **process block** = 一個 fresh process，內含同一 `(family, M)` 的所有預定配置（兩種 dtype、所有 runtime／partition／scope）（P §4.5；PL v0.3）。
- Block 開始時（全部在計時外）：產生 X、W（§4）、以 `validate_finite` 檢查（失敗 → 整個 block `invalid`，不進入任何計時，`03` §5）、計算 hash、計算 FP64 reference 與 W8A8 參考管線結果並快取。之後 X、W 只以 `const` view 借出。
- 〔R1.1, N07〕**記憶體放置的範圍**：X、W 在 block 開始時由主 thread 產生並 first-touch，此時**尚未**執行任何配置的 `placement.acquire()`，所以 X、W 的實體頁放置**不受**本設計控制，也沒有被驗證；它們在同一 block 的所有配置之間相同（這是配對比較所需的條件）。每個配置的 Y、workspace、prepared weights 則在 S0 pin 之後才 first-touch（固定的放置**政策**）。兩者都**不代表**已證實的 NUMA placement：實際放置取決於核心的 memory policy、THP、虛擬化（例如 WSL2）等，屬 UNKNOWN（DF-08）。manifest 記錄 `allowed_mems`；若要宣稱 NUMA 放置，需另做 diagnostic（例如讀取 `/proc/self/numa_maps`）。
- 〔R1, F04〕Block 結束時（計時外）：重算 X、W 的 hash，若與開始時不同，整個 block 的資料標 `invalid`（偵測 immutability precondition 被違反）。
- 之後依 `configs/generated/order_<campaign>.tsv` 的順序逐一執行配置；每個配置各自 setup 與 teardown，**同一時間只存在一個 executor**。

### 2.5 `setup_v1` 元件

每個主矩陣配置在每個 session 都記錄以下元件（`sample_kind=setup_component`，`component` 欄位區分），以及一列 `sample_kind=setup_total`（S0 開始到 S4 結束的實測總時間，不是元件相加）：

| `component` | 內容 |
|---|---|
| `caller_affinity` | S0 |
| `alloc_first_touch` | S1 |
| `weight_prep` | S2（FP32 記錄 0 並標 `not_applicable`） |
| `plan` | S3 |
| `executor_start` | S4（Pool 含 workers 建立、pin、readiness） |

### 2.6 `sequence_total_v1`（E2a）— 唯一可執行的序列〔R1, F02〕

r0 版本把「caller affinity 保存」寫成 `executor.start` 的一部分，卻又把 `start` 列在配置之後，等於呼叫兩次。R1 把 caller placement 從 executor 拆出（`02` C4.1），使序列只有一種讀法：

```
[計時外，每個 E2a process 一次]
  產生 FP32 X、W → validate_finite → 計算 hash → 計算 reference（供 replay 比對）
[計時外，每個 sequence 之前]
  宣告空的 CallerPlacement 物件（不做系統呼叫）；ConfigRow 已解析
t0 = now_ns()                       ← 第一個計時操作緊接其後
  Q1  placement.acquire(map, P)    保存 caller 原 mask → 驗證 map → pin 到 cpu[0] → 回讀
  Q2  allocate + first-touch       Y（zero_logical）；W8A8 另含 workspace（xq、acc）
  Q3  weight preparation           W8A8：prepare_w8a8_weights（W 的 scan 與量化）；FP32：無
  Q4  plan                         make_plan + validate_plan
  Q5  executor                     make_executor + executor->start(placement)；Pool：workers 建立／pin／ready
  Q6  恰好 R 次 operator            linear_fp32／linear_w8a8，back-to-back、輸入固定、不 flush、無逐 call timer
  Q7  checksum                     對最後一次的 Y 計算 §5.4 checksum（必須在釋放 Y 之前）
  Q8  executor->stop()             Pool：shutdown、喚醒、join
  Q9  release                      釋放 executor 物件、Y、workspace、prepared weights
  Q10 placement.release()          恢復 caller 原 mask 並回讀
t1 = now_ns()                       ← 緊接在 Q10 返回之後
[計時外] 寫入一列 sample_kind=sequence：elapsed_ns = t1 − t0、checksum、status
[計時外] untimed replay：以全新的 placement／executor／buffers 對相同輸入執行 1 次 operator，
         比對 reference（03 §2.2／§3.6），且 replay checksum 必須等於 Q7 checksum
         （輸入固定、運算確定，所以第 R 次輸出等於任何一次輸出）；寫入一列 sample_kind=sequence_replay
```

與 Proposal 的對照（P §4.4「從 caller affinity 保存／設定開始，涵蓋 allocation／first-touch、weight preparation（含 W8A8 weight quantization）、plan、Pool readiness、恰 R 次完整 operator，再到 shutdown/join、resource release 與 affinity restore」）：Q1–Q10 依序一一對應，**所有列出的成本都在 t0 與 t1 之間**；最後 checksum 依 P 也在其中。

順序說明：審查意見建議把配置放在 caller affinity 之前；本設計維持 Proposal 的文字順序（affinity 第一）。理由是讓每個 sequence 新配置的 Y／workspace 都由已 pin 在 `cpu[0]` 的 caller first-touch，使**放置政策**在各 sequence 間固定。〔R1.1, N07〕這不等於證實了 NUMA placement（見 §2.4），也不涵蓋在計時外預先產生的 X、W。這是對建議順序的**有理由的修改**，不影響包含哪些成本。

失敗處理：任一步驟失敗時，跳過後續的 Q2–Q7，但仍依序執行已建立部分的 Q8–Q10，再讀取 t1；該列標 `invalid` 並記錄第一個錯誤。若清理無法證明 threads 已停止，依 `02` C4.2 `fail_stop`。

規則（P §4.4）：沒有計時外的 warmup calls；新建資源不等於 cold cache；total/R 不等於 steady single-call latency；不插逐 call timer；三個 R 只描述攤提趨勢，不外推精確或普遍的 crossover。

### 2.7 Validation policy〔Freeze D-12〕

每個配置的 `validation_pre` 與 `validation_post` 都是 untimed 呼叫，比對規則依 `03`：

| 配置 | 比對 |
|---|---|
| 所有輸出（先做） | 〔釐清〕比對前先確認輸出與 reference 的每個邏輯元素都是 finite；任一非 finite → 失敗，error 記錄 `kNonFiniteOutput`。即使兩者 bitwise 相同（例如兩邊都是 +Inf）也一樣 |
| FP32，任一 scope | Y 對 FP64 reference：γ<sub>2K</sub> 界與 finite（`03` §2.2） |
| W8A8，compute scope | Acc 對 INT64 reference：完全相等 |
| W8A8，operator scope | Y 對參考管線：bitwise 相等；`scale_x` bitwise 相等；`xq` 與 `ref_xq` 相等（`03` §3.6） |
| 所有配置 | `validation_post` 的輸出 checksum 必須等於 `validation_pre`（輸入固定、運算確定） |

任一失敗 → 該配置在本 session 的所有樣本標 `invalid`（保留），error 記錄 `kValidationFailed`（非 finite 時記錄 `kNonFiniteOutput`）。

**實作狀態**：`src/bench/validation.cpp` 目前**沒有**第一列的 finite 檢查，也**沒有**比對 `xq`，因為 `check_w8a8_operator` 只接收 `y` 與 `scale_x`。補上的方式：
- 只改 bench 內部函式，例如替 `check_w8a8_operator` 增加 `const ConstI8View& xq` 參數，由 `scopes.cpp` 傳入 workspace 的 `xq`；
- 不改 public API。

補上之前，W8A8 operator scope 的 validation 只算部分檢查。

---

## 3. Experiment Matrix

### 3.1 因子（P §4.4、Table 1）

| 因子 | 值 |
|---|---|
| Family | q-like (K, N) = (2048, 2048)；up-like (2048, 8192)；down-like (8192, 2048) |
| M | 1, 8, 128 |
| Datatype | `fp32`、`w8a8` |
| Executor / P | Direct：P = 1（partition `none`）；Spawn、Pool：P ∈ {2, 4, 8} |
| Partition | `M`、`N`；**M = 1 只用 N**（M 分工退化，只在 E0） |
| Scope | `operator_preallocated_v1`（op）、`compute_prequantized_v1`（cp）、`sequence_total_v1`（seq）、`runtime_empty_v1`（empty） |

### 3.2 人可讀規格：`configs/matrix_v1.json`

```json
{
  "matrix_version": "matrix_v1",
  "families": { "q": [2048, 2048], "up": [2048, 8192], "down": [8192, 2048] },
  "M": [1, 8, 128],
  "dtypes": ["fp32", "w8a8"],
  "rules": { "m1_partitions": ["N"], "direct": { "P": [1], "partition": "none" } },
  "experiments": {
    "E1": { "families": ["q", "up", "down"], "scope": "op",
            "executors": { "direct": [1], "pool": [2, 4, 8] }, "partitions": ["M", "N"] },
    "E2": { "families": ["q"], "scope": "op",
            "executors": { "spawn": [2, 4, 8] }, "partitions": ["M", "N"],
            "paired_with": "E1 q-like direct/pool in the same process block" },
    "E3": { "families": ["q"], "scope": "cp",
            "executors": { "direct": [1], "pool": [4, 8] }, "partitions": ["M", "N"],
            "operator_counterparts": "E1" },
    "E2a": { "families": ["q"], "M": [1], "scope": "seq", "R": [1, 16, 256],
             "cells": [ ["direct", 1, "none"], ["spawn", 4, "N"], ["pool", 4, "N"] ] }
  },
  "expected_counts": { "E1": 108, "E2_new": 30, "E3_new": 26, "main_total": 164,
                       "operator": 138, "compute": 26, "E2a_cells": 18 },
  "protocol": { "warmups": 5, "timed_min": 10, "sessions": 6, "min_days": 3,
                "e2a_blocks": 6, "e2a_sequences_per_cell_min": 3 }
}
```

### 3.3 生成檔：`configs/generated/main_matrix_v1.tsv`（164 列）與 `e2a_cells_v1.tsv`（18 列）

欄位（tab 分隔，第一列為欄名）：

| 欄位 | 範例 | 說明 |
|---|---|---|
| `config_id` | `q-m8-w8a8-pool-n-p4-op` | `{family}-m{M}-{dtype}-{executor}-{partition}-p{P}-{scope}`；E2a 另加 `-r{R}`；全域唯一 |
| `experiments` | `E1;E2;E3` | 這個配置被哪些實驗的分析使用（一個配置可屬多個） |
| `family`, `m`, `k`, `n` | `q`, 8, 2048, 2048 | — |
| `dtype` | `w8a8` | — |
| `executor` | `pool` | `direct` / `spawn` / `pool` |
| `partition` | `n` | `none` / `m` / `n` |
| `requested_p` | 4 | — |
| `scope` | `op` | `op` / `cp` / `seq` |
| `warmups`, `timed` | 5, 10 | E2a 為 0 與 `sequences_per_block`（3） |
| `sequence_r` | 0 | 只有 E2a 非 0 |
| `process_block` | `q-m8` | 主矩陣的 block；E2a 為 `e2a` |

### 3.4 配置數驗證（`scripts/expand_matrix.py --check`，只用 Python 標準函式庫）

DERIVED 推導（腳本以同樣邏輯計算，並與 `expected_counts` 比對；任何不符即非零結束）：

| 項目 | 計算 | 數量 |
|---|---|---|
| E1 | 3 families × 2 dtypes × [M=1：direct + N×{2,4,8}＝4；M=8：direct + {M,N}×{2,4,8}＝7；M=128：7] | 3×2×18 = **108** |
| E2（新增 Spawn） | q × 2 dtypes × [M=1：N×3＝3；M=8：6；M=128：6] | 2×15 = **30** |
| E3（新增 compute） | q × 2 dtypes × [M=1：direct + N×{4,8}＝3；M=8：direct + {M,N}×{4,8}＝5；M=128：5] | 2×13 = **26** |
| 主矩陣 | 108 + 30 + 26 | **164**（operator 138、compute 26） |
| E2a | 2 dtypes × 3 cells × 3 R | **18** |

腳本另外檢查：

1. `config_id` 唯一；沒有 M=1 的 M-partition；Direct 只有 P=1 與 `none`。
2. 每個 E3 compute 配置都有對應的 operator 配置（相同 family／M／dtype／executor／partition／P），且屬於 E1（共 26 個 operator counterpart）。
3. 每個 E2 Spawn 配置都有相同 plan 的 E1 Pool 配置，以及同 dtype 的 Direct。
4. Process block 組成：每個 replicate 有 9 個主矩陣 blocks。q-like 的 M=1／8／128 各為 20／36／36 個配置；up、down 各為 8／14／14；合計 164。

### 3.5 Execution order〔Freeze D-30〕

`scripts/make_order.py --campaign <id> --seed <seed>`：

- 對每個 process block，先以固定 seed 產生一個 base permutation。
- Replicate r（r = 0…5）使用 base permutation 循環位移 `round(r·n/6)` 個位置（n 為 block 內配置數），讓每個配置在不同 replicate 落在不同位置，避免永遠「FP32 先、W8A8 後」或「Direct 先、Pool 後」。
- 輸出 `order_<campaign>.tsv`（replicate、block、position、config_id），進 Git 並記 hash。〔目前規則〕formal order 不提交進 source Git：`run_campaign.py` 以 `--order` 與 `--order-seed` 驗證 order 與該 seed 的產生結果逐位元組相同，再複製到 campaign 目錄，並記錄 SHA-256 與 seed；之後經 `import_results.py` 匯入 `results/`（errata R2-E4）。
- E2a block 以同樣方法排序 18 cells × 3 sequences。

說明：配置數多於 6，無法讓每個配置在每個位置出現相同次數；這是**預先產生並公開的 block-balanced order**，不宣稱完全平衡（PL v0.3）。

### 3.6 預先指定的主要對照（P §4.4）

| 實驗 | 主要對照 | 比值定義（分子為 baseline） |
|---|---|---|
| E1 | 兩 dtype 各自：up-like 與 down-like，M=8、P=4 | $Q_f = T_{M,f}/T_{N,f}$；再比較 $Q_{up}/Q_{down}$ |
| E2 | 兩 dtype 各自：q-like、M=1、N、P=4 | $T_{spawn}/T_{pool}$、$T_{direct}/T_{pool}$、$T_{direct}/T_{spawn}$ |
| E2a | 兩 dtype 各自：R ∈ {1, 16, 256} | $L_{spawn}/L_{pool}$、$L_{direct}/L_{pool}$ |
| E3 | 兩 dtype 各自：q-like、M=8、P=4，M 與 N plan 分開 | $B_C$、$B_O$、$D_p - D_1$、residuals；跨 dtype $O_{fp32}/O_{w8a8}$（compute scope 的跨 dtype 比值只作診斷） |

其餘曲線與比較都屬 exploratory。

### 3.7 Diagnostic block〔Freeze D-38〕

P 的 E2 預期輸出包含「setup／teardown 與 empty-job 診斷」。提議：

- setup／teardown：由主矩陣每個配置順便記錄（§2.5），不另開 process。
- `runtime_empty_v1`：每個 replicate 另開 **1 個 diagnostic process**，內含 Direct（P=1）、Spawn 與 Pool（P ∈ {2,4,8}，plan 用 q-like M=1 的 N 分工）共 7 個配置，各 5 warmups + 10 timed。不計入 164。

---

## 4. 輸入產生與 identity〔Freeze D-28〕

| 項目 | 規定 |
|---|---|
| 亂數 | SplitMix64；每個 (campaign, replicate, family, M) 由 `input_seed` 衍生子 seed，X 與 W 用不同子 stream |
| 映射到 [−1, 1] | 取 64-bit 輸出的高 24 bits 為整數 `u ∈ [0, 2^24)`，`x = (float)u * 2^-23 - 1.0f`（全部 float 運算精確，值落在 [−1, 1)）。不使用 `std::uniform_real_distribution`，因為不同標準函式庫的結果不同 |
| 相同 inputs | 同一 process block 的所有配置使用同一份 X、W（P §4.5） |
| Hash | FNV-1a 64-bit，依 row-major 順序對**邏輯元素**的位元組計算（不含 padding）；記錄 `x_hash`、`w_hash`；W8A8 另記 `wq_hash` |
| E0 的特殊輸入 | 全零、±127 極值、half-way 值、outlier、大量抵消、NaN／Inf、subnormal 等，由 `tests/support` 產生並標記 fixture 名稱 |

---

## 5. Raw Data Schema（`raw_v1`）

### 5.1 檔案

〔R1.1, N02〕以下路徑都相對於 `<artifacts-root>/campaigns/<campaign_id>/`（pilot、diagnostic 同理），**不在 source checkout 內**；結束後由組長以 `import_results.py` 匯入 `results/`（`07` §5.2）。

| 檔案 | 格式 | 每列代表 |
|---|---|---|
| `raw/<session_id>.csv` | CSV（RFC 4180，UTF-8，欄名列） | 一次呼叫（validation、warmup、timed）、一個 setup 元件、一次 teardown，或一個 E2a sequence |
| `manifests/<session_id>.json` | JSON | 一個 process 的平台、build、placement、時間 |
| `placement/<session_id>.jsonl` | JSON Lines | 每個配置的 caller placement（`CallerPlacement` 的原 mask、`cpu[0]` 回讀、release 結果）、`WorkerAffinityReport`，以及 Spawn 每次呼叫的 pin 驗證結果 |

### 5.2 CSV 欄位

| 欄位 | 型別 | 說明 |
|---|---|---|
| `schema_version` | str | `raw_v1` |
| `mode` | enum | `e0` / `pilot` / `formal` / `diagnostic` |
| `campaign_id` | str | — |
| `replicate_id` | str | `r1`…`r6`（E2a：`b1`…`b6`） |
| `process_block_id` | str | 例如 `q-m8`、`e2a`、`diag-empty` |
| `session_id` | str | `{campaign_id}-{replicate_id}-{process_block_id}`，一個 process 一個 |
| `day_id`, `time_window_id` | str | 由 `run_campaign.py` 依實際開始時間填寫，不依預定名稱 |
| `source_rev` | str | 〔R1, F01〕完整 40 字元 Git SHA（`07` §5） |
| `build_variant_id` | str | 〔R1〕compiler／flags／ISA／CMake options 的雜湊（`07` §5） |
| `binary_sha256` | str | 〔R1〕產生本列的 `cpulp_bench` 執行檔 |
| `e0_group_id` | str | 〔R1〕formal 必填；其他 mode 可為空 |
| `manifest_id` | str | 連到 manifest |
| `matrix_version` | str | `matrix_v1` |
| `config_id`, `experiments` | str | — |
| `family`, `m`, `k`, `n` | str/int | — |
| `ldx`, `ldw`, `ldy` | int | 正式量測中等於 cols |
| `dtype`, `numerical_contract`, `kernel_id` | str | — |
| `executor`, `wait_policy`, `sync_impl_id` | str | 例如 `pool`、`blocking_condvar_v1`、`pool_percv_v1`（〔R1, F03〕取自 `Executor::sync_impl_id()`） |
| `partition`, `requested_p`, `active_p` | str/int | — |
| `capacity` | int | executor capacity |
| `cpu_map_id` | str | 連到 manifest 中的 CPU map |
| `scope` | str | 完整版本名，例如 `operator_preallocated_v1` |
| `execution_order` | int | 本配置在 process 內的位置 |
| `sample_kind` | enum | `validation_pre` / `warmup` / `timed` / `validation_post` / `setup_component` / `setup_total` / `teardown` / `empty` / `sequence` / `sequence_replay`（對照表見 §5.6） |
| `component` | enum | `sample_kind=setup_component` 時為 `caller_affinity` / `alloc_first_touch` / `weight_prep` / `plan` / `executor_start`；其他為空 |
| `sample_index` | int | 同一配置同一 kind 內的序號 |
| `sequence_id`, `sequence_r` | str/int | 只有 E2a；其他為空與 0 |
| `elapsed_ns` | int | 計時結果；validation 列為空 |
| `threads_created`, `threads_joined`, `generation` | int | 取自 `ExecutionInfo` |
| `input_seed`, `x_hash`, `w_hash`, `wq_hash` | str | — |
| `scale_x`, `scale_w` | float（以十六進位浮點字串保存，確保 bitwise） | W8A8；FP32 為空 |
| `checksum` | str | validation 與 sequence 列的輸出 checksum（§5.4） |
| `correctness` | enum | `pass` / `fail` / `not_checked` |
| `status` | enum | `valid` / `invalid` / `not_run` |
| `error_code`, `error_site`, `sys_errno` | str/int | 取自 `Status` |

### 5.3 Manifest JSON（每個 process 一份）

```json
{
  "schema_version": "manifest_v1",
  "session_id": "...", "campaign_id": "...", "mode": "formal",
  "time": { "start_utc": "...", "end_utc": "...", "day_id": "...", "time_window_id": "..." },
  "build": { "source_rev": "<40-char sha>", "dirty": false, "source_tree_sha256": "...",
             "build_variant_id": "...", "preset": "release-avx2",
             "binary_sha256": "...", "compiler": "...", "compiler_version": "...",
             "cxx_flags": "...", "cmake_options": { }, "fault_injection": false, "trace": false,
             "stub_count": 0, "e0_group_id": "..." },
  "contracts": { "api": "cpulp_api_v1.0", "fp32": "fp32_ikj_v1", "w8a8": "symmetric_w8a8_tensor_v1",
                 "raw": "raw_v1", "matrix": "matrix_v1", "matrix_sha256": "...", "order_sha256": "..." },
  "platform": { "platform_id": "...", "cpu_model": "...", "isa_flags": ["..."],
                "sockets": 1, "cores": 0, "threads_per_core": 0, "numa_nodes": 0,
                "kernel": "...", "os": "...", "wsl_distro": "not_applicable",
                "slurm": { "job_id": "not_applicable", "node": "not_applicable" },
                "allowed_cpus": "...", "allowed_mems": "..." },
  "placement": { "cpu_map_id": "...", "cpu_map": [0, 2, 4, 6, 8, 10, 12, 14], "policy": "pin_and_verify" },
  "clock": { "name": "steady_clock", "period_ns": 1, "min_observed_delta_ns": 0 },
  "seeds": { "input_seed": "...", "order_seed": "..." },
  "unknowns": [ { "field": "...", "reason": "..." } ]
}
```

無法取得的欄位填 `null` 並在 `unknowns` 說明原因；不得猜測（例如 host 頻率、溫度）。上例中的 CPU map 只是格式示意，**不是**任何平台的選定值。

### 5.4 Checksum

對輸出 Y 的邏輯元素，依 row-major 順序把每個 float 的 32-bit 位元型樣餵進 FNV-1a 64。這是確定性的 bitwise 指紋，不是數值摘要。

### 5.5 資料完整性規則

1. `scripts/validate_raw.py` 拒絕：欄位缺漏、未知 enum、同一 `(session_id, config_id, sample_kind, component, sample_index, sequence_id)` 重複、同一 `config_id` 在不同列有不同的 treatment 欄位（identity collision）。
2. 無效樣本保留；任何分析排除都要列出被排除的 row 與規則。
3. 慢但有效的樣本**不得刪除**（PL v0.3）。

---

### 5.6 CSV 字串值與 C++ enum 對照（SSOT）〔R1, F07〕

CSV 一律存放下表的**字串值**；C++ 端以 `to_csv()`／`from_csv()` 轉換，未知字串 → `validate_raw.py` 拒絕（§5.5）。

| CSV 欄位 | CSV 值 | C++ enum（namespace） |
|---|---|---|
| `mode` | `e0` / `pilot` / `formal` / `diagnostic` | `bench::Mode::{kE0, kPilot, kFormal, kDiagnostic}` |
| `dtype` | `fp32` / `w8a8` | `bench::DType::{kFp32, kW8A8}` |
| `executor` | `direct` / `spawn` / `pool` | `cpulp::ExecutorKind::{kDirect, kSpawn, kPool}` |
| `partition` | `none` / `m` / `n` | `cpulp::PartitionKind::{kNone, kM, kN}` |
| `scope` | `compute_prequantized_v1` / `operator_preallocated_v1` / `setup_v1` / `teardown_v1` / `runtime_empty_v1` / `sequence_total_v1` | `bench::Scope::{kComputePrequantizedV1, kOperatorPreallocatedV1, kSetupV1, kTeardownV1, kRuntimeEmptyV1, kSequenceTotalV1}` |
| `sample_kind` | `validation_pre` / `warmup` / `timed` / `validation_post` / `setup_component` / `setup_total` / `teardown` / `empty` / `sequence` / `sequence_replay` | `bench::SampleKind::{kValidationPre, kWarmup, kTimed, kValidationPost, kSetupComponent, kSetupTotal, kTeardown, kEmpty, kSequence, kSequenceReplay}` |
| `component` | `caller_affinity` / `alloc_first_touch` / `weight_prep` / `plan` / `executor_start` / 空 | `bench::SetupComponent::{kCallerAffinity, kAllocFirstTouch, kWeightPrep, kPlan, kExecutorStart}` |
| `status` | `valid` / `invalid` / `not_run` | `bench::RecordStatus::{kValid, kInvalid, kNotRun}` |
| `correctness` | `pass` / `fail` / `not_checked` | `bench::Correctness::{kPass, kFail, kNotChecked}` |
| `error_code` | `ErrorCode` 的列舉名去掉 `k` 後轉 snake_case，例如 `ok`、`non_finite_input`、`wrong_thread`、`not_implemented` | `cpulp::ErrorCode::*`（`02` C0） |
| `wait_policy` | `none` / `spawn_start_barrier_v1+join` / `blocking_condvar_v1` | `Executor::wait_policy()` 回傳的字串 |
| `sync_impl_id` | 由 C 在 DF-05 凍結時登錄（例如 `pool_percv_v1`、`pool_broadcast_v1`）；Direct／Spawn 為 `none` | `Executor::sync_impl_id()` 回傳的字串 |

## 6. Session 與 Replication 結構

| 項目 | 主矩陣 | E2a |
|---|---|---|
| 單位 | Replicate（6 個），每個含 9 個 process blocks（每個 (family, M) 一個 fresh process） | 6 個 matched blocks，每個一個 fresh process |
| 日期 | 6 個 replicates 至少分散在 3 個日期（P §4.5） | 同左 |
| 每配置 | 5 warmups + 至少 10 timed（P §4.5） | 每 cell 每 block 至少 3 個完整 sequences，無 warmup |
| 配對 | 同 (family, M) 的 runtime／dtype／scope 在同一 process 內配對；跨 shape 以 replicate 配對 | 同 block 內配對 |
| 平台 | 同一 matched comparison 在相容的硬體、allocation、build 與 timing protocol 下完成，盡量同 node／job；不同 architecture 或 node identity 分開分析（P §4.5） | 同左 |

---

## 7. Statistical Contract

### 7.1 層級與單位

1. **Sample**：一次 timed 呼叫。同一 process 內的 repeats **不是獨立實驗單位**（P §4.5）。
2. **Session median**：配置 c 在 session s 的所有 valid timed samples 的中位數 $m_{c,s}$。少於 10 個 valid → 該 config-session 標 `not_run`，不以部分資料代替。
3. **Paired ratio**：同一 session 內兩個配置的比值 $\rho_s = m_{a,s} / m_{b,s}$（a 為 baseline）。跨 shape 的比較（例如 $Q_{up}/Q_{down}$）在同一 replicate 內先算各自的比值再相除。
4. **Summary**：幾何平均 $\mathrm{GM} = \exp(\overline{\log \rho_s})$，並**同時呈現所有 session 點**（P §4.5）。

### 7.2 區間與敏感度〔Freeze D-16〕

| 項目 | 規定 |
|---|---|
| Bootstrap | 以 session（replicate）為 block，對 $\log \rho_s$ 有放回抽樣，B = 10,000 次，percentile 95% interval；seed 記在 `campaign.json` |
| 假設 | 只在 blocks 近似獨立、可交換的假設下作描述；增加 resampling 次數不會增加證據（P §4.5） |
| 群聚 | 依 day／time-window 分組呈現 session 點與群均值 |
| Leave-one-day-out | 每次移除一個日期重算 GM，列出敏感度表 |
| 多重比較 | 多配置分析屬 exploratory，不作多重檢定校正，不主張足夠的 power（P §4.5） |

### 7.3 5% 工程門檻（P §4.5）

比值一律定義為 **baseline latency / strategy latency**（> 1 表示 strategy 較快）：

| Interval 位置 | 描述 |
|---|---|
| 全部 > 1.05 | 收益 |
| 全部 < 0.95 | 損失 |
| 全部落在 [0.95, 1.05] | 近似相當 |
| 其他 | unresolved |

必須連同 session 點與群聚敏感度一起判讀；這不是普遍的統計定律。

### 7.4 Speedup 與 efficiency

- $S = T_{Direct1} / T_p$，同 dtype、同 scope（P §4.5）。
- Efficiency = $S / P_{active}$，另列 $S / P_{requested}$；兩者不得混稱。
- $S > P$ 不直接解讀為平行效率（P §4.5）。
- 跨 dtype 比值 $T_{fp32}/T_{w8a8}$ 與 parallel speedup 分開報告，並附數值誤差（`03` §4）。

### 7.5 E2a 分析

- 每個 block、每個 cell：sequence 總時間的中位數 $L_{cell,b}$。
- 配對比值 $L_{spawn}/L_{pool}$、$L_{direct}/L_{pool}$，依 §7.1–§7.3 彙整。
- 輔助線性估計 $\hat L(R) = S + R \cdot t + F$。〔釐清〕S、t、F 的來源：
  - **Counterpart**：每個 E2a cell 對應主矩陣中 dtype、executor、partition、P 都相同的 operator-scope 配置，也就是 `q-m1-<dtype>-direct-none-p1-op`、`q-m1-<dtype>-spawn-n-p4-op`、`q-m1-<dtype>-pool-n-p4-op`。Direct1 用 Direct／none／P1，**不是** P=4（主矩陣沒有 Direct P=4）。
  - S、t、F 都取自同一個 counterpart：S 是該配置的 `setup_total` 值，F 是 `teardown` 值（每個 session 各一列），t 是 timed 樣本的 session median。
  - **配對**：E2a block `b_k` 對應同一 campaign、同一 `binary_sha256`、同一 `platform_id` 的主矩陣 replicate `r_k` 的 `q-m1` session。這只是依序號配對，兩邊是不同的 process，所以實測與估計的差異只作描述，不計算 interval。
  - **缺漏**：以下情況把該 (cell, k) 標為 `missing_counterpart`：`r_k` 的 counterpart 缺失、`not_run`、`invalid`、valid timed 少於 10 個，或 `setup_total`／`teardown` 列無效。build 或平台不同時，標為 `mismatched_identity`。這兩種情況都不估計，也不以其他 session、其他 P 或其他 executor 代替。報告列出每個 cell 已配對與未配對的數量；E2a 的實測 $L_{cell,b}$ 照常報告。
  - checksum 成本另以 diagnostic 量測。報告實測與估計的差異。
- 〔C-08〕**不報告 break-even R 或任何外推的 crossover**（P §4.4：三個 R 只用於描述攤提趨勢）。PL v0.3 曾提供 break-even 公式；本契約依 P 不採用。

### 7.6 E3 Additive Null Model（P §4.4；LR R1）

對每個 session s、每個 (q-like, M, dtype)，策略 $p \in \{\text{Direct1}, \text{Pool-M-}P, \text{Pool-N-}P\}$，$P \in \{4, 8\}$（M=1 只有 N）：

| 量 | 定義 | 角色 |
|---|---|---|
| $C_p$, $O_p$ | compute 與 operator scope 的 session median | — |
| $B_C = C_1 - C_p$、$B_O = O_1 - O_p$ | 絕對收益（ns） | **主要分析** |
| $D_p = O_p - C_p$ | scope 差值；**不是純量化成本**（P §4.4） | **主要分析** |
| $\hat A = \mathrm{mean}_p D_p$ | 固定斜率 1 的擬合；**回報未截斷值**，若為負則先檢查 scope 與量測 | **主要分析** |
| $\hat A^+ = \max(0, \hat A)$、$r_p = D_p - \hat A^+$ | 受限擬合與每策略 residual（ns，並以 $O_p$ 的比例呈現） | **主要分析** |
| $D_p - D_1$ | Direct anchor | **主要分析** |
| $S_O$ 與 $S_C$ | 依 $S_O = 1/(f + (1-f)/S_C)$、$f = \hat A^+/(\hat A^+ + C_1)$ 的預測，與實測比較 | 描述 |
| $B_O/B_C$ | 轉移比例 | **輔助**：只有在 compute scope 的 $S_C$ interval 完全落在 [0.95, 1.05] 之外時才回報；否則標 `undefined/unstable`，只回報 $B_C$、$B_O$、$D_p - D_1$ |

統計規則（LR R1）：

1. 不確定度直接對 session 層級的配對量（$D_{p,s}$、$B_{C,s}$、$B_{O,s}$）做 block bootstrap，不從邊際變異推算；因為 $\mathrm{Var}(O-C) = \mathrm{Var}(O) + \mathrm{Var}(C) - 2\,\mathrm{Cov}(O,C)$，而共變異數的符號與大小未知。
2. 同一 session 的各策略共享 session 效應；$\hat A$ 的不確定度不會隨策略數以 $1/\sqrt{n}$ 縮小。
3. 模型「無法拒絕」不等於「已驗證」；不自由調整斜率去保住 null（PL v0.3）。
4. 若出現策略相關的 residual，先檢查數值、同步、scope、計時擾動、placement 與執行順序，再提出機制假說（P §4.4）。

### 7.7 不得做的事

1. 看到 pilot 或 formal 資料後才修改門檻、主要對照或 hypotheses。若有必要，另立 analysis version 並標為 exploratory。
2. 以 call 層級的 bootstrap 製造精確度。
3. 混合不同 CPU、node、build、placement policy 的 latency 成同一個 speedup。
4. 用 `runtime_empty_v1` 或 timer overhead 修正 latency。
5. 〔D-17〕在 P 規定的 6 個 sessions 之外追加 sessions；除非在任何 formal 資料產生前，由團隊明確決議並記入 CHANGELOG（PL v0.3 有「CV > 10% 可補一次」的規則，P 沒有；預設不採用）。
