# When Does CPU Parallelism Pay?

FP32 vs. W8A8 Linear Operators

NYCU Parallel Programming — Fall 2026 Final Project

## Introduction

本專題研究 CPU 上 Linear Operator 的平行化效益。我們使用 C++17 和 Pthreads 實作 FP32 與 W8A8 的矩陣乘法，並比較不同 workload shape、partition strategy、thread count 和 executor 對執行效能的影響。

Linear Operator 的主要運算為 $Y=XW$，其中 $X$、$W$、$Y$ 的維度分別為 $M\times K$、$K\times N$、$M\times N$。

我們想了解增加 threads 在什麼情況下能有效降低 latency，以及量化後的計算成本改變時，原本適合 FP32 的平行化策略是否仍然適用。

## Research Questions

- **RQ1:** Workload shape、M/N partition 和 thread count 如何影響 parallel speedup？
- **RQ2:** Direct、Spawn/Join 和 Persistent Thread Pool 的執行成本有何差異？重複呼叫時，初始化成本如何攤提？
- **RQ3:** Compute-level speedup 能在多大程度上轉化為 operator-level speedup？W8A8 的效能與數值誤差有何取捨？

另外，我們使用 Llama-3.2-1B-Instruct 的實際 weights 和 activations 進行 E4，觀察 synthetic workload 與 real-model tensors 在效能和量化誤差上的差異。

## Workloads

矩陣形狀取自 Transformer 中的 Q、Up 和 Down projections。

| Family | K | N | M |
|---|---:|---:|---|
| Q | 2048 | 2048 | 1, 8, 128 |
| Up | 2048 | 8192 | 1, 8, 128 |
| Down | 8192 | 2048 | 1, 8, 128 |

Up 和 Down 在相同 M 下具有相同的 MAC 數量與 weight size，但 K、N 的比例不同，因此可以用來比較矩陣形狀對平行化效益的影響。

主要實驗包含 164 個 configurations、18 個 sequence cells 和六個 replicates。

## Implementation

- FP32 GEMM
- W8A8 GEMM with INT32 accumulation
- Per-tensor symmetric quantization
- M/N partition
- Direct、Spawn/Join、Persistent Thread Pool
- CPU affinity
- Compute、Operator、Sequence timing scopes

程式架構與資料流見 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

## Build and Test

環境：Linux x86-64（含 WSL2）、GCC、CMake、Python 3。

正式實驗使用 AMD Ryzen 9 8940HX、WSL2 Ubuntu 22.04、GCC 11.4.0、CMake 4.1.2 和 Python 3.10.12。

```bash
git clone https://github.com/YTL2006/cpu-linear-parallelism.git
cd cpu-linear-parallelism

export CPULP_ARTIFACTS_ROOT="$HOME/cpulp-artifacts"

cmake --preset dev-debug
cmake --build --preset dev-debug -j
ctest --preset dev-debug
```

Release build:

```bash
cmake --preset release-portable
cmake --build --preset release-portable -j
```

支援 AVX2 的 CPU 也可以使用 `release-avx2` preset。

其他測試與執行方式見 [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md)。

## Experimental Results

| Experiment | Results |
|---|---|
| E1 — Parallel scaling and partition | [RQ1](results/campaigns/pp-final-v1/derived/rq1/) |
| E2 / E2a — Executor and lifecycle | [RQ2](results/campaigns/pp-final-v1/derived/rq2/) |
| E3 — Compute-to-operator transfer | [RQ3](results/campaigns/pp-final-v1/derived/rq3/) |
| Numerical error | [Numerical results](results/numerical/pp-final-v1/) |
| E4 — Real-model tensors | [E4 results](results/real-model-e4/) |
| Runtime overhead diagnostic | [Runtime-empty results](results/diagnostics/runtime-empty-v1/) |

完整 raw data、manifests 和統計結果位於 [results/campaigns/pp-final-v1/](results/campaigns/pp-final-v1/)。

- [實驗方法與結果重現方式](docs/FINAL_RESULTS.md)
- [分析圖表](results/campaigns/pp-final-v1/derived/figures/)
- [簡報圖表](results/campaigns/pp-final-v1/derived/presentation_figures/)
- [E4 實驗方式](experiments/real-model-e4/README.md)

可以直接使用 repository 中的數據重新產生統計結果和圖表，不需要重新執行 benchmark 或下載模型。

## Repository Structure

```
include/cpulp/   Public API
src/             Core, kernels, quantization, runtime, operator
tests/           Correctness tests and reference implementations
configs/         Experiment configurations
scripts/         Benchmark and validation tools
analysis/        Statistics and plotting
experiments/     Supplementary experiments
results/         Experimental data and analysis results
docs/            Architecture and experiment documentation
```

## Team

| Member | Responsibility |
|---|---|
| 李彥霆 (A) | Quantization, INT8 kernel, operator, Spawn/Join, RQ3, system integration |
| 余青澔 (B) | Matrix, partition, FP32 kernel, reference implementations, RQ1 |
| 曹錸森 (C) | CPU affinity, executor, thread pool, sequence benchmark, RQ2 |

詳細分工見 [CONTRIBUTING.md](CONTRIBUTING.md)。
