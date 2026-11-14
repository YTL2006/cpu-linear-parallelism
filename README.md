# cpu-linear-parallelism

**When Does CPU Parallelism Pay? A Controlled Study of FP32 and W8A8 Linear Operators**

NYCU Parallel Programming（Fall 2026）三人期末專題。我們以 C++17 + Pthreads 實作一個小型 CPU GEMM
函式庫 `cpulp`，在**同一份 arithmetic kernel** 下比較不同的分工方式與 thread lifecycle，回答
「在 CPU 上把 $Y = XW$ 平行化，什麼時候真的划算」。

## 研究問題

| RQ | 問題 | 主要變因 | 實驗 |
|---|---|---|---|
| **RQ1** 形狀相依的分工效益 | 固定 kernel、Pool runtime 與 timing scope，沿 M（output rows）或 N（output columns）切分，哪一種 scaling 較好？與 shape 有何關係？ | Partition（M／N）、shape、P | E1 |
| **RQ2** Worker lifecycle 與 setup 攤提 | 相同 P、arithmetic 與 CPU placement 下，Persistent Pool 是否優於每次建立 threads 的 Spawn/Join？算入 setup 與 teardown 後，有限次呼叫是否仍划算？ | Executor（Direct／Spawn／Pool）、呼叫次數 R | E2、E2a |
| **RQ3** 從 compute 到 operator 的收益轉移 | Output 初始化、activation quantization、dequantization 等固定成本，如何稀釋 compute 部分的加速？FP32 與 W8A8 有何不同？ | Datatype、timing scope | E3 |

實驗設計（164 個主配置＋18 個 E2a cells）的白話說明見 [docs/EXPERIMENTS.md](docs/EXPERIMENTS.md)。

## 目前狀態

> 開發版 Starter（歷史版本：M1-R2P1，整合於 `a26b459`）。基礎設施可用，**研究核心尚未實作**。

| 部分 | 狀態 |
|---|---|
| Public API 宣告、CMake／CTest、benchmark runner 管線、實驗配置、E0 測試框架 | ✅ 可用 |
| Matrix／Partition／FP32 kernel（B）、Affinity／Executor 基底／Direct／Pool（C）、Quantization／INT8 kernel／Operator／Spawn（A） | ⬜ stub（呼叫時回傳 `kNotImplemented` 或以 exit 77 結束） |
| `ctest --preset dev-debug` | 134 tests：33 PASS（Starter 自己的 E0 cases 與 `SUPPORT-*`）、101 **NOT_RUN**（CTest 顯示 *Skipped*） |
| Genuine E0 gate | **FAIL**（預期：仍有 stub 與 NOT_RUN） |
| Formal benchmark | 尚未就緒；沒有任何正式量測資料 |

CTest 摘要行「100% tests passed」只計算有執行的 tests；Skipped／NOT_RUN 不是 PASS。

## 快速開始

需要 Linux x86-64、GCC ≥ 11、CMake ≥ 3.21、Python ≥ 3.8（`scripts/` 只用標準函式庫）。

```bash
git clone https://github.com/YTL2006/cpu-linear-parallelism.git
cd cpu-linear-parallelism
export CPULP_ARTIFACTS_ROOT=$HOME/cpulp-artifacts   # 測試輸出放在 checkout 之外
cmake --preset dev-debug
cmake --build --preset dev-debug -j
ctest --preset dev-debug                            # 預期：33 passed, 101 skipped
ctest --preset dev-debug -R '^E0-U-MAT-'            # 只跑自己模組的 tests（例：Matrix）
```

完整的入門步驟、各模組的測試指令與常見問題：[docs/GETTING_STARTED.md](docs/GETTING_STARTED.md)。

## 模組與資料流

```
MatrixView ──► PartitionPlan（Region 0..P-1）──► ComputeJob（RegionFn + args + plan）
                                                     │
                       FP32 / INT8 region kernel ◄───┤  同一個 RegionFn 給三種 Executor
                                                     ▼
                         Executor：Direct｜Spawn/Join｜Persistent Pool
                         （caller 做 region 0，worker r 做 region r）
                                                     ▲
 linear_fp32 / linear_w8a8（Operator：清零、量化、run、反量化）
                                                     ▲
                    cpulp_bench（timing scopes、raw CSV、manifest）
```

詳細說明：[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

## 分工

| 成員 | 研究問題 | 負責模組（主要實作者） | 第一個要讀的檔案 |
|---|---|---|---|
| **A** | RQ3 | W8A8 Quantization（WP-A1）、INT8 Region Kernel（WP-A2）、Operator 整合（WP-A3）、FP64 Reference（WP-A4）、RQ3 分析（WP-A5）、Spawn/Join Executor（WP-C2b；C 審查）；共用基礎設施（WP-0）與契約／整合協調 | `include/cpulp/quantization.hpp` → `src/quant/quantization.cpp` |
| **B** | RQ1 | Matrix and Views（WP-B1）、Partition Planner（WP-B2）、FP32 Region Kernel（WP-B3）、獨立 Oracles（WP-B4）、分析核心（WP-B5） | `include/cpulp/matrix.hpp` → `src/core/matrix.cpp` |
| **C** | RQ2 | Affinity + CallerPlacement（WP-C1）、Executor 基底 + Direct + worker 啟動 helper（WP-C2a）、Persistent Pool（WP-C3）、Runtime 壓力測試與跨 Executor 整合測試（WP-C4）、E2a Sequence（WP-C5）；審查 A 的 Spawn | `include/cpulp/executor.hpp` → `src/runtime/direct.cpp` |

每個 WP 由另一位成員審查。WP 代號（例如 WP-C2b）是工作內容的歷史編號，不是永久的人員指派。
**每位成員的作業說明（homework-style spec）：[docs/team/README.md](docs/team/README.md)**，以及 [A](docs/team/A_SPEC.md)、[B](docs/team/B_SPEC.md)、[C](docs/team/C_SPEC.md)。
檔案層級的對應以 [`docs/MODULE_RESPONSIBILITIES.tsv`](docs/MODULE_RESPONSIBILITIES.tsv) 為準，
可用 `python3 -B scripts/check_responsibilities.py --render` 列出；協作流程見 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 文件導覽

| 我想… | 讀這份 |
|---|---|
| 知道自己要做什麼（A／B／C 作業說明） | [docs/team/README.md](docs/team/README.md) |
| 開始寫程式 | [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) |
| 理解程式架構 | [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) |
| 理解實驗與 RQ | [docs/EXPERIMENTS.md](docs/EXPERIMENTS.md) |
| 查 API、數值、benchmark、E0 的精確規則 | [docs/contracts/](docs/contracts/)（索引見 [docs/README.md](docs/README.md)） |
| 了解分工、分支與審查方式 | [CONTRIBUTING.md](CONTRIBUTING.md) |
| 查代號或縮寫 | [docs/GLOSSARY.md](docs/GLOSSARY.md) |
| 全部文件清單 | [docs/README.md](docs/README.md) |

## 進階：正確性 gate 與正式量測

E0 evidence group（六個 presets）、`e0_gate.py`、formal campaign 與結果匯入的完整流程在
[docs/process/BUILD_AND_WORKFLOW.md](docs/process/BUILD_AND_WORKFLOW.md) 與
[docs/contracts/BENCHMARK.md](docs/contracts/BENCHMARK.md)；常用命令整理在
[docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) §7。在核心實作完成並通過 E0 之前，
formal 入口一律拒絕執行，這是預期行為。

本專題不使用任何第三方 C++ 或 Python 套件；`analysis/` 若需要 numpy 等套件須經團隊同意（D-19）。
重用既有程式碼的規則見 [docs/PROVENANCE.md](docs/PROVENANCE.md)。
