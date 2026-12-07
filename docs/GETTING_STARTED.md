# Getting Started

以下指令皆在 repository 根目錄執行。

## Environment

正式實驗環境：

- WSL2 Ubuntu 22.04, Linux x86-64
- AMD Ryzen 9 8940HX
- GCC 11.4.0
- CMake 4.1.2
- Python 3.10.12

C++ implementation 和核心分析程式不需要第三方套件。

## Build

將測試與 benchmark 的輸出放在 repository 外：

```bash
export CPULP_ARTIFACTS_ROOT="$HOME/cpulp-artifacts"
cmake --preset dev-debug
cmake --build --preset dev-debug -j
```

## Test

```bash
ctest --preset dev-debug
```

也可以依模組執行測試：

```bash
ctest --preset dev-debug -R '^E0-U-MAT-'
ctest --preset dev-debug -R '^E0-U-PLAN-'
ctest --preset dev-debug -R '^E0-U-F32-'
ctest --preset dev-debug -R '^E0-U-I8-'
ctest --preset dev-debug -R '^E0-I-OP'
```

## Build Presets

| Preset | Purpose |
|---|---|
| dev-debug | Debug and correctness tests |
| dev-asan | AddressSanitizer and UndefinedBehaviorSanitizer |
| dev-tsan | ThreadSanitizer |
| trace | Timing scope validation |
| release-portable | Portable release build |
| release-avx2 | AVX2 release build |

例如：

```bash
cmake --preset release-portable
cmake --build --preset release-portable -j
```

## Experiment Results

正式實驗數據位於 `results/campaigns/pp-final-v1/`。

重新產生分析結果與圖表的指令見
[FINAL_RESULTS.md](FINAL_RESULTS.md)。

Benchmark 的完整執行流程見
[process/BUILD_AND_WORKFLOW.md](process/BUILD_AND_WORKFLOW.md)。

E4 和 runtime-empty 的執行方式分別位於
[../experiments/real-model-e4/](../experiments/real-model-e4/)
和 [../experiments/runtime-empty/](../experiments/runtime-empty/)。
