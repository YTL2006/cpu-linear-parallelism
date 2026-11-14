# Getting Started — 從 clone 到跑自己模組的測試

目標：第一次接觸這個 repo 的組員，照著本頁可以完成 build、看懂測試結果，並只跑自己負責模組的 tests。
所有指令都在 repo 根目錄執行。

## 1. 環境

| 工具 | 最低版本 | 目前開發環境實際使用 |
|---|---|---|
| Linux x86-64（含 WSL2） | glibc + Pthreads | WSL2 Ubuntu 22.04 |
| GCC（`g++`） | 11（其他 compiler 未驗證） | 11.4.0 |
| CMake／CTest | 3.21（presets v3；3.21 本身未實測） | 4.1.2 |
| Make | — | GNU Make 4.3（presets 使用 "Unix Makefiles"） |
| Python | 3.8（3.8 本身未實測） | 3.10.12；`scripts/` 只用標準函式庫 |

```bash
g++ --version && cmake --version && python3 --version
```

不需要安裝任何第三方 C++ 或 Python 套件。

## 2. Clone 與 artifacts root

```bash
git clone https://github.com/YTL2006/cpu-linear-parallelism.git
cd cpu-linear-parallelism
export CPULP_ARTIFACTS_ROOT=$HOME/cpulp-artifacts
```

**為什麼要 artifacts root？** 每個 E0 test 會寫一份結果紀錄（`<ID>.<preset>.json`），benchmark 也會寫 raw CSV。
這些輸出一律放在 checkout **之外**，source tree 才能保持乾淨（正式量測會檢查 `git status`）。
沒有設定時 CMake 預設使用 `$HOME/cpulp-artifacts`；路徑必須是絕對路徑，且不能在 checkout 裡面，否則 configure 會直接失敗。

## 3. Configure、Build、Test（`dev-debug`）

```bash
cmake --preset dev-debug              # build 目錄：build/dev-debug/
cmake --build --preset dev-debug -j
ctest --preset dev-debug
```

### 3.1 目前應該看到的結果

| 項目 | 預期 |
|---|---|
| Build | 成功，無 warning；最後一行類似 `build_info: dev-debug … stub_count=69 (source 69, binary 69)` |
| CTest 總數 | 134 = 119 個 E0 ID ＋ 15 個 `SUPPORT-*` 基礎設施自我測試 |
| Passed | 33：`E0-U-STATUS-01`、`E0-U-CFG-01..03`、`E0-U-RAW-01..04`、`E0-U-SHA-01`、`E0-U-STUB-01..04`、`E0-U-GATE-01..05`，以及全部 `SUPPORT-*` |
| Skipped | 101：其餘 E0 cases。CTest 4.x 顯示 `***Skipped`，較舊版本顯示 `Not Run` |
| 摘要行 | `100% tests passed, 0 tests failed out of 134` |

**Skipped／NOT_RUN 不是 PASS。** 測試執行檔以 exit code 77 表示「這個 case 還不能跑」：
可能是測試本身還沒寫（`CPULP_TEST_NOT_WRITTEN`），也可能是它呼叫到的函式仍是 stub。
CTest 的「100% passed」只計算真的有執行的 tests，因此不能拿來代表功能完成。
`E0-U-GATE-*` 與 `E0-U-STUB-*` 的 PASS 是在合成 fixture 上驗證 gate／stub 檢查工具本身（FIXTURE PASS），不代表任何核心演算法正確。

### 3.2 一個 test 的三種結果

| 結果 | Exit code | 何時發生 |
|---|---|---|
| PASS | 0 | 至少執行了 1 個 `CPULP_CHECK`，且全部通過 |
| FAIL | 1 | 任一 check 失敗、例外、crash、watchdog timeout，**或 0 個 check** |
| NOT_RUN | 77 | `CPULP_TEST_NOT_WRITTEN(...)`、`CPULP_REQUIRE_IMPLEMENTED` 遇到 `kNotImplemented`、或執行到 library 中的 `CPULP_STUB` |

## 4. 只跑自己模組的 tests

`ctest --preset dev-debug -R '<regex>'` 以 E0 ID 過濾。下表的數量已用 `ctest -N -R` 核對。

| 模組（WP） | 主要實作者 | 指令 | Tests |
|---|---|---|---|
| Matrix and Views（WP-B1） | B | `ctest --preset dev-debug -R '^E0-U-MAT-'` | 10 |
| Partition Planner（WP-B2） | B | `ctest --preset dev-debug -R '^E0-U-PLAN-'` | 7 |
| FP32 Region Kernel（WP-B3） | B | `ctest --preset dev-debug -R '^E0-U-(F32|JOB)-'` | 8 + 3 |
| Affinity + CallerPlacement（WP-C1） | C | `ctest --preset dev-debug -R '^E0-U-AFF-'` | 7 |
| Executors 共用整合測試：Direct／Pool 與跨 Executor（WP-C2a／C3） | C | `ctest --preset dev-debug -R '^E0-I-(COVER|M1|AFF)-'` | 9（其中 `E0-I-AFF-02` 屬 A 的 Spawn） |
| Runtime stress／fault／shutdown（WP-C4） | C | `ctest --preset dev-debug -R '^E0-S-'` | 19（含 `E0-S-TSAN-01`；其中 `E0-S-REPEAT-02`、`E0-S-FAULT-03` 屬 A 的 Spawn） |
| Spawn/Join Executor（WP-C2b，C 審查） | A | `ctest --preset dev-debug -R '^E0-(I-AFF-02|S-REPEAT-02|S-FAULT-03)$'` | 3 |
| Quantization（WP-A1） | A | `ctest --preset dev-debug -R '^E0-U-(Q|DQ)-'` | 15 |
| INT8 Region Kernel（WP-A2） | A | `ctest --preset dev-debug -R '^E0-U-I8-'` | 6 |
| Operator 整合（WP-A3） | A | `ctest --preset dev-debug -R '^E0-I-OP'` | 11 |
| Scope tracing、release、E2a（WP-0／A3／C5） | A、C | `ctest --preset dev-debug -R '^E0-I-(SCOPE|REL)-'` | 6 |
| 基礎設施（WP-0） | A | `ctest --preset dev-debug -L 'config|support'` | 17 + 15 |

也可以依層級過濾：`-L unit`（57）、`-L integration`（26）、`-L stress`（18）、`-L tsan`（1）、`-L config`（17）、`-L support`（15）。

直接執行單一 case（除錯時方便看輸出）：

```bash
build/dev-debug/bin/tests/matrix_test --list
build/dev-debug/bin/tests/matrix_test --case E0-U-MAT-01 --variant dev-debug
# 目前輸出：[NOT_RUN] E0-U-MAT-01 variant=dev-debug checks=0 reason=test not written: …   （exit 77）
```

每個 E0 case 的結構化紀錄寫在 `$CPULP_ARTIFACTS_ROOT/e0-cases/<preset>/<ID>.<preset>.json`。

## 5. 開始實作：兩條示範路徑

### B：Matrix → FP32 kernel

1. 讀 [ARCHITECTURE.md §2](ARCHITECTURE.md) 了解 `MatrixView` 與 `PartitionPlan` 的角色。
2. 讀 `include/cpulp/matrix.hpp`（宣告與註解），精確規則在 [contracts/API.md](contracts/API.md) 的 C1。
3. 在 `src/core/matrix.cpp` 把 `CPULP_STATUS_STUB(...)`／`CPULP_STUB(...)` 換成實作（所有 template 在此檔明確實例化，不改 header）。
4. 在 `tests/unit/matrix_test.cpp` 把 `CPULP_TEST_NOT_WRITTEN(...)` 換成真正的 checks；每個 case 要測什麼列在 [contracts/E0_TESTS.md](contracts/E0_TESTS.md) §3.1。
5. `ctest --preset dev-debug -R '^E0-U-MAT-'`，再用 `dev-asan` 跑一次。
6. 之後依序是 `src/core/partition.cpp`（WP-B2）與 `src/kernels/fp32_region.cpp`（WP-B3，含 `make_fp32_job`）。FP32 kernel 的數值規則在 [contracts/NUMERICAL.md](contracts/NUMERICAL.md) §2。

### C：Direct → Pool

1. 讀 [ARCHITECTURE.md §3](ARCHITECTURE.md) 了解 Executor lifecycle（acquire → start → run → stop → release）與「caller 做 region 0」。
2. 讀 `include/cpulp/executor.hpp` 與 `include/cpulp/affinity.hpp`，精確規則在 [contracts/API.md](contracts/API.md) C4.1–C4.2。
3. 依序實作 `src/runtime/affinity_linux.cpp`（WP-C1）→ `executor.cpp`、`worker_start.cpp`、`direct.cpp`、`empty_job.cpp`（WP-C2a）→ `pool.cpp`（WP-C3）。`spawn.cpp`（WP-C2b）由 A 實作、C 審查；C 要先讓 `worker_start` helper 的介面穩定，A 才能開始。
4. 不必等任何 kernel：用 `tests/support/probe_job.hpp` 的 ProbeJob 記錄每個 region 由哪個 thread、哪顆 CPU 執行。
5. `ctest --preset dev-debug -R '^E0-U-AFF-'`、`-R '^E0-I-(COVER|M1|AFF)-'`、`-R '^E0-S-'`；Pool 另外跑 `dev-asan` 與 `dev-tsan`（見 §6）。
6. Pool 合併前需附 `docs/process/pool_sync_note.md`（同步設計說明，要求見 [process/WORK_PACKAGES.md](process/WORK_PACKAGES.md) WP-C3）。

### A：W8A8 Quantization → Operator

1. 讀 [ARCHITECTURE.md §4](ARCHITECTURE.md) 的 W8A8 資料流。
2. 讀 `include/cpulp/quantization.hpp`；公式與捨入規則在 [contracts/NUMERICAL.md](contracts/NUMERICAL.md) §3（例如禁止用乘倒數取代除法）。
3. 實作 `src/quant/quantization.cpp`（WP-A1）→ `src/kernels/i8_region.cpp`（WP-A2）→ `src/operator/linear_operator.cpp`（WP-A3）；FP64 reference 在 `tests/reference/fp64_gemm.*`（WP-A4，給 B 用）。
4. `ctest --preset dev-debug -R '^E0-U-(Q|DQ)-'`、`-R '^E0-U-I8-'`、`-R '^E0-I-OP'`。
5. Spawn/Join（WP-C2b，C 審查）：等 C 的 WP-C2a（executor 基底、`worker_start` helper）可用後，實作 `src/runtime/spawn.cpp`，測試寫在 `tests/integration/spawn_test.cpp`（`ctest --preset dev-debug -R '^E0-(I-AFF-02|S-REPEAT-02|S-FAULT-03)$'`）。

每個人的完整作業說明（API、TODO、手算範例、test 對照、teach-back 題目）在 [team/](team/README.md)。

### 寫測試時的規則

- 每個 case 至少一個 `CPULP_CHECK`／`CPULP_CHECK_OK`／`CPULP_EXPECT_CODE`；0 個 check 判 FAIL。
- 呼叫別人尚未完成的函式時用 `CPULP_REQUIRE_IMPLEMENTED(status)`，遇到 stub 會變成 NOT_RUN 而不是 FAIL。
- 新的測試檔放在 `tests/{unit,integration,stress}/<module>_*_test.cpp` 會自動成為一個執行檔，不需改 `tests/CMakeLists.txt`。
- CTest 只註冊 `tests/e0_registry.tsv` 中列出的 E0 ID；E0 ID 清單由 [contracts/E0_TESTS.md](contracts/E0_TESTS.md) 定義，新增或改名需經契約變更。
- Oracle 由另一位成員撰寫：FP32 對 A 的 FP64 reference；INT8 與量化對 B 的 INT64 reference 與參考量化器。

## 6. 其他 presets

| Preset | 用途 | 指令 |
|---|---|---|
| `dev-debug` | 日常開發 | 如上 |
| `dev-asan` | ASan + UBSan（記憶體錯誤、use-after-return） | `cmake --preset dev-asan && cmake --build --preset dev-asan -j && ctest --preset dev-asan` |
| `dev-tsan` | TSan（data race；C 的 runtime 必跑） | 同上，把 preset 換成 `dev-tsan` |
| `trace` | 驗證 timing scope 邊界（`E0-I-SCOPE-*`） | 同上 |
| `release-portable` | Release 正確性 | 同上 |
| `release-avx2` | 正式量測候選；只在確認平台支援 AVX2 後使用 | 同上 |

在 WSL2（kernel 6.6）＋ GCC 11，TSan runtime 若不關閉 ASLR 會以 "unexpected memory mapping" 中止；
`dev-tsan` 的 tests 已自動以 `setarch <arch> -R` 執行，不需要改系統設定。

沒有 presets（例如 CMake < 3.21）時：

```bash
cmake -S . -B build/x -DCMAKE_BUILD_TYPE=Release -DCPULP_ISA=avx2 -DCPULP_PRESET_NAME=release-avx2
```

## 7. 進階：E0 gate 與 campaign 命令

下方的配置展開、Registry 和 Stub 靜態檢查現在就可以執行；完整 E0 gate 與正式 campaign 則須等核心模組完成並通過 E0 才能成功。完整規則見
[process/BUILD_AND_WORKFLOW.md](process/BUILD_AND_WORKFLOW.md) §5 與 [contracts/BENCHMARK.md](contracts/BENCHMARK.md) §1.1。

```bash
# 配置與 registry 檢查（現在就應該通過）
python3 -B scripts/expand_matrix.py --check        # 164 main + 18 E2a
python3 -B scripts/e0_gate.py --check-registry     # registry 與 E0_TESTS.md 一致

# Stub 計數（formal candidate 必須為 0；目前 dev-debug 為 69）
python3 -B scripts/check_stubs.py --build-dir build/dev-debug --list
python3 -B scripts/check_source_clean.py            # 需在 Git checkout 中執行

# E0 evidence group（六個 presets；release-avx2 只在確認 AVX2 後）
for p in dev-debug dev-asan dev-tsan trace release-portable; do
  cmake --preset "$p" && cmake --build --preset "$p" -j && ctest --preset "$p"
done
# 以下三行只在執行 CPU 支援 AVX2 時使用（先檢查 lscpu）。
cmake --preset release-avx2
cmake --build --preset release-avx2 -j
ctest --preset release-avx2
python3 -B scripts/capture_platform.py --out "$CPULP_ARTIFACTS_ROOT/platform/$(hostname).json"
python3 -B scripts/e0_gate.py --builds build/dev-debug build/dev-asan build/dev-tsan \
    build/trace build/release-portable build/release-avx2 \
    --candidate build/release-avx2/bin/cpulp_bench --artifacts-root "$CPULP_ARTIFACTS_ROOT" \
    --candidate-platform "$CPULP_ARTIFACTS_ROOT/platform/$(hostname).json"

# 沒有 AVX2 時，不執行 release-avx2 的三行；改用這組 portable candidate：
# python3 -B scripts/e0_gate.py --builds build/dev-debug build/dev-asan build/dev-tsan \
#     build/trace build/release-portable \
#     --candidate build/release-portable/bin/cpulp_bench --artifacts-root "$CPULP_ARTIFACTS_ROOT" \
#     --candidate-platform "$CPULP_ARTIFACTS_ROOT/platform/$(hostname).json"

# Pilot campaign（只檢查工具與時間預算，不得用於結論）
python3 -B scripts/run_campaign.py --mode pilot --artifacts-root "$CPULP_ARTIFACTS_ROOT" \
    --campaign-id pilot-001 --build-dir build/release-portable --blocks q-m8 --cpu-map 0,1,2,3

# 其他：產生與驗證 execution order。請使用 repo 外的輸出目錄。
CAMPAIGN_ID="example-001"
ORDER_SEED=42
mkdir -p "$CPULP_ARTIFACTS_ROOT/orders"
python3 -B scripts/make_order.py --campaign "$CAMPAIGN_ID" --seed "$ORDER_SEED" \
  --out "$CPULP_ARTIFACTS_ROOT/orders/${CAMPAIGN_ID}.tsv"
python3 -B scripts/make_order.py --check "$CPULP_ARTIFACTS_ROOT/orders/${CAMPAIGN_ID}.tsv"

# 已經有 raw CSV 後，將下面的路徑替換成實際檔案。
RAW_CSV="/absolute/path/to/actual/raw.csv"
python3 -B scripts/validate_raw.py "$RAW_CSV"
```

`e0_gate.py` 需要乾淨的 Git checkout；在 Git 之外一律回報 FAIL。Formal 量測只能經由
`scripts/run_campaign.py --mode formal` 進入，它會先跑 `scripts/formal_preflight.py`；`cpulp_bench` 本身拒絕沒有 `--formal-authorization` 的直接 `--mode formal`。

## 8. 交付前的最小檢查

```bash
cmake --build --preset dev-debug -j && ctest --preset dev-debug -R '<你的模組>'
cmake --preset dev-asan && cmake --build --preset dev-asan -j && ctest --preset dev-asan -R '<你的模組>'
# 以 B 的 Matrix 工作包為例，其他模組替換成自己的 WP ID。
python3 -B scripts/check_responsibilities.py --wp WP-B1 --range origin/main..HEAD
```

`check_responsibilities.py` 會列出這次修改中不屬於該 WP 的路徑（例如改到 public header）。
分支命名、REVIEW.md 與整合方式見 [../CONTRIBUTING.md](../CONTRIBUTING.md)。

## 9. 常見問題

| 狀況 | 原因與處理 |
|---|---|
| Configure 失敗：`CPULP_ARTIFACTS_ROOT … must be outside the source checkout` | artifacts root 指到 repo 裡面；改成 `$HOME/cpulp-artifacts` 之類的位置 |
| 我的 test 從 Skipped 變成 Failed | 正常的第一步：代表 case 真的執行了。看 `--output-on-failure` 的訊息 |
| 我的 test 一直是 Skipped | 檢查是否還有 `CPULP_TEST_NOT_WRITTEN`，或呼叫到別人尚未完成的 stub（`CPULP_REQUIRE_IMPLEMENTED`） |
| 想加新的 E0 case | E0 ID 由契約定義；先和組員討論並走 CCR，不要只改 registry |
| 需要改 `include/cpulp/*.hpp` | Public API 變更需要 CCR，見 [../CONTRIBUTING.md](../CONTRIBUTING.md) |
