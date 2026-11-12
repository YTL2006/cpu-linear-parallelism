# 08 §5 — Risks（transcribed verbatim from 08_Risks_and_Open_Decisions.md §5）

## 5. Risks

| ID | 風險 | 可能性 | 影響 | 緩解 | Owner |
|---|---|---|---|---|---|
| **R-01** | **時程**：P 原訂 11/12 完成 E0；目前尚無程式，且最後四週有課堂報告與 peer review（報告日期 UNKNOWN） | 高 | 高 | `09` 的平移時程；先做 FP32 Direct 垂直切片；選配一律延後；每週固定整合 | A |
| **R-02** | **Pool 的同步錯誤**（lost wake-up、deadlock、use-after-return、shutdown 漏 join） | 中 | 高 | 契約先凍結可觀測語意；ProbeJob 讓 C 不必等 kernel；E0-S 全套＋ASan＋TSan；設計說明由 A 審查 | C |
| **R-03** | **平台尚未選定**；P=8 的 physical cores、AVX2、binding 可驗證性都是 UNKNOWN | 中 | 高 | `portable` build 先讓開發不受平台影響；平台決定前就跑 `capture_platform.py`；P=8 不足時依 P 標記缺測 | Team |
| R-04 | WSL2 的 pinning 不代表 host core 固定 | 高（若用 WSL2） | 中 | manifest 記錄；在報告限制中說明（P §4.5） | C |
| R-05 | TSan 在新 kernel（WSL2 6.6）與 GCC 11 上可能因 ASLR 設定無法執行（**UNVERIFIED**；目前狀態：尚未嘗試，無 waiver） | 中 | 低–中 | 先嘗試 `setarch $(uname -m) -R ctest -L tsan`（不改系統設定）；仍失敗則依 `05` §7.3 waiver，不標 PASS | C |
| R-06 | Compiler 對 INT8 kernel 與 `std::round` 量化迴圈的向量化結果未知，可能讓 W8A8 很慢 | 中 | 中 | WP-A1／A2 要求附 codegen 證據；這是研究結果的一部分，不得改用手寫 intrinsics（P §4.1） | A |
| R-07 | 契約在實作中漂移（有人私下改 header 或 scope） | 中 | 高 | Ownership 檢查腳本、CCR、版本字串寫入 raw data | A |
| R-08 | C 的工作量過重 | 高 | 高 | `06` §2 的調整與兩個退路 | A、C |
| R-09 | 重用個人研究程式的學術誠信問題 | 低（若遵守 D-20） | 高 | D-20；`PROVENANCE.md` | A |
| R-10 | Traceability 斷裂（dirty build、手改 raw、遺失 manifest） | 中 | 高 | Formal 閘門拒絕 dirty build；raw 只讀；`validate_raw.py` | A |
| R-11 | Formal campaign 的時間或 HPC queue 不足 | 中 | 中 | Pilot 先估算時間；每個 process 只含一個 (family, M)，可分批排程；不完整的 block 整個重做（PL 平台政策） | C |
| R-12 | 小配置（例如 W8A8 q-like M=1）的 latency 接近 timer 或排程雜訊 | 中 | 中 | 記錄 clock period 與最小差；不以平均多次呼叫冒充單次 latency（PL v0.3） | B |
| R-13 | FP32 固定容差在小案例誤報 | 低 | 低 | 固定容差只用良態 fixture；抵消型 fixture 只用 γ 界（`03` §2.2） | B |
| R-14 | 記憶體：up/down 的 FP32 W 為 64 MiB，加上 FP64 reference 與多組 buffers | 低 | 中 | E0-I-REL-01 在正式 binary 上先驗證；每個配置結束即釋放 | C |
| R-15 | GitHub 遠端已有檔案（README、LICENSE）與 skeleton 衝突（UNKNOWN） | 中 | 低 | 組長在建立 skeleton 前先檢查遠端 | A |
| R-16 | 成員環境的 CMake 版本不足 3.21（presets） | 低 | 低 | README 提供不用 presets 的等價命令（`07` §3） | A |

**Critical risks**：R-01、R-02、R-03、R-08。
