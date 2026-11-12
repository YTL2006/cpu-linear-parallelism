# decisions/ — 決策與歷史紀錄索引

本目錄的檔案大多是**逐字保留**的設計與審查紀錄，以維持可追溯性；本索引說明每份檔案目前的效力。
日常開發只需要「目前有效」那一欄。

## 目前有效

| 檔案 | 內容 | 效力 |
|---|---|---|
| [DECISIONS.md](DECISIONS.md) | F-01～F-20（Proposal 固定的研究條件）、D-01～D-46（設計選項與提議預設值）、DF-01～DF-10（延後決定）、C-01～C-12（來源差異） | 契約的一部分。D-xx 的「提議預設」即目前 Starter 實作所依據的值；正式凍結（`contract-v1.0`）尚未完成 |
| [RISKS.md](RISKS.md) | R-01～R-16 風險與緩解 | 有效；部分「目前尚無程式」的描述寫於設計階段 |
| [M1_CONTRACT_ERRATA.md](M1_CONTRACT_ERRATA.md) | Starter 實作時對契約的釐清：C1–C3、R2-E1～R2-E4 | 程式已依這些 errata 實作；各項的核准狀態以該檔標示為準（見下方「待確認」） |
| [CHANGELOG.md](CHANGELOG.md) | 版本紀錄、`FROZEN-SHA256` 凍結雜湊（由 `scripts/formal_preflight.py` 讀取）、Contract Freeze Checklist | 有效。`FROZEN-SHA256` 行的格式是機器介面，修改前先看 `formal_preflight.py` |

## 歷史紀錄（保留以便追溯，不代表目前狀態）

| 檔案 | 內容 | 讀的時候注意 |
|---|---|---|
| [ARCHITECTURE_DECISIONS.md](ARCHITECTURE_DECISIONS.md) | 設計階段的架構總覽（規劃文件 `00`）：AD-01～AD-21 決策理由、當時的 repository inventory | 寫於尚未有任何程式時；「本機沒有 clone」「沒有任何程式被實作」與其中的本機路徑都是當時狀態。目前架構見 [../ARCHITECTURE.md](../ARCHITECTURE.md) |
| [TRANSCRIPTION_SHA256.tsv](TRANSCRIPTION_SHA256.tsv) | 規劃文件轉寫進 repo 時的 SHA-256 對照 | 記錄的是轉寫當下的雜湊；之後經修改的 process 文件不再相符 |

`ARCHITECTURE_DECISIONS.md` 是原 `docs/ARCHITECTURE.md` 的逐字搬移，SHA-256 仍為
`1e20f65312dc53195503c896b2f22d0215fa637e946abd9035e3fe39d9b4386b`，與轉寫紀錄相同。

## 待確認

- R2-E1～R2-E4 已接受為 Starter-development 實作規則，尚未等同正式 Contract v1.0。C1–C3 已由 Starter 採用，但在 Errata 仍標為 PROPOSED，待團隊確認正式契約凍結時的核准狀態；以 `M1_CONTRACT_ERRATA.md` 為單一狀態來源。
- `DECISIONS.md` 的 D-42 與 `ARCHITECTURE_DECISIONS.md` 的 AD-20 仍寫舊名稱 `docs/OWNERSHIP.tsv`／`scripts/check_ownership.py`（逐字保留）；目前的名稱是 `docs/MODULE_RESPONSIBILITIES.tsv`／`scripts/check_responsibilities.py`，欄位 `owner` 改為 `implementer`，規則不變。
- `M1_CONTRACT_ERRATA.md` 與 `ARCHITECTURE_DECISIONS.md` 內的本機絕對路徑是撰寫當時的規劃目錄，不在 repo 內。
- `adr/` 與 `ccr/` 子目錄尚未建立；第一份 CCR 提出時再建立 `ccr/CCR-001.md`。
