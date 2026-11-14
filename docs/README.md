# 文件導覽

依你現在要做的事選一條路。每份完整規格只在一個地方維護（標 ★ 的是權威來源），其他文件只做簡述與連結。

## 我要開始寫程式

0. [team/README.md](team/README.md)：三人共用的專題導讀，以及各自的作業說明 [A_SPEC.md](team/A_SPEC.md)、[B_SPEC.md](team/B_SPEC.md)、[C_SPEC.md](team/C_SPEC.md)（第一個檔案、第一個函式、第一個 test）。
1. [GETTING_STARTED.md](GETTING_STARTED.md)：環境、build、看懂測試結果、只跑自己模組的 tests、示範實作路徑（A／B／C 各一條）。
2. 自己模組的 header（`include/cpulp/*.hpp`）與 [contracts/API.md](contracts/API.md) 對應章節。
3. 自己的工作包條件：[process/WORK_PACKAGES.md](process/WORK_PACKAGES.md)。

## 我要理解架構

- [ARCHITECTURE.md](ARCHITECTURE.md)：MatrixView → PartitionPlan → ComputeJob → Executor → Operator 的資料流、三種 Executor 的公平比較、目前完成度。
- [decisions/ARCHITECTURE_DECISIONS.md](decisions/ARCHITECTURE_DECISIONS.md)：設計階段每項取捨的原始理由（AD-01～AD-21；歷史文件）。

## 我要了解實驗

- [EXPERIMENTS.md](EXPERIMENTS.md)：RQ1–RQ3、E0–E3、164＋18 個配置、timing scope 的直觀說明。
- ★ [contracts/BENCHMARK.md](contracts/BENCHMARK.md)：精確規則。

## 我要查規格（契約）

| 文件 | 內容 | 常見用途 |
|---|---|---|
| ★ [contracts/API.md](contracts/API.md) | Public API：型別、簽章、前後條件、錯誤碼、thread 規則（C0–C6） | 實作前確認函式該回傳什麼 |
| ★ [contracts/NUMERICAL.md](contracts/NUMERICAL.md) | FP32 與 W8A8 的數值規則、容差、職責切分 | 量化公式、FP32 容差 |
| ★ [contracts/BENCHMARK.md](contracts/BENCHMARK.md) | Timing scopes、實驗矩陣、raw schema、統計 | Scope 起訖點、配置數 |
| ★ [contracts/E0_TESTS.md](contracts/E0_TESTS.md) | 每個 E0 ID 要測什麼、gate 規則、registry | 寫測試 |

契約內文保留設計階段的寫法：以 `02`、`05` 之類的編號互相引用（對照表見 [GLOSSARY.md §4](GLOSSARY.md)），
並以「Owner：B」標示模組的主要實作者。契約內容以這四份文件為準，修改需走 CCR。
人員分工以 [MODULE_RESPONSIBILITIES.tsv](MODULE_RESPONSIBILITIES.tsv) 為準：Executor 基底／Direct／Pool 由 C 實作；Spawn/Join（WP-C2b）自 2026-11-14 起由 A 實作、C 審查。

**規則互相衝突時，依下列順序判斷：**

1. [decisions/M1_CONTRACT_ERRATA.md](decisions/M1_CONTRACT_ERRATA.md) 中標為 ACCEPTED 的項目（目前是 C1–C3 與 R2-E1～R2-E4，都是 Starter-development 規則），優先於契約與 process 文件中衝突的舊文字。契約裡受影響的句子後面已加「〔目前規則〕」註記。
2. 其他情況以四份契約的目前文字為準。
3. errata 中標為 PROPOSED 的項目，以及契約中標「〔提議，待組長核准〕」的段落，在組長核准前**不算**凍結的契約。目前沒有這類項目；之後若出現，會列在 [decisions/README.md](decisions/README.md)「待確認」。
4. `decisions/` 中的歷史紀錄（例如 `TRANSCRIPTION_SHA256.tsv` 的雜湊、`ARCHITECTURE_DECISIONS.md`）描述當時的狀態，不代表目前規則。

## 我要協作與交付

- [../CONTRIBUTING.md](../CONTRIBUTING.md)：分工、分支、審查、測試與整合方式、CCR。
- ★ [MODULE_RESPONSIBILITIES.tsv](MODULE_RESPONSIBILITIES.tsv)：每個路徑的主要實作者、reviewer 與 WP（由 `scripts/check_responsibilities.py` 讀取）。
- ★ [process/BUILD_AND_WORKFLOW.md](process/BUILD_AND_WORKFLOW.md)：CMake、flags、presets、build identity、E0 與 formal 流程。
- [process/ROADMAP.md](process/ROADMAP.md)：里程碑與相依關係。
- [process/REPOSITORY.md](process/REPOSITORY.md)：目錄責任、結果資料管理、traceability。
- [PROVENANCE.md](PROVENANCE.md)：重用既有程式碼的聲明（目前為空）。

## 我要查代號

- [GLOSSARY.md](GLOSSARY.md)：核心術語、RQ／E／WP 代號、規劃編號、歷史版本代號。

## 決策與歷史紀錄

[decisions/README.md](decisions/README.md) 區分「目前有效的決策」與「歷史審查紀錄」。

## 其他目錄說明

- [../analysis/README.md](../analysis/README.md)：分析程式（尚未開始）。
- [../results/README.md](../results/README.md)：結果資料只能事後匯入。
- [../tests/fixtures/README.md](../tests/fixtures/README.md)：gate／stub 負面測試用的合成資料。
