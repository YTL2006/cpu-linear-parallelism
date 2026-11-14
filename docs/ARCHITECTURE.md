# Architecture — 程式怎麼串起來

本文件說明 `cpulp` 函式庫與 benchmark runner **目前的實際結構**：每個型別的角色、一次呼叫的資料流、
三種 Executor 如何在相同 kernel 下公平比較，以及哪些部分已完成、哪些仍是 stub。
精確的簽章、前後條件與錯誤碼以 [contracts/API.md](contracts/API.md) 為準；數值規則以
[contracts/NUMERICAL.md](contracts/NUMERICAL.md) 為準。各設計取捨的原始理由（AD-01～AD-21）保存在
[decisions/ARCHITECTURE_DECISIONS.md](decisions/ARCHITECTURE_DECISIONS.md)。

## 1. 一句話架構

一個 **C++17 靜態函式庫**提供「矩陣視圖 → 分工計畫 → 共用 region kernel → 三種同步 Executor → FP32／W8A8
Operator」；**benchmark runner** `cpulp_bench` 在固定的 timing scope 內呼叫它並輸出逐筆 raw data；
**Python scripts**（只用標準函式庫）負責展開實驗配置、執行 campaign、驗證資料與 E0 gate。

```mermaid
flowchart LR
  subgraph LIB["cpulp（include/cpulp, src/）"]
    MV["MatrixView / Matrix<br/>matrix.hpp（B）"]
    PP["Region / PartitionPlan<br/>partition.hpp（B）"]
    CJ["ComputeJob<br/>compute_job.hpp（共用契約）"]
    K32["FP32 region kernel<br/>kernel_fp32.hpp（B）"]
    K8["INT8 region kernel<br/>kernel_i8.hpp（A）"]
    QZ["Quantization<br/>quantization.hpp（A）"]
    AF["CallerPlacement / affinity<br/>affinity.hpp（C）"]
    EX["Executor：Direct / Spawn / Pool<br/>executor.hpp（C；Spawn：A）"]
    OP["linear_fp32 / linear_w8a8<br/>linear_operator.hpp（A）"]
  end
  BENCH["cpulp_bench<br/>src/bench（A；sequence.cpp：C）"]
  PY["scripts/<br/>expand / campaign / validate / e0_gate"]
  MV --> PP --> CJ
  K32 --> CJ
  K8 --> CJ
  CJ --> EX
  AF --> EX
  QZ --> OP
  EX --> OP
  OP --> BENCH
  EX --> BENCH
  PY --> BENCH
```

括號內是該模組的主要實作者；header 的宣告由共用基礎設施（WP-0）先寫好，之後的修改走 CCR（見 [../CONTRIBUTING.md](../CONTRIBUTING.md)）。

## 2. 資料表示：MatrixView 與 PartitionPlan

| 型別 | 角色 | 重點 |
|---|---|---|
| `MatrixView<T>` | **借用（borrowed）**的 row-major 視圖：`data`、`rows`、`cols`、`ld` | `ld`（leading dimension，以元素計）可以大於 `cols`（padded）；Region 只改變起點，**永遠沿用全域 `ld`**，不能用 tile 寬度當 stride |
| `Matrix<T>` | **擁有（owning）** 64-byte 對齊 buffer 的物件；只能 move | `Matrix::allocate` 不拋例外；失敗時回傳 `Status`，`*out` 不變 |
| `Shape` | `{m, k, n}`：$X$ 是 M×K、$W$ 是 K×N、$Y$ 是 M×N | M 是 token 數（1、8、128），(K, N) 決定 family |
| `Region` | half-open 的輸出區塊 `[m_begin, m_end) × [n_begin, n_end)`；K 永遠是完整的 `[0, K)` | 每個輸出元素只由一個 participant 寫入並完成全部 K（不做 split-K） |
| `PartitionPlan` | 最多 `kMaxParticipants = 64` 個 Region 的固定陣列，加上 `kind`、`requested_p`、`active_p` | **Region 0 永遠給 caller**；不需要 runtime 配置記憶體 |

分工規則（`make_plan`，WP-B2）用一個例子說明：N 分工、N = 10、P = 4。基本寬度 10 / 4 = 2，餘數 2 分給前 2 個 participants：

```
region 0（caller）  n ∈ [0, 3)
region 1（worker 1）n ∈ [3, 6)
region 2（worker 2）n ∈ [6, 8)
region 3（worker 3）n ∈ [8, 10)
```

`active_p` 是實際參與的人數：M 分工取 `min(P, M)`、N 分工取 `min(P, N)`。所以 M = 1 時做 M 分工，`active_p` 只剩 1，
這不算多核 scaling（實驗只在 E0 測它）。Direct 使用 `kind = kNone`、P = 1、單一 Region。

## 3. ComputeJob、Kernel 與 Executor

### 3.1 公平比較的關鍵：同一個函式指標

```cpp
using RegionFn = void (*)(const void* ctx, const Region& region) noexcept;
struct ComputeJob { RegionFn fn; const void* ctx; const PartitionPlan* plan; JobKind kind; };
```

- `make_fp32_job`（B）與 `make_i8_job`（A）把 kernel 包成 `RegionFn`，`ctx` 指向 `Fp32RegionArgs`／`I8RegionArgs`（借用的 X、W、Y／Acc 視圖）。
- **Direct、Spawn、Pool 拿到的是同一個 `fn`**。它們只決定「誰、在什麼時候、用什麼同步方式」呼叫 `fn(ctx, regions[r])`，看不到 datatype。
  因此 RQ2 比較到的差異只來自 thread 管理，而不是運算程式碼不同。
- Kernel（`fp32_region_accumulate`、`i8_region_accumulate`）是 `void … noexcept` 的**累加** primitive：未 packing、
  compiler-vectorized 的 ikj 迴圈，不驗證、不配置、不上鎖、不拋例外。輸入檢查與清零都在 Operator 層完成。

### 3.2 一次 Executor 呼叫的生命週期

所有操作必須由同一個 thread 執行：也就是取得 `CallerPlacement`、並成功 `start()` Executor 的那個 thread（契約稱 owner thread；executor 在 `start()` 成功時記錄它）。
`start()` 成功之後，其他 thread 呼叫 `run()`／`stop()` 會得到 `kWrongThread`（`start()` 之前與失敗後的行為見 contracts/API.md C4.2）。

```
placement.acquire(map, P)     保存 caller 原 CPU mask → 驗證 CPU map → caller pin 到 map.cpu[0]
  （配置 buffer、準備 weights、make_plan）
make_executor(config) → executor->start(placement)
                              Pool：在這裡建立 P-1 個 workers，各自 pin 到 map.cpu[r]，全部 ready 才返回
executor->run(job) × R 次     caller 做 region 0；worker r 做 region r；全部完成才返回
executor->stop()              Pool：喚醒並 join 所有 workers
  （釋放 buffer、workspace、executor 物件）
placement.release()           恢復 caller 原 mask 並回讀
```

| | Direct（WP-C2a） | Spawn/Join（WP-C2b） | Persistent Pool（WP-C3） |
|---|---|---|---|
| `capacity` | 1 | P | P |
| `start()` | 只記錄 thread 與 map | 同 Direct | 建立 P−1 個 workers、pin、等全部 ready |
| 每次 `run()` | caller 直接呼叫 `fn` | 建立 `active_p−1` 個 threads → pin → start barrier → caller 做 region 0 → join | 發布 job（generation +1）→ 通知 workers → caller 做 region 0 → 等完成計數歸零 |
| 閒置時 | — | 沒有常駐 thread | mutex + condition variable 的 blocking wait（`blocking_condvar_v1`） |
| 計時差異 | 無同步成本 | thread 建立／pin／join 都在每次呼叫的計時內 | worker 建立屬 setup；每次呼叫只有喚醒與完成同步 |

`run()` 返回後，任何 worker 都不再引用 `job.ctx`、`job.plan` 或其中的 buffer；呼叫端可以安全地重用或釋放它們。
Pool 必須在解構前明確 `stop()`，在 Ready 狀態被解構會 `fail_stop`。完整狀態機與前置檢查順序見 [contracts/API.md](contracts/API.md) C4.2。

## 4. Operator：FP32 與 W8A8 的一次呼叫

Operator（WP-A3）把前後處理與 `Executor::run` 串成一次完整的 linear 呼叫。前後處理都由 caller **串行**執行，這是研究條件（RQ3 要量的就是它們的成本）。

```
FP32  linear_fp32
  zero(Y) ─► run(make_fp32_job)  ────────────────────────────────────────────► Y
           └──────────── compute_prequantized_v1 只量這一段 ────┘

W8A8  linear_w8a8
  zero(Acc) ─► scan max|X|（含 finite 檢查）─► s_X ─► quantize X→Xq
            ─► run(make_i8_job)  ─► s_XW = s_X · s_W ─► dequantize Acc→Y
                └ compute_prequantized_v1 ┘
  └──────────────────────────── operator_preallocated_v1 量整段 ─────────────────────────┘
```

| 階段 | 何時做 | 是否在 operator timer 內 |
|---|---|---|
| W 的量化（`prepare_w8a8_weights`，得到 `wq`、`s_W`） | setup，每個配置一次 | 否（屬 `setup_v1`） |
| Workspace（`xq`、`acc`）配置與 first-touch | setup | 否 |
| Y／Acc 清零、X 的 scale scan 與量化、dequantization | 每次呼叫 | **是** |
| Validation、checksum、logging | 計時外 | 否 |

數值規則（例：scale 用 `max/127.0f` 的 float 除法、量化用 `std::round(x / s)`、**禁止**改用乘倒數、FP32 禁止 FMA 與 reassociation）
全部在 [contracts/NUMERICAL.md](contracts/NUMERICAL.md)；誰負責哪一步的切分表在該文件 §6。

## 5. Benchmark runner 與 scripts

```
configs/matrix_v1.json ──expand_matrix.py──► configs/generated/main_matrix_v1.tsv（164 列）
                                             configs/generated/e2a_cells_v1.tsv  （18 列）
                                                   │
run_campaign.py ──（每個 process block 啟動一次 fresh process）──► cpulp_bench
                                                   │  timing scopes 只在 src/bench/scopes.cpp 讀 timer
                                                   ▼
          $CPULP_ARTIFACTS_ROOT/…：raw CSV、manifest JSON、placement JSONL（checkout 之外）
                                                   │
                validate_raw.py ──► import_results.py ──► results/（由 A 審查後 commit）──► analysis/
```

- `cpulp_bench` 讀 TSV（C++ 端不解析 JSON），依 scope 計時，寫出 `raw_v1` CSV 與 manifest。E2a 的 `sequence_total_v1` 由 `src/bench/sequence.cpp`（WP-C5）負責。
- 正確性 gate：每個 E0 test 寫一份 case record；`scripts/e0_gate.py` 把六個 presets 的紀錄組成一個 E0 evidence group，並綁定正式量測用的 binary SHA-256。
- 正式量測只能經由 `run_campaign.py --mode formal`，它先執行 `formal_preflight.py`（乾淨的 Git tree、E0 PASS、stub 數為 0、凍結的配置雜湊等）。
- Build identity 分三層：`source_rev`（Git commit 與 `source_tree_sha256`）、`build_variant_id`（compiler 與 flags）、`binary_sha256`。定義見 [process/BUILD_AND_WORKFLOW.md](process/BUILD_AND_WORKFLOW.md) §5。

## 6. 目前完成度

「Stub 數」來自 `check_stubs.py --list`（`dev-debug`，共 69 個）。Stub 被呼叫時回傳 `kNotImplemented`（`CPULP_STATUS_STUB`）或以 exit 77 結束（`CPULP_STUB`），所以不會產生假的 PASS。

| 區域 | 檔案 | 狀態 | Stub 數 | WP |
|---|---|---|---|---|
| Status、錯誤碼、`fail_stop` | `src/core/status.cpp` | 已實作 | 0 | WP-0 |
| `validate_job` | `src/core/compute_job.cpp` | stub | 1 | WP-0 |
| Matrix | `src/core/matrix.cpp` | stub | 16 | WP-B1 |
| Partition | `src/core/partition.cpp` | stub | 2 | WP-B2 |
| FP32 kernel ＋ `make_fp32_job` | `src/kernels/fp32_region.cpp` | stub | 2 | WP-B3 |
| INT8 kernel ＋ `make_i8_job` | `src/kernels/i8_region.cpp` | stub | 2 | WP-A2 |
| Quantization | `src/quant/quantization.cpp` | stub | 6 | WP-A1 |
| Operator | `src/operator/linear_operator.cpp` | stub | 6 | WP-A3 |
| Affinity、CallerPlacement | `src/runtime/affinity_linux.cpp` | stub | 15 | WP-C1 |
| Executor 基底、worker 啟動、Direct、empty job、fault injection | `src/runtime/{executor,worker_start,direct,empty_job,fault_injection}.cpp` | stub | 1+1+1+1+6 | WP-C2a |
| Spawn／Pool | `src/runtime/spawn.cpp`、`pool.cpp` | stub | 1／1 | WP-C2b（A）／WP-C3（C） |
| E2a sequence driver | `src/bench/sequence.cpp` | stub | 1 | WP-C5 |
| Oracles | `tests/reference/{fp64_gemm,int64_gemm,quant_reference,fp32_tolerance}.cpp` | stub | 1／1／3／1 | WP-A4／WP-B4 |
| Benchmark runner（CLI、TSV、timing、raw／manifest writer、SHA-256、scope 流程骨架） | `src/bench/*`（`sequence.*` 除外） | 已實作 | 0 | WP-0 |
| Test harness、GuardedMatrix、ProbeJob、Watchdog、scope trace | `tests/support/*` | 已實作 | 0 | WP-0 |
| Scripts（展開、order、campaign、validate、E0 gate、preflight、import、stub／clean 檢查） | `scripts/*` | 已實作 | — | WP-0 |
| 分析 | `analysis/` | 尚未開始 | — | WP-A5／B5／C5 |

## 7. 貫穿全專案的設計原則

| 原則 | 理由 | 規格位置 |
|---|---|---|
| Library 不拋例外，回傳 `Status`；無法證明 threads 已停止時 `fail_stop()` | 錯誤不會在 worker 中消失，也不會釋放仍被使用的 buffer | API.md C0、C4.2 |
| Kernel／`RegionFn` 不配置、不上鎖、不等待 | 熱迴圈只做運算；同步成本只屬於 Executor | API.md C3 |
| `run()`、Operator 呼叫中不配置記憶體（Spawn 建立 OS thread 除外） | 讓計時只含研究要比較的成本 | API.md C4.2、C5 |
| `-ffp-contract=off -fno-fast-math`；禁止 `-march=native`、`-mfma`、`-flto` | 數值結果可重現、可與 reference 比對 | BUILD_AND_WORKFLOW.md §2 |
| 不手寫 intrinsics；不使用 BLIS／gemmlowp／oneDNN | Proposal 規定比較的是同一個 compiler-vectorized backend | NUMERICAL.md、DECISIONS.md F-10、F-19 |
| 不引入第三方套件 | 任何 Linux（含 HPC）都能 build 與跑 gate | BUILD_AND_WORKFLOW.md §4 |
