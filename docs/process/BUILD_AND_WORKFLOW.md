# Build and Workflow — CMake、flags、presets、build identity 與整合流程（規劃編號 `07`）

## 先看這裡

| 我想… | 看哪一節 |
|---|---|
| 知道 build 用了哪些 flags、為什麼禁止 `-march=native`／`-mfma` | §2 |
| 選 preset（`dev-debug`、`dev-asan`、`dev-tsan`…） | §3；日常指令見 [`../GETTING_STARTED.md`](../GETTING_STARTED.md) |
| 理解 stub 為什麼不會變成假的 PASS | §5.1 |
| 理解 build identity、E0 evidence group、formal 的前提 | §5、§5.2 |
| 交付與整合自己的 WP | §9（摘要見 [`../../CONTRIBUTING.md`](../../CONTRIBUTING.md)） |
| 修改 public header 或契約（CCR） | §9.4 |

**實作後的差異（以程式與 errata 為準）**：

1. §3 的 E0 case 結果路徑 `build/<preset>/e0_cases/` 已由 errata C1 改為 `$CPULP_ARTIFACTS_ROOT/e0-cases/<preset>/`，由 CMake cache 變數 `CPULP_ARTIFACTS_ROOT` 設定（`docs/decisions/M1_CONTRACT_ERRATA.md`）。
2. §5 的 stub 計數範圍由 errata C2 限定為 formal candidate（`cpulp_bench`）的 link closure。
3. Formal 的權責與每個 session 的檢查由 R2-E1～R2-E4 調整：`run_campaign.py --mode formal` 每次呼叫跑一次完整 preflight；`cpulp_bench` 不自行跑 preflight，沒有 `--formal-authorization` 的直接 `--mode formal` 會被拒絕（同一 errata 檔；各項核准狀態見該檔）。
4. §1 提到的 `config_expand` CTest 並不存在；`config` label 下是 17 個 E0 IDs（例如 `E0-U-CFG-01`）。`expand_matrix.py --check` 直接以命令執行。
5. §6 的 README 草稿已由根目錄 `README.md` 與 `docs/GETTING_STARTED.md` 取代；§7 的 `.gitignore` 草稿以 repo 中實際的 `.gitignore` 為準（`core` 已改為只忽略根目錄的 `/core`、`/core.[0-9]*`，避免誤忽略 `src/core/`）。

文中 `00`–`09` 是規劃文件編號，對照見 `docs/GLOSSARY.md` §4；「P」指課程 Proposal。

---

前提：正式 reference platform **尚未選定**。本文件不假設任何 CPU 型號、NUMA 拓撲、ISA 或 physical core map；與平台相關的值都標為「候選」，在 pilot 前凍結（`08` D-21）。

---

## 1. CMake 結構與 targets

| Target | 類型 | 來源 | 依賴 | 主要實作者 |
|---|---|---|---|---|
| `cpulp_core` | STATIC | `src/core/status.cpp`、`matrix.cpp`、`partition.cpp` | — | A／B |
| `cpulp_kernels` | STATIC | `src/kernels/fp32_region.cpp`、`i8_region.cpp` | core | B／A |
| `cpulp_quant` | STATIC | `src/quant/quantization.cpp` | core | A |
| `cpulp_runtime` | STATIC | `src/runtime/*.cpp`（`fault_injection.cpp` 只在 `CPULP_FAULT_INJECTION=ON` 時編入） | core、`Threads::Threads` | C |
| `cpulp_operator` | STATIC | `src/operator/linear_operator.cpp` | kernels、quant、runtime | A |
| `cpulp` | INTERFACE | — | 以上全部 | A |
| `cpulp_bench_lib` | STATIC | `src/bench/*.cpp`（除 `main.cpp`） | `cpulp` | A（Starter）、C（`sequence.cpp`） |
| `cpulp_bench` | EXECUTABLE | `src/bench/main.cpp` | `cpulp_bench_lib` | A |
| `cpulp_test_support` | STATIC（只在測試） | `tests/support/*` | `cpulp` | A |
| `cpulp_test_reference` | STATIC（只在測試） | `tests/reference/*` | core | A／B |
| 測試執行檔 | EXECUTABLE（每個測試檔一個） | `tests/{unit,integration,stress}/*_test.cpp` | support、reference、`cpulp` | 依檔案的主要實作者 |

設計理由：

- **全部用靜態函式庫**，不用 shared library。避免 PLT 間接呼叫與 runtime 載入差異，並讓 `cpulp_bench` 是單一可 hash 的 binary。
- **測試執行檔以 `file(GLOB CONFIGURE_DEPENDS ...)` 自動建立**：每個測試檔各自成為一個執行檔。這樣新增測試檔**不需要編輯共用的 `tests/CMakeLists.txt`**，避免多人同時修改。（`check_source_clean.py` 保證 source 目錄中沒有被 ignore 的檔案被 GLOB 偷偷編入，§5 第 8 條。）
- 〔R1.1, N04〕**CTest 以 E0 ID 為單位註冊**：`tests/CMakeLists.txt` 讀取 `tests/e0_registry.tsv`（`05` §7.4），每一列註冊**一個** CTest test，名稱就是 E0 ID（例如 `E0-U-Q-03`），命令為 `<該 ID 對應的執行檔> --case E0-U-Q-03`，label 取自 registry（`unit`／`integration`／`stress`／`tsan`／`config`）。一個執行檔可以包含多個 cases，但每個 CTest 只執行一個 case；執行檔另外輸出結構化的 case 結果，供 `e0_gate.py` 獨立核對。
- 所有執行檔輸出到 `build/<preset>/bin/`（`CMAKE_RUNTIME_OUTPUT_DIRECTORY`），測試執行檔在 `build/<preset>/bin/tests/`，讓 README 與 `e0_gate.py` 的路徑固定。
- Python 檢查以 `add_test(NAME config_expand COMMAND python3 scripts/expand_matrix.py --check)` 註冊，label 為 `config`。
- 不使用 LTO（`08` D-21）：跨 translation unit 的 inlining 可能把工作搬過 scope 邊界，也會模糊 kernel identity。

## 2. 編譯選項（`cmake/CpulpFlags.cmake`）

| 類別 | 旗標 | 適用 | 依據 |
|---|---|---|---|
| 語言 | `CMAKE_CXX_STANDARD 17`、`CMAKE_CXX_STANDARD_REQUIRED ON`、`CMAKE_CXX_EXTENSIONS OFF`（即 `-std=c++17`） | 全部 | P §5 |
| 平台 | `-pthread`；`_GNU_SOURCE`（`pthread_setaffinity_np`、`cpu_set_t`） | 全部 | Linux／Pthreads |
| 數值 | `-ffp-contract=off -fno-fast-math`，並明確加上 `-fno-associative-math -fno-reciprocal-math -fno-unsafe-math-optimizations`（雖是預設，寫出來方便審查） | 全部 | P §4.3 |
| 警告 | `-Wall -Wextra -Wpedantic -Wshadow`；`CPULP_WERROR=ON` 時加 `-Werror` | 全部 | — |
| ISA | `CPULP_ISA=portable`（預設，不加 ISA 旗標，x86-64 baseline）；`CPULP_ISA=avx2` → **只加** `-mavx2`（不加 `-mfma`） | **全專案一致**（kernel、量化、反量化都在 operator timer 內） | P §4.1「記錄 AVX2 編譯條件」 |
| Debug | `-O0 -g`，保留 `assert` | dev presets | — |
| Release（候選） | `-O3 -DNDEBUG` | release presets | 候選值，pilot 前凍結（`08` D-21） |
| ASan + UBSan | `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer` | `dev-asan` | — |
| TSan | `-O1 -g -fsanitize=thread` | `dev-tsan` | — |

**禁止的旗標**（`release-*` presets 在 configure 時檢查 `CMAKE_CXX_FLAGS` 與環境變數 `CXXFLAGS`，出現即失敗）：

| 旗標 | 原因 |
|---|---|
| `-ffast-math`、`-Ofast`、`-funsafe-math-optimizations` | 違反 P §4.3 |
| `-march=native`、`-mtune=native` | 隱性啟用 FMA 等平台相關 ISA，且無法從旗標字串得知實際 ISA |
| `-mfma` | 違反目前的 `fp32_ikj_v1`（若要允許，必須升 numerical contract 版本） |
| `-flto` | 見 §1 |

說明：個人研究 repo 的舊 build 只靠「沒開 `-mfma`」避免 FMA，並沒有寫 `-ffp-contract=off`。新專題必須兩者都明確（`00` §2）。

## 3. Presets（`CMakePresets.json`，需 CMake ≥ 3.21）

| Preset | Build type | ISA | Sanitizer | Trace | Fault injection | 用途 |
|---|---|---|---|---|---|---|
| `dev-debug` | Debug | portable | — | OFF | ON | 日常開發與 E0 |
| `dev-asan` | Debug（O1） | portable | ASan＋UBSan | OFF | ON | E0 記憶體錯誤、use-after-return |
| `dev-tsan` | Debug（O1） | portable | TSan | OFF | ON | E0 data race |
| `trace` | Release（O2） | portable | — | ON | OFF | E0 scope tracing |
| `release-portable` | Release | portable | — | OFF | OFF | release correctness；在不支援 AVX2 的開發機上也能驗證 |
| `release-avx2` | Release | avx2 | — | OFF | OFF | **正式候選**；只在 reference platform 確認支援 AVX2 後使用 |

Build 目錄為 `build/<preset>/`。〔R1.1, N08〕`CMakePresets.json` 對上表每一個 configure preset，都定義**同名**的 `buildPresets` 與 `testPresets`（testPreset 設定 `output.outputOnFailure`、`execution.noTestsAction: error`，並以環境變數 `CPULP_E0_RESULTS_DIR` 指向 `build/<preset>/e0_cases/`；〔目前規則〕實際指向 checkout 外的 `$CPULP_ARTIFACTS_ROOT/e0-cases/<preset>/`，由 `tests/CMakeLists.txt` 以 test 的 `ENVIRONMENT` 屬性傳入，不經 testPresets，errata C1），所以 `cmake --build --preset <p>` 與 `ctest --preset <p>` 都可直接執行。沒有 presets 支援的環境（例如 HPC 上較舊的 CMake）可以用 `cmake -S . -B build/x -DCMAKE_BUILD_TYPE=Release -DCPULP_ISA=avx2 ...` 得到相同設定；`build_info.json` 會記錄實際旗標，兩種方式產生的 binary 以 hash 區分。

## 4. 相依套件政策

| 範圍 | 政策 |
|---|---|
| C++ | **不引入任何外部函式庫**（包括測試框架與 JSON 函式庫）。測試用 `tests/support` 的極小 harness＋CTest；C++ 端只讀 TSV |
| `scripts/`（gate 相關） | **只用 Python 標準函式庫**（`json`、`csv`、`hashlib`、`random`、`statistics`、`subprocess`），確保在任何 Linux（含 HPC）都能執行 |
| `analysis/` | 需要 `numpy`、`pandas`、`matplotlib`。**這是新增相依，需要團隊核准**（`08` D-19）。提議：名稱與用途如左；安裝位置為 repo 內 `.venv/`（`python3 -m venv .venv`，已在 `.gitignore`）；版本以 `analysis/requirements.txt` 釘死；相容性影響：只影響分析，不影響 build、E0 或量測 binary；若 HPC 無法安裝，分析一律在開發機進行（輸入是已提交的 raw data） |
| 本機觀察 | A 的開發機已有 numpy 2.2.6、pandas 2.3.3、matplotlib 3.10.9（Python 3.10.12）；其他成員的環境 UNKNOWN |

本設計沒有安裝任何套件。

## 5. Build identity 與 toolchain manifest（SSOT）〔R1, F01〕

r0 只用一個 `build_id = <git short SHA>`，無法區分「同一份 source 用不同 flags 編出的不同 binary」，也無法把 E0 證據綁到實際用於量測的那個 binary。R1 把 identity 拆成三層，再加上一個 E0 證據群組：

| 層次 | 名稱 | 定義 | 回答的問題 |
|---|---|---|---|
| 1 | `source_rev` | 完整 40 字元 Git commit SHA，加上 `dirty` 旗標與 `source_tree_sha256` | 用的是哪一份程式碼？ |
| 2 | `build_variant_id` | `bv-` ＋ SHA-256（前 16 碼），輸入為正規化 JSON：compiler id 與完整 `--version` 輸出、preset 名稱、build type、`CPULP_*` options、所有 target 的完整 compile／link flags、`CMAKE_CXX_COMPILER` 路徑 | 用什麼方式編出來？ |
| 3 | `binary_sha256` | 每個執行檔（`cpulp_bench` 與每個測試執行檔）的 SHA-256 | 實際跑的是哪一個檔案？ |
| — | `e0_group_id` | `e0-` ＋ `source_rev` 前 12 碼 ＋ `-` ＋ 日期序號 | 哪一組 E0 證據（跨多個 variants）屬於同一份 source？ |

規則：

1. 同一個 `source_rev` 會產生多個 variants：`dev-debug`、`dev-asan`、`dev-tsan`、`trace`、`release-portable`、`release-avx2`。它們的 E0 結果合併成一個 **E0 evidence group**（`05` §7.2）。 〔R1.1〕Evidence group 的一致性**不只比對 `source_rev` 欄位**：每個 variant 的 `build_info.json` 中的 `source_tree_sha256` 必須完全相同，且等於 `e0_gate.py` 執行當下重新計算的值（§5 第 7–8 條）。
2. Group 中必須指定一個 **formal candidate**：某個 `release-*` variant 的 `cpulp_bench`，記錄其 `build_variant_id`、`binary_sha256` 與執行 E0-I-REL-01／02 的 `platform_id`。
3. **正式 gate 綁定 formal candidate 的 `binary_sha256`**。runner 啟動時自行計算 SHA-256；不相等就拒絕 formal（`04` §1.1）。重新 build（即使 source 相同）只要 binary 不同，就要重新執行 release variant 的 E0 與 E0-I-REL-01／02。〔目前規則〕比對與 formal 授權由 `run_campaign.py` 執行；runner 不跑 preflight，但仍自行計算並記錄 SHA-256，`import_results.py` 匯入時核對（errata R2-E1）。
4. Dirty tree 允許產生 `dirty = true` 的 identity 供開發使用，但 formal 一律拒絕。
5. 不在 Git checkout 中時，`source_rev` 改為 `nogit-<source_tree_sha256 前 12 碼>`，只能用於 e0／pilot，不能 formal。
6. 〔R1.1, N02〕**輸出永遠不寫進 source checkout**：`cpulp_bench`、`run_campaign.py`、`e0_gate.py` 的所有輸出（E0 report、raw CSV、manifest、placement、logs）都寫到 repo **之外**的 artifacts root（§5.2）。因此第 2 次及之後的 fresh-process session 不會因為前一次的輸出而讓 tree 變 dirty。
7. 〔R1.1, N02〕**`source_tree_sha256` 的範圍**：`git ls-files` 列出的追蹤檔中，位於 `include/ src/ tests/ cmake/ configs/ scripts/` 以及頂層 `CMakeLists.txt`、`CMakePresets.json`、`.gitignore` 的檔案；依路徑排序，對「路徑＋內容」計算 SHA-256。`docs/`、`analysis/`、`results/` 不影響 binary，不在此範圍，但仍受第 8 條的 dirty 檢查約束。
8. 〔R1.1, N02〕**Source cleanliness 檢查（`scripts/check_source_clean.py`，只用唯讀 Git 指令）**，在三個時機執行：(a) build 時寫入 `build_info.json`；(b) `e0_gate.py` 組成 evidence group 時；(c) `run_campaign.py` 在**每一個** session process 啟動前。檢查內容：
   - `git status --porcelain=v1 --untracked-files=all` 必須為空（整個 repo，不只 source 範圍）；
   - `git ls-files --others --ignored --exclude-standard -- include src tests cmake configs scripts` 必須為空：source 目錄中不得有被 `.gitignore` 忽略的檔案。這一條防止「用 ignore 規則藏住 source 變動」，也防止 CMake 的 `GLOB` 把未追蹤的測試檔編進 binary；
   - 重新計算的 `source_tree_sha256` 必須等於 candidate 的 `build_info.json`。
   任一不符 → formal 拒絕執行；不提供「忽略 dirty」的旗標。
   〔目前規則〕時機 (c) 的完整檢查每次 `run_campaign.py` 執行時做一次；之後每個 session 前只確認 bench、plan、order 的 SHA-256 沒變，且 `git status --porcelain` 為空（errata R2-E2）。

### 5.2 Artifacts root 與 CLI 路徑〔R1.1, N02〕

| 參數 | 使用者 | 規則 |
|---|---|---|
| `--artifacts-root <dir>` | `run_campaign.py`、`e0_gate.py`、`cpulp_bench` | 必填。必須是絕對路徑；以 `realpath` 檢查它**不在** repo 根目錄之內，否則拒絕執行 |
| `--output-dir <dir>` | `cpulp_bench` | 由 `run_campaign.py` 指定為 `<artifacts-root>/campaigns/<campaign_id>/`（pilot、diagnostic、e0 各有對應子目錄）；runner 只在此目錄下建立 `raw/`、`manifests/`、`placement/` 檔案，且拒絕覆寫既有檔案 |
| `--e0-report <file>` | `cpulp_bench`、`run_campaign.py` | formal 必填：`<artifacts-root>/e0/<e0_group_id>/e0_report.json`；runner 讀取後比對 `candidate.binary_sha256` |
| `--out <file>` | `e0_gate.py` | 寫到 `<artifacts-root>/e0/<e0_group_id>/e0_report.json` |

Artifacts root 的結構：

```
<artifacts-root>/
├── e0/<e0_group_id>/            e0_report.json、各 variant 的 CTest log 與 case 結果（05 §7.4）
├── campaigns/<campaign_id>/     campaign.json、raw/、manifests/、placement/、artifact_index.jsonl
├── pilot/<pilot_id>/            （同上結構）
└── diagnostics/<diag_id>/
```

**輸出的 hash 與匯回 repo**：

1. `run_campaign.py` 在每個 session process 結束後（不在任何計時內），計算該 session 產生的每個檔案的 SHA-256，附加一列到 `artifact_index.jsonl`（session_id、相對路徑、bytes、SHA-256、寫入時間）。
2. Campaign 結束後，A（整合協調）**手動**執行 `scripts/import_results.py --from <artifacts-root>/campaigns/<id> --to results/campaigns/<id>`：逐檔重算 SHA-256 並與 `artifact_index.jsonl` 比對；確認每份 raw 列中的 `source_rev`、`binary_sha256`、`e0_group_id` 與 `campaign.json` 一致；然後複製檔案，並寫入 `results/campaigns/<id>/IMPORT_MANIFEST.json`（來源路徑、每檔 SHA-256、匯入時間、匯入者）。
3. 匯入產生的變更由 A 審查後手動 commit。匯入 commit 只能新增 `results/` 下的檔案；它會讓 repo 的 `HEAD` 改變，但不改變 `source_tree_sha256`（`results/` 不在第 7 條的範圍內），所以已記錄的 candidate identity 仍可追溯。後續若要再跑 formal，`run_campaign.py` 以 candidate 的 `source_rev` 對應的 source 範圍重新檢查 `source_tree_sha256`。
4. E0 report 以同樣方式匯入 `results/e0/<e0_group_id>/`。

`scripts/build_info.py` 在每次 build 時（CMake `add_custom_target(build_info ALL ...)`）產生 `build/<preset>/build_info.json`：

```json
{
  "schema_version": "build_info_v2",
  "source_rev": "<40-char sha>",
  "dirty": false,
  "source_tree_sha256": "...",
  "build_variant_id": "bv-<16 hex>",
  "variant_inputs": {
    "compiler": { "path": "...", "id": "GNU", "version_text": "..." },
    "cmake": { "version": "...", "preset": "release-avx2", "build_type": "Release" },
    "options": { "CPULP_ISA": "avx2", "CPULP_SANITIZER": "none",
                 "CPULP_ENABLE_TRACE": false, "CPULP_FAULT_INJECTION": false },
    "flags": { "cxx_flags": "...", "cxx_flags_release": "...", "defines": ["..."], "link_flags": "..." }
  },
  "binaries": { "cpulp_bench": "<sha256>", "tests/unit/partition_exhaustive_test": "<sha256>" },
  "stub_count": 0,
  "contracts": { "api": "...", "fp32": "...", "w8a8": "...", "raw": "...", "matrix": "..." }
}
```

- Git 資訊只用**唯讀**指令（`git rev-parse`、`git status --porcelain`、`git ls-files`）。
- `source_tree_sha256`：對 `include/ src/ tests/ cmake/ configs/ scripts/` 與頂層 CMake 檔案，依路徑排序後計算內容 hash。
- 〔R1.1, N05〕`binaries` 必須在**所有 link 完成之後**才計算：`build_info` 是一個 `add_custom_target(build_info ALL ...)`，並以 `add_dependencies(build_info cpulp_bench <每個測試執行檔>)` 宣告依賴，所以 CMake 保證它在這些執行檔 link 完成後才執行；它不寫回任何會被 link 的檔案，避免 build 循環。WP-0 驗收時必須在 **clean build** 與**只修改一個 `.cpp` 後的 incremental build** 兩種情況下，確認 `binaries` 的 SHA-256 等於對最終執行檔直接執行 `sha256sum` 的結果（E0-U-SHA-01）。
- 〔R1.1, N03〕`stub_count`：由 `scripts/check_stubs.py` 產生，等於 `source_stub_count`（該 variant 的 `compile_commands.json` 所列 translation units 中 `CPULP_STUB(` 與 `CPULP_STATUS_STUB(` 的出現次數；〔目前規則〕只計 `cpulp_bench` link closure 的 translation units 與相關 headers，不含測試程式，errata C2）與 `binary_stub_markers`（`cpulp_bench` 中 `CPULP_STUB_MARKER:` 字串的數量）之中**較大者**；兩個數字也分別記錄。formal candidate 兩者都必須為 0（`04` §1.1）。這個數字**與測試有沒有呼叫到 stub 無關**。
- **正式 campaign 期間不重新 build**（P §4.1、§4.5）。

### 5.1 Skeleton stub 的標記規則〔R1, F05〕

| 函式種類 | Stub 寫法 | 測試看到的結果 |
|---|---|---|
| 回傳 `Status` 的函式 | 〔R1.1, N03〕`CPULP_STATUS_STUB("WP-xx name");`（展開為回傳 `kNotImplemented`；不得手寫 `return {ErrorCode::kNotImplemented, ...}`） | 測試以 `CPULP_REQUIRE_IMPLEMENTED(status)` 檢查，遇到 `kNotImplemented` 即該 case 記為 NOT_RUN → 若整個執行檔都是 NOT_RUN 則 `exit(77)` |
| `void` 或 `noexcept` 無回傳值的函式（kernel、`RegionFn`） | `CPULP_STUB("WP-xx name");`（`not_implemented()`：stderr 訊息後 `std::_Exit(77)`） | Process 以 77 結束 → CTest **Not Run** |
| 建構子、accessor | 同上 `CPULP_STUB` | 同上 |

防止 silent PASS 的三道保護：

1. **Stub 不會成功**：沒有空本體 stub；任何 stub 被執行都會以 77 結束，或回傳 `kNotImplemented`。
2. **測試至少要有一個 check**：`tests/support` 的 harness 計算本次執行的 `CPULP_CHECK` 次數；為 0 時回傳 1（FAIL），避免「什麼都沒驗證的空測試」顯示 PASS。
3. **Gate 層級**：`e0_gate.py` 以 case 層級的紀錄判斷（`05` §7.4），把不允許的 NOT_RUN 計為未通過；`stub_count > 0` 的 variant 不能作為 formal candidate。
4. 〔R1.1, N03〕**靜態計數不依賴執行**：`check_stubs.py` 掃描 source 與 binary，所以即使某個 stub 從未被任何測試呼叫，也會被計入；它也拒絕 `src/` 中任何繞過巨集、直接使用 `ErrorCode::kNotImplemented` 的寫法。負面測試見 E0-U-STUB-01～04。`cpulp_bench` 若在 runner 中遇到 stub（exit 77），`run_campaign.py` 把該 session 記為 `not_run`，不是 `invalid` 也不是成功。

## 6. README Quickstart

（設計階段在此放了 README 草稿；已由實際的根目錄 `README.md` 與 [`../GETTING_STARTED.md`](../GETTING_STARTED.md) 取代。
原則不變：README 只寫最常用命令與連結，契約內容放在 `docs/contracts/`，避免重複。）

## 7. `.gitignore`（草稿）

```gitignore
# builds
/build/
/build-*/
/out/
CMakeUserPresets.json
compile_commands.json

# python
__pycache__/
*.pyc
/.venv/

# results that never enter Git
/results/scratch/
/results/pilot/*/raw/
*.tmp

# tooling
.vscode/
.idea/
*.swp
core
core.*
perf.data*
```

會進 Git 的內容：source、headers、tests、CMake、`configs/`（含 `generated/`）、`scripts/`、`analysis/`（不含虛擬環境）、`docs/`、`results/campaigns/`、`results/e0/`、`results/diagnostics/`、`results/pilot/*/summary.md`。

〔R1.1, N02〕`results/` 下的檔案**只能**由 A 以 `scripts/import_results.py` 從 artifacts root 匯入（§5.2），執行期間的任何程式都不寫入 repo。`.gitignore` 不得忽略 `include/ src/ tests/ cmake/ configs/ scripts/` 中的任何路徑；`check_source_clean.py` 會檢查（§5 第 8 條）。

## 8. 版本政策

| 對象 | 版本格式 | 何時升版 | 升版後 |
|---|---|---|---|
| Public API | `cpulp_api_vMAJOR.MINOR`（審核通過後從 v1.0 開始） | 新增：MINOR；改語意或刪除：MAJOR | 受影響測試更新；E0 重跑 |
| Numerical contracts | `fp32_ikj_vN`、`symmetric_w8a8_tensor_vN` | 任何可能改變數值結果的修改 | E0 重跑；**重建所有 matched baselines**；舊資料不得合併 |
| Timing scopes | `<name>_vN` | 起訖點或包含內容改變 | 同上 |
| Raw schema | `raw_vN`、`manifest_vN` | 欄位語意改變 | 分析程式支援新舊版本，但不混合比較 |
| Matrix | `matrix_vN` | 任何配置增減 | 新 campaign |
| Kernel identity | `kFp32KernelId`、`kI8KernelId` | 迴圈結構、向量化方式、ISA 旗標改變 | 同 numerical contract |

所有變更記錄於 `docs/decisions/CHANGELOG.md`；每個決策在 `docs/decisions/adr/` 有一份 ADR（repo 文件結構見 `01` §7）。A 在重要節點**手動**建立 annotated tags：`contract-v1.0`、`e0-pass-<e0_group_id>`、`campaign-<id>-start`、`campaign-<id>-end`、`submission-final`。

## 9. 手動整合流程

目前沒有 CI 或自動 PR checks；以下檢查都是本機命令。

### 9.1 成員端（主要實作者）

1. 自行 clone，從 `main` 建立本地分支 `wp/<WP-ID>-<slug>`。
2. 只修改 `06` §7 中屬於自己的檔案。需要改別人的檔案或 public header 時，先提 CCR（§9.4）。
3. 交付前執行：
   ```
   cmake --preset dev-debug && cmake --build --preset dev-debug -j && ctest --preset dev-debug
   cmake --preset dev-asan  && cmake --build --preset dev-asan  -j && ctest --preset dev-asan
   # C 另外：dev-tsan（無法執行時寫明原因）
   python3 scripts/check_responsibilities.py --wp <WP-ID> --range origin/main..HEAD
   ```
4. 打包交付物：
   - `git format-patch origin/main -o deliver/<WP-ID>-v<n>/`（或 `git bundle create deliver/<WP-ID>-v<n>.bundle origin/main..HEAD`）
   - `deliver/<WP-ID>-v<n>/REVIEW.md`（§9.3 模板）
   - CTest 輸出（`ctest --output-junit` 或完整 log）
   - 需要時附 vectorization／`objdump` 摘錄
5. 以團隊約定的方式（例如共享雲端資料夾）交給 A（整合協調）。若團隊偏好 GitHub PR，也可從各自 fork 開 PR；Reviewer 審閱後，**兩種方式都由 A 合併進 `main` 並 push**。

### 9.2 整合端（A）

1. `git switch -c integrate/<YYYYMMDD> main`
2. `git am deliver/<WP-ID>-v<n>/*.patch`（或從 bundle fetch）
3. `python3 scripts/check_responsibilities.py --wp <WP-ID> --range main..HEAD`
4. 依序跑 `dev-debug`、`dev-asan`、（需要時）`dev-tsan`、`release-portable` 的 build 與測試；把結果貼進 `REVIEW.md`
5. 依 §9.3 的 checklist 審查；要求修改，或接受
6. 合併到 `main`，手動 push；通知其他成員 rebase
7. 每次整合只合併一個 WP 的一個版本，方便追查問題

AI 工具可以在成員要求下，於**本機**協助產生 patch、REVIEW.md 或檢查結果；但不執行 `git commit`、`git push`、不操作 GitHub、不讀取任何 credentials。

### 9.3 `REVIEW.md` 模板

```markdown
# <WP-ID> v<n> — <title>
Author: <A|B|C>    Reviewer: <per docs/MODULE_RESPONSIBILITIES.tsv>

## What changed
- files (must match this WP's rows in docs/MODULE_RESPONSIBILITIES.tsv):
- public API changes: none | CCR-xxx

## Tests run (paste summaries; never mark unrun tests as passed)
| preset | command | result (PASS/FAIL/NOT_RUN counts) |

## Contract compliance
- [ ] No heap allocation in kernels, RegionFn, operator calls or Executor::run (Spawn's OS thread creation excepted); no exceptions in library code
- [ ] Kernels / RegionFn do not lock or wait; executor synchronization (Pool mutex/condvar, Spawn join) is permitted and is part of the measured cost
- [ ] All pthread / affinity return codes checked; failure paths join every created thread
- [ ] Numerical rules follow 03 (no reciprocal, no FMA, std::round, clamp before cast)
- [ ] No forbidden flags; no hand-written intrinsics in kernels
- [ ] No reused code from other repos, or listed in docs/PROVENANCE.md
- [ ] Teach-back done (date / audience)

## Known limitations / open questions
```

### 9.4 Contract Change Request（CCR）

1. 在 `docs/decisions/ccr/CCR-<nnn>.md` 寫明：問題、提議的變更、受影響的契約／檔案／測試、版本影響、對已有資料的影響。
2. A（契約維護協調）與所有受影響的主要實作者同意。
3. 合併時同步更新 repo 內對應的 SSOT 文件（`01` §7 對照表）、`docs/decisions/CHANGELOG.md`、`docs/decisions/DECISIONS.md` 與版本字串；重跑受影響的 E0 測試。
4. 若變更觸及 numerical contract、timing scope 或 matrix，已產生的 formal 資料不得與新資料合併。

## 10. Reference platform 上的建置與重現

1. 在 reference platform 本身編譯（不跨機器複製 binary），記錄 compiler 與 module 版本。
2. 先跑 `release-portable` 的 E0，再依 `capture_platform.py` 確認 ISA 後跑 `release-avx2` 的 E0（`05` §7.1）。
3. 選定的正式 binary（E0 evidence group 的 formal candidate，§5）在整個 campaign 期間不變，其 `binary_sha256` 寫入每份 manifest 與每筆 raw data，並由 runner 在每個 process 啟動時重新驗證。
4. HPC 的 login node 不作 build 驗證以外的任何量測（P §4.5）。
