# Contributing — 團隊協作方式

這份文件是我們三人（李彥霆 A、余青澔 B、曹錸森 C）共同遵守的協作慣例。目標很簡單：每個人能獨立推進自己的模組，
合併時不互相覆蓋，而且每次合併都附有可以重跑的測試結果。

## 1. 分工原則

- 每個工作包（WP）有一位**主要實作者**與一位**Reviewer**。主要實作者寫程式與測試；Reviewer 在合併前審閱。任何人都可以閱讀、提問、提出建議。
- 每人負責一個 RQ 的分析與報告章節，並交叉審閱另一位的章節；實驗執行與 final report 三人共同參與。
- **Oracle 由另一位成員撰寫**：FP32 kernel 用 A 寫的 FP64 reference；INT8 kernel 與量化用 B 寫的 INT64 reference 與參考量化器。避免同一個人把同一個錯寫兩次而互相印證。
- A 除了自己的 WP，也負責共用基礎設施（WP-0）、共用契約的維護協調，以及把各 WP 合併進 `main`（整合協調）。合併不代表 A 是該程式的作者；final report 的貢獻依主要實作者記錄。

## 2. Responsibility Matrix

| 成員 | 研究問題 | 工作包（主要實作者） | 主要檔案 | 主要 Reviewer |
|---|---|---|---|---|
| 李彥霆 (A) | RQ3 | W8A8 Quantization（WP-A1）、INT8 Region Kernel（WP-A2）、Operator 整合（WP-A3）、FP64 Reference（WP-A4）、RQ3 分析（WP-A5）、Spawn/Join Executor（WP-C2b）、共用基礎設施（WP-0） | `src/quant/`、`src/kernels/i8_region.cpp`、`src/operator/`、`tests/reference/fp64_gemm.*`、`analysis/rq3/`、`src/runtime/spawn.cpp`、`tests/integration/spawn_test.cpp` | B（A3、WP-C2b 為 C） |
| 余青澔 (B) | RQ1 | Matrix and Views（WP-B1）、Partition Planner（WP-B2）、FP32 Region Kernel（WP-B3）、獨立 Oracles（WP-B4）、分析核心＋RQ1（WP-B5） | `src/core/matrix.cpp`、`partition.cpp`、`src/kernels/fp32_region.cpp`、`tests/reference/{int64_gemm,quant_reference,fp32_tolerance}.*`、`analysis/{common,rq1}/` | A（B5 為 C） |
| 曹錸森 (C) | RQ2 | Affinity＋CallerPlacement（WP-C1）、Executor 基底＋Direct＋worker 啟動 helper＋fault hooks（WP-C2a）、Persistent Pool（WP-C3）、Runtime 壓力測試與跨 Executor 整合測試（WP-C4）、E2a Sequence＋RQ2（WP-C5）；審查 A 的 Spawn（WP-C2b） | `src/runtime/`（`spawn.cpp` 除外）、`src/bench/sequence.*`、`tests/integration/executor_*`、`tests/stress/`、`analysis/rq2/` | A（Pool 另加 B；RQ2 分析為 B） |

每個 WP 的對應測試檔也屬於同一位主要實作者（例如 `tests/unit/matrix_*` 屬 WP-B1）。

- WP 代號是工作內容的歷史編號，不是永久的人員指派。例：Spawn/Join Executor 保留代號 WP-C2b，2026-11-14 起主要實作者是 A、reviewer 是 C；C 保留 worker 啟動 helper（WP-C2a）、Pool 與跨 Executor 的共用 tests。
- 成員之間可以互相諮詢，但每一份實作與每一次審查都只有一位負責人（TSV 的 `implementer`／`reviewer`）。
- 各人的作業說明：[docs/team/](docs/team/README.md)。

**檔案層級的權威來源是 [`docs/MODULE_RESPONSIBILITIES.tsv`](docs/MODULE_RESPONSIBILITIES.tsv)**（欄位：`pattern`、`implementer`、`reviewer`、`wp`、`note`；第一個符合的 pattern 生效）。
列出完整表格：

```bash
python3 -B scripts/check_responsibilities.py --render
```

每個工作包的前置條件、必須通過的 tests、驗收條件見 [docs/process/WORK_PACKAGES.md](docs/process/WORK_PACKAGES.md)；里程碑見 [docs/process/ROADMAP.md](docs/process/ROADMAP.md)。

## 3. 本地分支

```bash
git switch main && git pull                       # 取得最新的 main
git switch -c wp/WP-B1-matrix                      # 以 B 的 Matrix 模組為例
```

- 只修改屬於自己 WP 的檔案。需要別人的功能時，先在自己的測試檔裡寫 test double（例如 C 用 `tests/support/probe_job.hpp`），不要改別人的實作。
- 一個分支對應一個 WP 的一個版本，方便審查與回溯。

## 4. 提交前的檢查

```bash
cmake --preset dev-debug && cmake --build --preset dev-debug -j && ctest --preset dev-debug
cmake --preset dev-asan  && cmake --build --preset dev-asan  -j && ctest --preset dev-asan
# C 的 runtime 另外跑 dev-tsan；無法執行時在 REVIEW.md 寫明原因
python3 -B scripts/check_responsibilities.py --wp WP-B1 --range origin/main..HEAD  # 其他模組替換 WP ID
```

`check_responsibilities.py` 列出修改中不屬於該 WP 的路徑並回報 `RESULT: FAIL`。若那個修改經過 CCR 同意，
加上 `--ccr CCR-nnn`：工具只記錄這個編號，不會因此改判 OK，由 Reviewer 與整合協調者核對 CCR。

測試結果如實記錄：NOT_RUN（Skipped）不能寫成 PASS；沒有跑的 preset 寫「NOT RUN」並說明原因。

## 5. 交付與審查

1. 產生交付物（擇一）：
   - 以 WP-B1 第 1 版為例：`git format-patch origin/main -o deliver/WP-B1-v1/`
   - 或：`git bundle create deliver/WP-B1-v1.bundle origin/main..HEAD`
   - 或從自己的 fork 開 PR
2. 附上 `REVIEW.md`（模板見 [docs/process/BUILD_AND_WORKFLOW.md](docs/process/BUILD_AND_WORKFLOW.md) §9.3）：改了哪些檔案、跑了哪些 tests 與結果、契約檢查清單。
3. Reviewer 審閱：程式是否符合契約、測試是否真的檢查了東西、錯誤路徑是否都有處理。
4. 合併前由主要實作者對另外兩人做約 10 分鐘的講解（teach-back），內容見各 WP 的 Teaching 欄。

## 6. 整合

- 由整合協調者（A）在本機把交付物套用到 `integrate/<YYYYMMDD>` 分支，重跑 `dev-debug`、`dev-asan`（需要時 `dev-tsan`、`release-portable`）與 `check_responsibilities.py`，通過後手動合併進 `main` 並 push，再通知大家 rebase。
- 每次只合併一個 WP 的一個版本；預定整合日是每週三、日（見 ROADMAP §6）。
- **目前沒有 CI 或自動 PR checks**。所有檢查都是上面列出的本機命令，結果寫在 REVIEW.md。
- `results/` 的資料只能由 `scripts/import_results.py` 從 artifacts root 匯入，再由 A 審查後 commit。

## 7. 修改 Public API 或契約（CCR）

`include/cpulp/*.hpp` 與 `docs/contracts/*.md` 是三人共用的介面。修改流程：

1. 寫 `docs/decisions/ccr/CCR-<nnn>.md`：問題、提議的變更、受影響的契約／檔案／測試、版本影響、對已有資料的影響。
2. 所有受影響的成員同意（至少包含該 header 的主要實作者與整合協調者）。
3. 合併時同步更新對應的契約、`docs/decisions/CHANGELOG.md`、`docs/decisions/DECISIONS.md` 與版本字串，並重跑受影響的 E0 tests。
4. 若變更觸及數值契約、timing scope 或實驗矩陣，已產生的 formal 資料不得與新資料合併。

完整規則：[docs/process/BUILD_AND_WORKFLOW.md](docs/process/BUILD_AND_WORKFLOW.md) §8–§9.4。

## 8. 其他約定

- **不引入第三方套件**；`analysis/` 若需要 numpy／pandas／matplotlib，先經三人同意（D-19）並釘版本。
- **重用既有程式碼**（包括任何成員過去的個人專案）預設不允許；經同意的重用要逐項記入 [docs/PROVENANCE.md](docs/PROVENANCE.md)，並在 final report 聲明，且不計入任何人的貢獻。
- 不手寫 intrinsics、不使用 BLIS／gemmlowp／oneDNN 等函式庫取代自己的核心（Proposal 規定）。
- 修改這份 CONTRIBUTING 需要三人同意。
