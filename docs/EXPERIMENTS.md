# Experiments — 我們要量什麼、為什麼這樣量

本文件用直觀例子說明 RQ1–RQ3、各實驗（E0–E3）與 timing scope。**精確規則只在
[contracts/BENCHMARK.md](contracts/BENCHMARK.md)**（scope 起訖點、配置表、raw schema、統計方法）；
本文件只做導讀，兩者不一致時以契約為準。

## 1. 研究對象

$Y = XW$：$X$ 是 M×K、$W$ 是 K×N、$Y$ 是 M×N，row-major、dense、沒有 bias。M 可以想成一次處理的 token 數
（decode 時很小、prefill 時較大），(K, N) 來自 Transformer 的三種 linear layer：

| Family | (K, N) | 直覺 |
|---|---|---|
| q-like | (2048, 2048) | 方陣 |
| up-like | (2048, 8192) | 輸出很寬 |
| down-like | (8192, 2048) | reduction 很長 |

M ∈ {1, 8, 128}。兩種 datatype：

- **FP32**：直接以 float 計算。
- **W8A8**（symmetric per-tensor）：W 事先量化成 INT8；每次呼叫重新量化 X，INT8×INT8 以 INT32 累加，最後反量化回 FP32。

## 2. 三種處理變因

| 變因 | 選項 | 說明 |
|---|---|---|
| Partition | M 分工、N 分工 | 沿 output rows 或 output columns 靜態均分；每個 participant 完成自己 region 的全部 K |
| Executor | Direct（P=1）、Spawn/Join、Persistent Pool | P = caller + (P−1) workers；平行時 P ∈ {2, 4, 8} |
| Timing scope | compute、operator、sequence、empty | 見 §4 |

三種 Executor 呼叫**同一個 region kernel**，所以 Spawn 與 Pool 的差異只來自 thread lifecycle 與同步方式（[ARCHITECTURE.md §3](ARCHITECTURE.md)）。

## 3. 研究問題與實驗

| 實驗 | 回答 | 做法（直觀版） | 配置數 |
|---|---|---|---|
| **正確性與整合 gate（E0）** | 所有效能數據的前提 | 119 個 E0 test cases：coverage 不重疊、padded stride、FP32 對 FP64 reference 的容差、INT32 對 INT64 reference 完全相等、重複 dispatch、失敗清理、affinity 恢復、scope trace。**E0 沒通過的配置不進效能分析** | — |
| **Shape 與分工（E1，RQ1）** | 固定 Pool runtime，M 分工與 N 分工哪個 scaling 較好？與 shape 有何關係？ | 3 families × 3 M × 2 dtypes；每組含 Direct 與 Pool 的 M／N 分工 × P ∈ {2,4,8}（M=1 只用 N 分工） | 108 |
| **Worker lifecycle（E2，RQ2）** | 相同 P 與 placement，Pool 是否優於 Spawn？兩者相對 Direct 的收益 | q-like 的 3 M × 2 dtypes，補上與 E1 Pool 配對的 Spawn 配置 | 30（新增） |
| **有限次呼叫的成本攤提（E2a，RQ2）** | 把 setup 與 teardown 算進來後，只呼叫 R 次是否仍划算？ | q-like、M=1、N 分工；Direct1、Spawn4、Pool4；R ∈ {1, 16, 256}；量整段 `sequence_total_v1` | 18 cells（獨立於 164） |
| **Compute 到 operator 的收益轉移（E3，RQ3）** | 清零、量化、反量化等固定成本，怎麼稀釋 compute 的加速？ | q-like 的 3 M × 2 dtypes，以 compute scope 重量 Direct 與 Pool M／N（P ∈ {4,8}）；operator scope 的對照沿用 E1 | 26（新增） |

**164 個主配置** ＝ 108（E1）＋ 30（E2 新增）＋ 26（E3 新增）；其中 138 個量 operator scope、26 個量 compute scope。
可用 `python3 -B scripts/expand_matrix.py --check` 核對（輸出 `E1 108`、`E2_new 30`、`E3_new 26`、`main_total 164`、`E2a_cells 18`）。

每個實驗預先指定的**主要對照**（例如 E1：up-like 與 down-like、M=8、P=4，比較 $Q_f = T_{M,f}/T_{N,f}$）列在
[contracts/BENCHMARK.md](contracts/BENCHMARK.md) §3.6；其他曲線都屬 exploratory。

## 4. Timing scopes：timer 包住哪一段

以「W8A8、Pool、q-like、M=8、P=4」的一次 operator 呼叫為例：

```
               ┌─────────────────────────── operator_preallocated_v1 ───────────────────────────┐
 [計時外] ... │ zero(Acc) → scan max|X| → quantize X → [ run(I8 job) ] → s_XW → dequantize Acc→Y │ ... [計時外] validation
               └────────────────────────────────────────┬───────────────┬──────────────────────┘
                                                        └ compute_prequantized_v1 ┘
```

| Scope | 包含 | 用途 |
|---|---|---|
| `compute_prequantized_v1`（compute） | 只有 `executor.run(job)`：dispatch、各 region 的運算、完成同步；Spawn 的 create／pin／join 也在內 | 看 arithmetic 與 runtime 本身 |
| `operator_preallocated_v1`（operator） | 一次完整 operator：FP32 為清零＋run；W8A8 另含 scale scan、量化、scale 合成、反量化 | 使用者實際感受到的單次延遲 |
| `setup_v1`、`teardown_v1` | caller affinity、配置與 first-touch、weight 準備、plan、executor start；以及 stop、釋放、affinity 恢復 | 主矩陣每個配置都順便記錄 |
| `sequence_total_v1`（E2a） | 從保存 caller affinity 開始，經 setup、恰好 R 次 operator、最後 checksum，到 teardown 與 affinity 恢復 | 有限次呼叫的總成本 |
| `runtime_empty_v1` | 每個 participant 執行空 region 的 dispatch 成本 | 只作描述，**不得**從 operator median 相減 |

輸入產生、prepared weights、buffer 配置、validation、checksum、logging 都在單次 scope 的計時外（E2a 的最後 checksum 例外，依 Proposal 在內）。

**E3 的加法模型**（RQ3）：同一 shape 與 datatype 下，假設 $T_{operator}(d, p) = A_d + T_{compute}(d, p)$，$A_d \ge 0$ 不隨執行策略改變。
若 $A_d$ 很大，compute 的平行加速在 operator 層級就會被稀釋。偏離模型時先檢查數值、同步、scope、計時擾動與 placement，
再提出機制假說；$O - C$ 不是純量化成本。精確統計處理見 [contracts/BENCHMARK.md](contracts/BENCHMARK.md) §7.6。

## 5. 一次 campaign 長什麼樣子

| 單位 | 主矩陣 | E2a |
|---|---|---|
| Replicate／block | 6 個 replicates，每個 9 個 fresh processes（每個 (family, M) 一個 process block） | 6 個 blocks，各一個 fresh process |
| 每個配置 | 5 warmups ＋ 至少 10 timed samples；計時前後各一次 untimed validation | 每 cell 每 block 至少 3 個完整 sequences，無 warmup |
| 日期 | 6 個 replicates 分散在至少 3 個日期 | 同左 |
| 配對 | 同一 (family, M) 的 runtime／dtype／scope 在同一 process 內比較 | 同 block 內比較 |

統計：先取每個 session 的 median，再算 paired ratio 與幾何平均；95% session-block bootstrap 只作描述；
以 5% 作為工程門檻：bootstrap interval 全部高於 1.05 才記為收益、全部低於 0.95 才記為損失、全落在 [0.95, 1.05] 記為近似相當，其他為 unresolved（§7.3）。另外每個 replicate 有 1 個 diagnostic process 量 `runtime_empty_v1`（7 個配置，不計入 164）。

## 6. 四種執行模式

| Mode | 何時用 | 資料能不能用於結論 |
|---|---|---|
| `e0` | 正確性 gate | 只產生 pass／fail 與 lifecycle 證據 |
| `pilot` | E0 通過後，在候選平台試跑流程、估時間 | **不能**；也不能據此改研究門檻 |
| `diagnostic` | empty-job、setup 分解等描述性資料 | 只能描述，不能取代 formal |
| `formal` | 正式 campaign | 唯一能支持 RQ1–RQ3 結論的資料 |

正式實驗已完成，數據與分析結果見 [FINAL_RESULTS.md](FINAL_RESULTS.md)。

## 7. E4 — Real-model tensors

使用 Llama-3.2-1B-Instruct 的 Q、Up、Down projection
weights 和 activations，比較 matched synthetic 與 real-model
tensors 的 operator speedup 和 relative L2 error。

實驗使用 Direct 1T、Pool 4T/8T、FP32 和 W8A8，
固定 tensors 並進行三輪 timing measurements。

詳細設定見 [E4 README](../experiments/real-model-e4/README.md)。
