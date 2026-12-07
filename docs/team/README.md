# Team Guide — 三人共用的專題導讀

本文件為 2026-11-14 開發階段的團隊導讀與分工紀錄。最終實作與實驗結果見 [FINAL_RESULTS.md](../FINAL_RESULTS.md)。

這份文件給 A、B、C 三位成員在開工前一起讀：我們在算什麼、程式怎麼串起來、實驗量什麼、目前完成到哪裡。
讀完之後，各自打開自己的作業說明：

| 成員 | 作業說明 | 研究問題 | 第一個要打開的檔案 |
|---|---|---|---|
| 李彥霆 (A) | [A_SPEC.md](A_SPEC.md) | RQ3（compute → operator 的收益轉移） | `tests/reference/fp64_gemm.hpp`、`src/quant/quantization.cpp` |
| 余青澔 (B) | [B_SPEC.md](B_SPEC.md) | RQ1（shape 相依的分工效益） | `include/cpulp/matrix.hpp` → `src/core/matrix.cpp` |
| 曹錸森 (C) | [C_SPEC.md](C_SPEC.md) | RQ2（worker lifecycle 與 setup 攤提） | `include/cpulp/affinity.hpp` → `src/runtime/affinity_linux.cpp` |

> 這些說明是**導讀**。精確規則只在四份契約：[API](../contracts/API.md)、[NUMERICAL](../contracts/NUMERICAL.md)、
> [BENCHMARK](../contracts/BENCHMARK.md)、[E0_TESTS](../contracts/E0_TESTS.md)，以及 [M1_CONTRACT_ERRATA](../decisions/M1_CONTRACT_ERRATA.md)
> 中標為 ACCEPTED 的項目。兩者不一致時以契約為準，並請回報給 A 修正本文件。Contract v1.0 **尚未凍結**；目前有效的是
> Phase 1 核准的 Starter-development 規格。

---

## 1. 我們在算什麼：$Y = XW$

```
        K                    N                     N
   ┌─────────┐          ┌─────────┐           ┌─────────┐
 M │    X    │   ×    K │    W    │   =     M │    Y    │
   └─────────┘          └─────────┘           └─────────┘
   activation           weight                output
   M×K                  K×N                   M×N
```

- 全部 **row-major、dense、沒有 bias**。元素 `(i, j)` 在 `data[i*ld + j]`；`ld`（leading dimension）以元素計，`ld >= cols`。
- 這是 CPU 上 Transformer 的一個 linear layer：每個 token 是 X 的一列。M 是一次處理的 token 數：
  - **M = 1**：decode（一次生成一個 token）。輸出只有一列，能平行的只有 N 方向。
  - **M = 8**：小 batch。
  - **M = 128**：prefill 或較大 batch。
- (K, N) 來自三種 layer：

| Family | (K, N) | 直覺 | FP32 的 W 大小 |
|---|---|---|---|
| q-like | (2048, 2048) | 方陣 | 16 MiB |
| up-like | (2048, 8192) | 輸出很寬 | 64 MiB |
| down-like | (8192, 2048) | reduction 很長 | 64 MiB |

（W 大小 = K·N·4 bytes，DERIVED。）

### FP32 與 W8A8

| | FP32（`fp32_ikj_v1`） | W8A8（`symmetric_w8a8_tensor_v1`） |
|---|---|---|
| X | FP32，直接用 | **每次呼叫**掃描完整 X 算 `scale_x`，量化成 INT8（在 operator timer 內） |
| W | FP32，借用 | **setup 一次**：`prepare_w8a8_weights` 算 `scale_w` 並量化成 INT8（不在單次 operator timer 內；在 `sequence_total_v1` 內） |
| 乘加 | float × float，k 遞增，無 FMA | int8 × int8 → int32 累加，必須與 INT64 reference **完全相等** |
| 輸出 | Y 直接是 FP32 | `y = float(acc) * float(scale_x * scale_w)` |
| 誰寫 | kernel：B；operator：A | 量化、INT8 kernel、operator：A；參考量化器與 INT64 oracle：B |

Oracle 一律由**非主要實作者**撰寫：FP64 reference 由 A 寫給 B 用；INT64 reference、參考量化器、容差工具由 B 寫給 A 用（[NUMERICAL §6](../contracts/NUMERICAL.md)）。

---

## 2. 程式怎麼串起來

先看呼叫方向：**benchmark 呼叫 operator，operator 呼叫 executor，executor 叫每個 participant 執行同一個 `RegionFn`，`RegionFn` 再呼叫 kernel。**

```
setup（計時外）
  MatrixView / Matrix（B）── make_plan(shape, kind, P) ──► PartitionPlan（B）：regions[0..active_p)
  CallerPlacement.acquire（C）── make_executor + start(placement)（C；Spawn 由 A）

每次 operator 呼叫（operator_preallocated_v1 的 timer 包住整段）
  cpulp_bench（src/bench/scopes.cpp 讀 timer）
     │ 呼叫
     ▼
  linear_fp32 / linear_w8a8（A，Operator）
     │ 1. 清零 Y（FP32）或 Acc（W8A8）
     │ 2. W8A8：掃描 max|X|（含 finite 檢查）→ scale_x → 量化 X → xq
     │ 3. job = make_fp32_job(&args, &plan)（B）或 make_i8_job(&args, &plan)（A）
     │ 4. executor.run(job, &info) ─────────────────► Executor（Direct｜Spawn｜Pool）
     │                                                  caller   ：job.fn(job.ctx, plan.regions[0])
     │                                                  worker r ：job.fn(job.ctx, plan.regions[r])
     │                                                               │（RegionFn trampoline）
     │                                                               ▼
     │                                                  fp32_region_accumulate（B）
     │                                                  i8_region_accumulate（A）
     │    ◄──────────────── run() 在所有 region 完成後才返回；之後沒有 thread 再碰 job ─┘
     │ 5. W8A8：combine_scales → dequantize(acc → y)（含同一趟的 finite 判斷）
     ▼
   Y
```

| 型別／函式 | 角色 | Header | 主要實作者 |
|---|---|---|---|
| `MatrixView<T>`、`Matrix<T>`、`Shape` | 借用的視圖、擁有的 64-byte 對齊 buffer、`{m, k, n}` | `include/cpulp/matrix.hpp` | B（WP-B1） |
| `Region`、`PartitionPlan`、`make_plan` | 誰負責哪一塊輸出 | `include/cpulp/partition.hpp` | B（WP-B2） |
| `RegionFn`、`ComputeJob`、`validate_job` | 「函式指標 + 借用 context + plan」 | `include/cpulp/compute_job.hpp` | 宣告 A；`validate_job` A；factories：B／A／C |
| `fp32_region_accumulate`、`make_fp32_job` | FP32 kernel | `include/cpulp/kernel_fp32.hpp` | B（WP-B3） |
| `i8_region_accumulate`、`make_i8_job` | INT8 kernel | `include/cpulp/kernel_i8.hpp` | A（WP-A2） |
| quantization 六個函式 | scale、量化、反量化、K 上界 | `include/cpulp/quantization.hpp` | A（WP-A1） |
| `CallerPlacement`、affinity 函式 | caller 的 CPU mask 保存／pin／恢復 | `include/cpulp/affinity.hpp` | C（WP-C1） |
| `Executor`、`make_executor` | Direct、Spawn/Join、Persistent Pool | `include/cpulp/executor.hpp` | C（Direct、基底、Pool）；**Spawn：A（WP-C2b），C 審查** |
| `linear_fp32`、`linear_w8a8` 等 | Operator | `include/cpulp/linear_operator.hpp` | A（WP-A3） |

**為什麼三種 executor 的比較是公平的**：Direct、Spawn、Pool 拿到的是**同一個** `job.fn`。它們只決定「誰、何時、用什麼同步」呼叫
`fn(ctx, regions[r])`，看不到 datatype。所以 RQ2 量到的差異只來自 thread 管理，不是運算程式不同（[ARCHITECTURE §3.1](../ARCHITECTURE.md)）。

### 2.1 P、`requested_p`、`active_p` 與 region

- **P 包含 caller**：P = caller + (P−1) 個 workers。沒有專門的 coordinator thread。Region 0 永遠由 caller 執行，worker r 執行 region r。
- `requested_p` 是要求的人數；`active_p` 是實際參與人數：M 分工取 `min(P, M)`，N 分工取 `min(P, N)`，Direct（`kNone`）為 1。
- Region 是 half-open 的輸出區塊 `[m_begin, m_end) × [n_begin, n_end)`。**每個 region 都做完整的 K**（不做 split-K），所以每個輸出元素只由一個 participant 寫入。
- 分工規則：長度 L 切給 a = active_p 人，前 `L % a` 人各多 1。例：N 分工、N = 10、P = 4 → `[0,3) [3,6) [6,8) [8,10)`。

**為什麼 M = 1 不能用 M 分工做 P > 1**：M 分工沿輸出的列切。M = 1 只有一列，所以 `active_p = min(P, 1) = 1`，
只有 caller 在做事，Spawn 不建立 thread、Pool 的 workers 也不碰 job。這叫退化控制，只在 E0 測（E0-U-PLAN-04、E0-I-M1-01），
實驗矩陣裡 M = 1 只用 N 分工。

### 2.2 三種 Executor 不是可以互換的 baseline

| | Direct（P = 1） | Spawn/Join（P > 1） | Persistent Pool（P > 1） |
|---|---|---|---|
| `capacity` | 1 | P | P |
| `start()` | 記錄 owner thread 與 map | 同 Direct，不建 thread | 建立 P−1 個 workers、各自 pin、全部 ready 才返回 |
| 每次 `run()` | caller 自己做 region 0 | 建立 `active_p−1` 個 threads → 各自 pin 並回讀 → start barrier → caller 做 region 0 → join | 發布 job（generation +1）→ 通知 workers → caller 做 region 0 → 等完成 |
| worker 建立／停止成本落在哪 | 沒有 | **每次呼叫的 timer 內** | `start()`（`setup_v1`）與 `stop()`（`teardown_v1`） |
| 閒置時 | — | 沒有常駐 thread | mutex + condition variable 的 blocking wait |

所以：

- Speedup 一律以 **Direct1**（P = 1）為分母：$S = T_{Direct1}/T_p$，同 dtype、同 scope（[BENCHMARK §7.4](../contracts/BENCHMARK.md)）。主矩陣**沒有** Direct P = 4。
- Spawn 的單次延遲**包含**建立、pin、join threads；Pool 的單次延遲**不包含** worker 建立。單看單次延遲比較兩者，等於忽略了 Pool 的 setup 成本，這正是 E2a 存在的原因。
- 「P = 4 的 Spawn」和「P = 4 的 Pool」用同一個 plan、同一個 kernel、同一份 CPU map；不同的只有 lifecycle。

---

## 3. 實驗：RQ1–RQ3、E0–E3

| 實驗 | 回答 | 配置 | 主要負責 |
|---|---|---|---|
| **E0** 正確性與整合 gate | 所有效能資料的前提 | **119 個 E0 test IDs**（另有 15 個 `SUPPORT-*` 基礎設施測試，共 134 個 CTest tests）。這些是**正確性測試，不是實驗配置** | 三人 |
| **E1**（RQ1） | 固定 Pool，M 分工與 N 分工哪個 scaling 好？與 shape 有何關係？ | 108 | 余青澔 (B) |
| **E2**（RQ2） | 相同 P 與 placement，Pool 是否優於 Spawn？ | 新增 30 個 Spawn 配置 | 曹錸森 (C) |
| **E2a**（RQ2） | 把 setup／teardown 算進來，只呼叫 R 次是否仍划算？ | 18 cells（獨立於 164）：q-like、M = 1、N 分工；Direct1、Spawn4、Pool4；R ∈ {1, 16, 256}；2 dtypes | 曹錸森 (C) |
| **E3**（RQ3） | 清零、量化、反量化等固定成本如何稀釋 compute 的加速？ | 新增 26 個 compute-scope 配置 | 李彥霆 (A) |

**164 個主配置** = 108 + 30 + 26（138 個 operator scope、26 個 compute scope）；另外 **18 個 E2a cells**。
每個 replicate 另有 1 個 diagnostic process 量 `runtime_empty_v1`（7 個配置），不計入 164。核對命令：

```bash
python3 -B scripts/expand_matrix.py --check
```

**實驗可能沒有加速，甚至變慢。** 例如 M = 1 時每個 worker 的工作很少，Spawn 每次建立 threads 的成本可能比省下的運算還多；
W8A8 的量化與反量化是 caller 串行做的，可能吃掉大部分 compute 的加速。我們預先寫下的是**可能的機制與要比較的量**，
不是預定的贏家。結果以 5% 工程門檻分成收益、損失、近似相當、unresolved 四類（[BENCHMARK §7.3](../contracts/BENCHMARK.md)），
四種都是合法的結論。

---

## 4. Timer 包住哪一段

以 W8A8、Pool、q-like、M = 8、P = 4 的一次 operator 呼叫為例：

```
               ┌──────────────────────── operator_preallocated_v1 ────────────────────────┐
 [計時外] ...  │ zero(Acc) → scan max|X| → quantize X → [ run(I8 job) ] → combine → dequant │ ... [計時外] validation
               └──────────────────────────────────────────┬─────────────┬─────────────────┘
                                                          └ compute_prequantized_v1 ┘
```

| Scope | Timer 起點（緊接其前） | Timer 終點（緊接其後） | 包含 | 不包含 |
|---|---|---|---|---|
| `compute_prequantized_v1` | `executor.run(job)` | `run()` 返回 | dispatch、各 region 的運算、完成同步；Spawn 的 create／pin／barrier／join | 清零、X 量化（在每次呼叫**前**、計時外重做）、W 準備、dequant、validation |
| `operator_preallocated_v1` | `linear_fp32()`／`linear_w8a8()` | 函式返回 | FP32：清零 + run。W8A8：清零、scale scan、量化、run、scale 合成、反量化（含 finite 判斷）；O(1) 檢查；Spawn 的 thread 成本 | 輸入產生、prepared weights、buffer 配置、plan、caller affinity、executor start、validation、checksum、logging |
| `setup_v1`／`teardown_v1` | 各 setup 元件；`stop()` 前 | 各元件；`placement.release()` 後 | caller affinity、配置與 first-touch、weight 準備、plan、executor start；stop、釋放、affinity 恢復 | 單次 operator |
| `sequence_total_v1`（E2a） | `placement.acquire()` 前 | `placement.release()` 返回後 | Q1–Q10：affinity、配置、weight 準備、plan、executor start、**恰好 R 次** operator、最後的 checksum、stop、釋放、affinity 恢復 | FP32 X、W 的產生與 finite 檢查；reference validation（另以 untimed replay） |
| `runtime_empty_v1` | `run(empty_job)` | 返回 | 每個 participant 執行空 region 的 dispatch 成本 | 只作描述，**不得**從 operator median 相減 |

精確定義在 [BENCHMARK §2](../contracts/BENCHMARK.md)。

**為什麼 RQ3 的 $O - C$ 不等於純量化成本**：$D_p = O_p - C_p$ 是兩個不同 scope 的 session median 相減。

1. 它包含所有 operator 才有的工作：FP32 也有清零；W8A8 另含清零、scale scan、量化、scale 合成、反量化、O(1) 檢查。
2. 兩個 scope 開始時的 cache 狀態不同。Compute scope 每次呼叫前在計時外重做清零（與量化），是為了讓狀態接近，但不能保證相同（D-39）。
3. 兩個 median 來自不同的樣本，$\mathrm{Var}(O - C)$ 還含共變異數，所以不確定度要直接對 session 層級的 $D_{p,s}$ 做 bootstrap（[BENCHMARK §7.6](../contracts/BENCHMARK.md)）。

**Pilot 不等於 formal**：pilot 只檢查工具、時間預算與穩定性，**不能**用於結論，也不能據此修改門檻。只有 formal campaign
（`run_campaign.py --mode formal`，需先通過 E0 gate 與 preflight）的資料能支持 RQ1–RQ3。

---

## 5. 目前狀態（2026-11-14）

| 項目 | 狀態 |
|---|---|
| Public headers、CMake／CTest、test harness、benchmark runner 骨架、scripts、實驗配置 | 可用（Starter，WP-0） |
| Matrix、Partition、FP32／INT8 kernel、Quantization、Operator、Affinity、Executors、E2a driver、oracles | **stub**：`dev-debug` 共 69 個 stub（`check_stubs.py`）；呼叫時回傳 `kNotImplemented` 或以 exit 77 結束 |
| `ctest --preset dev-debug` | 134 tests：33 PASS（Starter 自己的 E0 cases 與 `SUPPORT-*`）、101 NOT_RUN（CTest 顯示 *Skipped*）、0 FAIL |
| Genuine E0 gate | **FAIL**（預期：仍有 stub 與 NOT_RUN） |
| Pilot、formal 資料 | 沒有任何量測結果 |

- 33 個 PASS 都**不是**研究核心的正確性證據：`E0-U-GATE-*`、`E0-U-STUB-*` 是 gate／stub 檢查工具在合成 fixture 上的負面測試（FIXTURE PASS）。
- NOT_RUN（exit 77）**永遠不是 PASS**。CTest 摘要行的「100% tests passed」只計算真的執行的 tests。
- 33／101 是**目前 Starter** 的數字，只用來確認你的 build 和大家一樣；你開始實作後，數字會改變，而且第一步通常是從 Skipped 變成 Failed（代表 case 真的跑了）。

```bash
export CPULP_ARTIFACTS_ROOT="$HOME/cpulp-artifacts"
cmake --preset dev-debug
cmake --build --preset dev-debug -j
ctest --preset dev-debug
```

（在 repo 根目錄執行；`CPULP_ARTIFACTS_ROOT` 必須是 checkout 之外的絕對路徑，詳見 [GETTING_STARTED](../GETTING_STARTED.md)。）

---

## 6. 分工一覽（2026-11-14）

| 成員 | 工作包（主要實作者） | Reviewer |
|---|---|---|
| 李彥霆 (A) | WP-A1 Quantization、WP-A2 INT8 kernel、WP-A3 Operator、WP-A4 FP64 reference、WP-A5 RQ3 分析、`validate_job`、**Spawn/Join Executor（WP-C2b；primary implementer A）**；之後協調 runner Phase 2（W1–W7）與整合 | A1／A2／A4／A5：B；A3：C；`validate_job`：B、C；**WP-C2b：C** |
| 余青澔 (B) | WP-B1 Matrix and views、WP-B2 Partition、WP-B3 FP32 kernel、WP-B4 獨立 oracles、WP-B5 分析核心與 RQ1 | 主要為 A；B5：C |
| 曹錸森 (C) | WP-C1 Affinity、WP-C2a Executor 基底＋Direct＋worker 啟動 helper＋fault hooks、WP-C3 Persistent Pool、WP-C4 壓力與跨 executor 整合測試、WP-C5 E2a 與 RQ2 | 主要為 A；Pool 另加 B；RQ2 分析：B |

- **WP 代號不是永久的人員指派**。Spawn/Join 保留歷史代號 WP-C2b（避免全域改名），2026-11-14 起由 A 實作、C 審查。
- A 的份量刻意比較重；這不是量化後的平衡。C 的 Pool 與失敗清理仍是全專題最難、最獨立的同步工程。
- 成員之間可以互相諮詢，但每份實作與每次審查都只有一位負責人。檔案層級的權威對應是 [MODULE_RESPONSIBILITIES.tsv](../MODULE_RESPONSIBILITIES.tsv)：

```bash
python3 -B scripts/check_responsibilities.py --render
```

- 程式碼裡的 `owner_thread()`、「owner thread」是 C++ 技術語意（誰取得 placement、誰能呼叫 `run`／`stop`），和人員分工無關。
- Executor 的人員分工以 TSV 為準：C 負責基底／Direct／Pool，A 負責 Spawn/Join（WP-C2b），C 審查 Spawn；`WP-C2b` 是歷史工作包代號，不代表由 C 實作。

---

## 7. 契約索引

| 我想查… | 去哪裡 |
|---|---|
| 某個函式的簽章、前後條件、錯誤碼 | [API.md](../contracts/API.md) C0–C6 |
| 量化公式、FP32 容差、INT32 上界、誰負責哪一步 | [NUMERICAL.md](../contracts/NUMERICAL.md) §2、§3、§6 |
| Timer 起訖點、配置數、raw schema、統計方法 | [BENCHMARK.md](../contracts/BENCHMARK.md) §2、§3、§5、§7 |
| 每個 E0 ID 要測什麼、gate 規則 | [E0_TESTS.md](../contracts/E0_TESTS.md) §3–§7 |
| 工作包的前置條件與驗收 | [WORK_PACKAGES.md](../process/WORK_PACKAGES.md) |
| Build flags、presets、交付流程 | [BUILD_AND_WORKFLOW.md](../process/BUILD_AND_WORKFLOW.md)、[CONTRIBUTING.md](../../CONTRIBUTING.md) |
| 代號 | [GLOSSARY.md](../GLOSSARY.md) |
