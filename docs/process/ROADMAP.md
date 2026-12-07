# Roadmap — 里程碑與相依關係（規劃編號 `09`）

本文件保留專題開發階段的里程碑與時程規劃。最終實驗結果見 [FINAL_RESULTS.md](../FINAL_RESULTS.md)。

## 目前狀態

| Milestone | 狀態 |
|---|---|
| M0 Contract Review & Freeze | **部分完成**：契約已轉寫進 `docs/contracts/`，Starter 依其實作；`docs/decisions/CHANGELOG.md` 的 Contract Freeze Checklist 尚未勾選，版本字串仍為 `cpulp_api_v0.1`，`contract-v1.0` tag 尚未建立 |
| M1 Executable Skeleton（共用基礎設施 WP-0） | **已完成**：開發版 Starter（歷史版本：M1-R2P1）已整合進 `main`（`a26b459`） |
| M2 FP32 Direct 垂直切片 | 尚未開始：B1、B2、B3、A4、C1、C2a 是下一步 |
| M3–M7 | 尚未開始 |

下方 §1 的日期寫於設計階段（2026-11-08），是**歷史規劃**，不是承諾；部分日期已經過去，之後尚未重新排程，實際日期以團隊最新討論為準。
〔2026-11-14 分工調整〕Spawn/Join（代號仍為 WP-C2b）改由 A 實作、C 審查；C 保留 WP-C2a、Pool、壓力測試、E2a 與 RQ2。相依關係不變。
相依關係（§2）與「先做 FP32 Direct 垂直切片、Pool 是關鍵路徑」的原則仍然適用。
各工作包的內容見 [WORK_PACKAGES.md](WORK_PACKAGES.md)；文中 `06`、`07`、`08` 等規劃編號的對照見 `docs/GLOSSARY.md` §4。

---

## 0. 設計階段的時程背景（2026-11-08）

當時是 2026-11-08（日）。Proposal Table 2 原訂 11/12 前完成介面整合、E0 與 executors，11/13–12/02 進行主 benchmark（P p.5）。當時尚未有任何程式，因此以下時程**相對 Proposal 平移約 9–10 天**。這是時程變動，不改變研究契約（`08` C-05）。Final report 必須說明此變動。

---

## 1. 里程碑

| Milestone | 日期（2026，設計階段規劃；歷史） | 內容 | Exit criteria |
|---|---|---|---|
| **M0 Contract Review & Freeze** | 11/09–11/10 | 三人審閱 `00`–`09`；決定 `08` §2 的 D-xx；處理 C-01～C-12 | `08` §6 Checklist 全部勾選；契約升為 v1.0 |
| **M1 Executable Skeleton**（WP-0） | 11/10–11/12 | A 建立共用 Starter skeleton 並逐檔審查，手動 commit／push | 見 §3 |
| **M2 FP32 Direct 垂直切片** | 11/12–11/16 | B1、B2、B3、A4、C1、C2a（executor 基底＋Direct）；同時平行開始 A1、B4，以及〔R1〕C2b Spawn（A）與 C3 Pool（C） | 見 §4 |
| **M3 功能完成** | 11/16–11/21 | C2b Spawn（A）、C3 Pool（C）（兩者平行）、A2、A3、C4、C5；WP-B5 的分析核心以合成資料完成 | 開發機上 E0 的 unit、integration、stress 全部 PASS（`dev-debug`、`dev-asan`）；TSan PASS 或依 `05` §7.3 處理 |
| **M4 平台凍結 + E0 Gate + Pilot** | 11/18–11/24 | 11/18 前完成平台 inventory；**11/21 前決定 reference platform**（DF-01～DF-03）；凍結 Pool 的 `sync_impl_id`（DF-05）；組成 E0 evidence group，並以 formal candidate 在平台上跑 E0-I-REL-01／02；pilot 只估時間預算與穩定性 | `e0_report.json` 的 gate = `PASS`（或僅含 TSan waiver 的 `PASS_WITH_WAIVERS`）；`source_rev`、candidate 的 `build_variant_id` 與 `binary_sha256`、矩陣 hash 寫入 CHANGELOG；pilot summary 完成且**沒有**修改任何門檻 |
| **M5 Formal Campaign** | 11/25–12/06 | 6 個 replicates（主矩陣 9 processes ＋ 1 diagnostic process）、6 個 E2a blocks；至少 3 個不同日期，三人輪值執行 | Raw、manifest、placement 全部通過 `validate_raw.py`；缺測依 P §4.5 標記 |
| **M6 Analysis** | 12/04–12/16 | WP-B5（RQ1）、WP-C5（RQ2）、WP-A5（RQ3）；交叉審閱 | 每個主要對照（`04` §3.6）都有表格、session 點與敏感度 |
| **M7 Report & Slides** | 12/12–12/27 | Final report、slides、reproducibility 驗證 | 12/28 提交 report 與 source |

**未知風險**：課堂報告在最後四週，各組日期尚未公布（UNKNOWN，PL `course_requirements.md`）。若報告早於 M6，簡報只呈現 E0 與已完成的 replicates，並明確標示「部分資料、非最終結論」。

## 2. Dependency Graph

```mermaid
flowchart TB
  M0["M0 Contract freeze"] --> WP0["WP-0 Starter skeleton (A)"]

  WP0 --> B1["WP-B1 Matrix/views (B)"]
  B1 --> B2["WP-B2 Planner (B)"]
  WP0 --> A4["WP-A4 FP64 reference (A)"]
  B2 --> B3["WP-B3 FP32 kernel (B)"]
  A4 --> B3
  WP0 --> B4["WP-B4 INT64 / quant reference / tolerance (B)"]

  B1 --> A1["WP-A1 Quantization (A)"]
  B4 --> A1
  B2 --> A2["WP-A2 INT8 kernel (A)"]
  B4 --> A2

  WP0 --> C1["WP-C1 Affinity + CallerPlacement (C)"]
  C1 --> C2D["WP-C2a Executor base + Direct (C)"]
  B2 --> C2D
  C2D --> C2S["WP-C2b Spawn (A; review C)"]
  C2D --> C3["WP-C3 Pool (C)"]
  C2S --> C4["WP-C4 Stress / fault tests (C)"]
  C3 --> C4

  A1 --> A3["WP-A3 Operator (A)"]
  A2 --> A3
  B3 --> A3
  C2D --> A3

  A3 --> C5["WP-C5 E2a sequence (C)"]
  C3 --> C5

  A3 --> E0["E0 gate"]
  C4 --> E0
  C5 --> E0
  PL["Platform selection DF-01..03"] --> E0
  E0 --> PI["Pilot"] --> FM["Formal campaign"]

  WP0 --> B5["WP-B5 Analysis core + RQ1 (B)"]
  FM --> B5
  B5 --> A5["WP-A5 RQ3 (A)"]
  B5 --> C5A["RQ2 analysis (C)"]
```

**關鍵路徑**〔R1, F14〕：WP-0 → B1 → B2 → C2a（executor 基底＋Direct）→ **C3 Pool** → C4 → E0 gate → formal。r0 把 Pool 放在 Spawn 之後，R1 改成 Spawn 與 Pool 都只依賴 C2a，**Pool 不再等待 Spawn 完成**，關鍵路徑少一整段。Pool 仍是最長的一段，因此：

1. C 從 M1 第一天就用 ProbeJob 開發，不等任何 kernel；C2a 完成後專心做 Pool（關鍵路徑）。Spawn（WP-C2b）自 2026-11-14 起由 A 實作、C 審查，與 Pool 平行；A 需要 C2a 的 `worker_start` helper 介面先穩定。
2. A3 先只依賴 Direct 完成整合測試，Spawn／Pool 完成後再擴充同一組測試。
3. 平台選擇（DF-01～DF-03）與程式開發平行進行，最晚 11/21 決定。

## 3. Proposed First Implementation Milestone：M1 Executable Skeleton

**目的（白話）**：在三人開始寫核心程式前，先有一個「能編譯、能跑測試、而且測試結果誠實」的空殼。之後每個人都只是在自己的檔案裡把 stub 換成實作。

**前提**：M0 通過（`08` §6 全部勾選）。在此之前不建立任何程式。

| 項目 | Exit criteria |
|---|---|
| 結構 | `01` §1 的目錄與檔案全部存在；`docs/MODULE_RESPONSIBILITIES.tsv`（原 `docs/OWNERSHIP.tsv`）與 `06` §7 一致 |
| Headers | `include/cpulp/*.hpp` 依 `02` v1.0 完整宣告，可被 `#include` 並編譯 |
| Stubs | 〔R1／R1.1, F05／N03〕每個 WP 函式都有 stub：回傳 `Status` 者用 `CPULP_STATUS_STUB(...)`，其他（含 `void noexcept` kernels）用 `CPULP_STUB(...)`；**沒有空本體 stub、沒有手寫 `kNotImplemented`、沒有任何 WP 的演算法**；`check_stubs.py` 的 source 與 binary 計數都等於 WP 函式總數 |
| Build | 六個 presets（`07` §3）都能 configure 與 build，沒有 warning（`-Wall -Wextra -Wpedantic -Wshadow`） |
| Tests | `ctest --preset <p>`：每個 E0 ID 一個 CTest test（〔R1.1, N04〕依 `tests/e0_registry.tsv`）；Starter 自己的 cases（E0-U-STATUS-01、E0-U-CFG-01～03、E0-U-RAW-01～04、E0-U-SHA-01、E0-U-STUB-01～04、E0-U-GATE-01～05）**PASS**；其他 cases 顯示 **Not Run**；**沒有任何 FAIL，也沒有任何未實作功能被標成 PASS**；`e0_gate.py` 對 skeleton 的判定必須是 FAIL |
| Config | `python3 scripts/expand_matrix.py --check` 輸出 E1 108、E2 30、E3 26、主矩陣 164、E2a 18，並通過結構檢查 |
| Build identity | 〔R1, F01〕每個 preset 的 `build_info.json` 含 `source_rev`、`source_tree_sha256`、`build_variant_id`、`binaries` SHA-256、`stub_count`；同一 source 的不同 presets 得到不同 `build_variant_id`、相同 `source_tree_sha256`；〔R1.1, N05〕`binaries` 在 clean 與 incremental build 後都等於直接 `sha256sum` 的結果 |
| Artifacts | 〔R1.1, N02〕任何 runner／gate 命令在 `--artifacts-root` 指向 repo 內部時拒絕執行；執行兩次 pilot session 後 `git status --porcelain` 仍為空 |
| 審查 | A 逐檔審查；B 審 `matrix`／`partition`／`kernel_fp32` 宣告；C 審 `affinity`／`executor` 宣告與 `tests/support` |
| Git | A 手動 commit 並 push 到 `main`（已完成）；建立 `contract-v1.0` tag（尚未建立） |

## 4. M2：FP32 Direct 垂直切片

**目的**：用最短路徑證明整條管線（views → plan → kernel → executor → operator → validation → raw data）能運作。

| 項目 | Exit criteria |
|---|---|
| 必須完成 | WP-B1、WP-B2、WP-B3、WP-A4、WP-C1、WP-C2a（executor 基底＋Direct）、WP-A3 的 `linear_fp32` |
| 測試 | E0-U-MAT、E0-U-PLAN、E0-U-F32、E0-U-AFF、E0-I-OPF32（Direct，含 OPF32-06）在 `dev-debug` 與 `dev-asan` PASS（E0-U-MAT-10 的注入部分依 `06` WP-B1 屬整合驗收）；E0-I-SCOPE-01 的 FP32 部分在 `trace` build 通過（只算元件檢查；W8A8 部分完成後整個 ID 才 PASS，`06` §1 第 7 條） |
| Runner | `cpulp_bench --mode=pilot` 能對一個 q-like M=8 FP32 Direct 配置輸出 raw CSV 與 manifest，且 `validate_raw.py` 通過（**pilot 資料只用於檢查工具，不分析**） |
| 平行進行 | WP-A1、WP-B4、WP-C3 Pool（C，優先）與 WP-C2b Spawn（A）已開始，並至少有第一批測試 PASS |

## 5. 進度落後時的處理順序

依 Proposal「若進度不足，優先取消選配項目」（P §8）：

1. 取消所有選配 diagnostics（DF-07）。
2. 精簡分析的附加圖表（保留 `04` §3.6 的主要對照）。
3. 工作量退路（`06` §2）：WP-C2b Spawn 已於 2026-11-14 改由 A 實作（使用 C2a 的 worker 啟動 helper），Spawn 的注入測試 E0-S-FAULT-03 隨之由 A 撰寫，fault hook 仍由 C 提供。剩下的退路：fault injection 的 restore 注入測試（E0-S-FAULT-04）改由 A 撰寫、C 實作 hook。
4. **不得**刪減 164 個主配置與 18 個 E2a cells 的定義；平台不足造成的缺測依 P §4.5 標記，不以其他配置替代。
5. 若連 6 個 sessions 都無法完成，屬於偏離 Proposal 的決定，必須由三人共同決議、記入 CHANGELOG，並在 final report 明確說明。

## 6. 整合節奏

| 項目 | 內容 |
|---|---|
| 整合日 | 每週三、日由 A（整合協調）整合（`07` §9.2）；每次只合併一個 WP 的一個版本 |
| 同步會議 | 每週兩次、每次 15 分鐘：每人報告「完成／卡住／需要誰的介面」 |
| Teach-back | 每個 WP 合併前，主要實作者對另外兩人做 10 分鐘講解（`06` 各 WP 的 Teaching 欄） |
| 契約變更 | 只走 CCR（`07` §9.4）；不在整合日臨時修改 public header |
