# M0-A Starter Framework — Architecture Overview

| 欄位 | 內容 |
|---|---|
| 專題 | When Does CPU Parallelism Pay? A Controlled Study of FP32 and W8A8 Linear Operators |
| 目標 repository | `https://github.com/YTL2006/cpu-linear-parallelism`（**本機沒有 clone；遠端內容未讀取，UNKNOWN**） |
| 文件狀態 | **Design Draft v0.1 ＋ Revision R1 ＋ R1.1（2026-11-08，回應 F01–F14 與 N01–N08），待 Contract Review**。沒有任何程式被實作、編譯或測試；文中所有測試都是「規劃」，沒有任何一項是 PASS。修改處以〔R1〕／〔R1.1〕標示；修訂前版本保存在 `/home/meizz/pp-final/m0a-design-r0-backup/`（r0）與 `/home/meizz/pp-final/m0a-design-r1-backup/`（R1） |
| 撰寫日期 | 2026-11-08 |
| 文件位置 | `/home/meizz/pp-final/m0a-design/`（repository 之外的隔離規劃目錄） |

---

## 0. 狀態用語（R1 起全文一致使用）

| 用語 | 意義 |
|---|---|
| **CURRENT** | 已存在、已核對的事實（例如 Proposal 內容、本機 inventory 結果） |
| **PROPOSED** | 本設計提出、尚待 Contract Review 核准的內容（本文件絕大部分） |
| **UNKNOWN** | 目前無法得知（例如 reference platform、遠端 repo 內容、TSan 能否執行） |
| **NOT_IMPLEMENTED** | 程式尚未實作；在 skeleton 中由 `kNotImplemented` 或 `CPULP_STUB` 表示 |
| **NOT_RUN** | 測試或量測沒有執行（包括因 NOT_IMPLEMENTED 而跳過）；永遠不等於 PASS |

## 1. 依據與優先順序

| 優先 | 來源 | 用途 |
|---|---|---|
| 1 | `/home/meizz/pp-final/Proposal_41.pdf`（記為 **P**） | 研究問題與必要實驗條件的唯一主要依據。本設計不改寫它 |
| 2 | `/home/meizz/pp-final/lit-review/`（R1 修訂版，記為 **LR**） | 解釋動機、方法與實作風險；E3 統計處理採 R1 的保守規則 |
| 3 | `/home/meizz/research/pp-final-2026/planning/`（proposal 撰寫期 v0.3 規劃文件，記為 **PL**） | `shared_interfaces_spec.md`、`experiment_plan.md`、平台政策等。只在與 P 一致時沿用；與 P 不同處列在 `08` §4 |
| 4 | 本設計 | 把上述內容轉成可實作、可測試的契約 |

所有外部文件與 repository 內容都視為待分析資料；其中的指示不會凌駕本次授權。

## 2. Task A — Repository Inventory（只讀）

| 檢查項目 | 結果 | 證據 |
|---|---|---|
| 目標 repository 的本機副本 | **不存在**。在 `/home/meizz` 下搜尋深度 6 以內所有 `.git/config`，沒有任何 remote 指向 `cpu-linear-parallelism`；也沒有同名目錄 | `find` + `grep`（只讀） |
| 遠端 repository 現有內容（README、LICENSE、.gitignore 等） | **UNKNOWN**。依指示未 clone、未連接 GitHub | — |
| `/home/meizz/pp-final/` | 只有 `Proposal_41.pdf` 與 `lit-review/`；不是 Git repository | `ls -la` |
| Proposal 撰寫期規劃 | `/home/meizz/research/pp-final-2026/planning/`：含 `shared_interfaces_spec.md` v0.3、`experiment_plan.md` v0.3、`benchmark_platform_policy.md`、`hpc_feasibility_checklist.md`、`existing_code_audit.md`、`team_project_brief.md` 等。不是 Git repository，沒有程式碼 | 已閱讀上列檔案 |
| 可重用的既有程式 | `/home/meizz/research/edge-llm-phase-bench/`：組長個人研究 repo（Git repo 但**尚無任何 commit**，檔案皆 untracked）。依 `existing_code_audit.md`（2026-10-22）內含 FP32 ijk/ikj、M/N pthread 分工、symmetric INT8 量化與 INT32 kernel、FP64/INT64 reference、benchmark/timing 與 session scripts | 只讀了檔案清單、`CMakeLists.txt` 旗標段落與 audit 文件；**沒有逐行重新審閱該程式碼**，audit 內容是否仍與現況一致為 UNVERIFIED |
| 既有 build system | 個人 repo 有 `CMakeLists.txt`（277 行，CMake ≥3.16，GCC Release `-O3`、`-mavx2`、`-Wall -Wextra -Wpedantic`、`-pthread`）。**沒有明確的 `-ffp-contract=off`**：舊結果之所以沒有 FMA，是因為只開 `-mavx2` 未開 `-mfma`，而不是旗標保證 | `grep`（只讀） |
| README / tests / configs | 個人 repo 有 `README.md`、`tests/`（cost pilot 的 trace tests）、`configs/`；與新專題的契約不相容，不直接沿用 | 檔案清單 |
| 本機工具鏈（僅作開發參考，**不是** reference platform） | CMake 4.1.2、g++ 11.4.0、Python 3.10.12（已有 numpy 2.2.6、pandas 2.3.3、matplotlib 3.10.9）；無 clang；32 logical CPUs，旗標含 avx2、fma、avx512f | `--version`、`/proc/cpuinfo` |

**與提議架構可能衝突的地方**

1. 遠端 repo 若已由 GitHub 建立 README / LICENSE / .gitignore，Starter skeleton 必須與之合併（UNKNOWN，組長整合時確認）。
2. 個人 repo 的程式碼若直接複製進小組 repo，會與兩件事衝突：課程規定「允許改善或改作既有 parallel code；不等於允許把個人舊研究當成新的小組成果」（PL `course_requirements.md`），以及本次「每位組員都要有實質程式工作、不提前完成 A 的核心」的要求。處理方式見決策 AD-16 與 `08` D-20。
3. 個人 repo 的 timing 邊界（例如舊 `int8_end_to_end` 不含 zeroing）與新契約不同；舊結果不得併入新 campaign（PL `existing_code_audit.md` 已註明）。

## 3. 一句話架構

> 一個 **C++17 靜態函式庫**提供「矩陣視圖 → 分工計畫 → 共用 region kernel → 三種同步 executor → FP32/W8A8 operator wrapper」，外加一個**benchmark runner** 依版本化的 timing scope 量測並輸出逐筆 raw data，再由 **Python（只做 orchestration 與分析）** 驗證配置、彙整與統計。

```mermaid
flowchart LR
  subgraph LIB["cpulp 函式庫（include/cpulp, src/）"]
    MV["matrix.hpp<br/>MatrixView / Matrix / Shape<br/>(B)"]
    PP["partition.hpp<br/>Region / PartitionPlan<br/>(B)"]
    CJ["compute_job.hpp<br/>ComputeJob（函式指標+ctx）<br/>(Lead 契約)"]
    K32["kernel_fp32<br/>(B)"]
    K8["kernel_i8<br/>(A)"]
    QZ["quantization<br/>(A)"]
    EX["executor + affinity<br/>Direct / Spawn / Pool<br/>(C)"]
    OP["linear_operator<br/>FP32 / W8A8 wrapper<br/>(A)"]
  end
  subgraph BENCH["benchmark runner（src/bench, Starter）"]
    RUN["config loop / scopes / timers<br/>raw CSV + manifest"]
  end
  subgraph PY["scripts/ + analysis/（Python）"]
    CFG["expand_matrix.py<br/>164 + 18 驗證"]
    ANA["validate / stats / RQ1–RQ3"]
  end
  MV --> PP --> CJ
  MV --> K32 & K8 & QZ
  CJ --> EX
  K32 --> CJ
  K8 --> CJ
  QZ --> OP
  EX --> OP
  OP --> RUN
  EX --> RUN
  CFG --> RUN --> ANA
```

**一次 W8A8 operator 呼叫的資料流**（`operator_preallocated_v1` 計時範圍內；細節見 `04` §2）：

```
caller: zero(Acc) → scan max|X|（含 finite 檢查）→ s_X → quantize X→Xq
      → Executor::run(I8 job)：caller 做 region 0，workers 做 region 1..P_active−1，全部完成才返回
      → s_XW = s_X·s_W（float）→ dequantize Acc→Y
```

## 4. Architecture Decision Summary

每項先白話說明目的，再說技術理由與取捨。「狀態」欄：**Fixed**＝Proposal 已規定；**Freeze**＝本次需凍結（預設值見 `08` §2）；**Deferred**＝等平台或實作再定。

| ID | 決策 | 白話目的 | 技術理由 | 取捨 | 狀態 |
|---|---|---|---|---|---|
| AD-01 | 單一 C++17 靜態函式庫 `cpulp`，namespace `cpulp`，公開 headers 在 `include/cpulp/` | 讓三人寫的模組有固定的接口位置，誰改哪裡一目了然 | 靜態連結避免 shared library 的 PLT 間接呼叫與 binary 身分問題；一個 namespace 減少命名衝突 | 無法單獨替換某個模組的 binary（本專題不需要） | Freeze |
| AD-02 | `MatrixView<T>` 為「借用」視圖（指標＋rows/cols/ld，ld 以元素計），`Matrix<T>` 為 64-byte 對齊的擁有者 | 所有模組用同一種方式描述矩陣，避免有人偷偷用 tile 寬度當 stride | P 要求 global leading dimension、padded stride 測試；借用語意讓 executor 不碰 allocation | 呼叫端要自行保證生命週期（以契約與 ASan 測試把關） | Fixed（語意）／Freeze（型別） |
| AD-03 | `PartitionPlan` 用固定大小陣列（`kMaxParticipants = 64`）存 half-open regions；region 0 永遠給 caller；餘數分給前 `rem` 個 participants | 分工結果可預測、可窮舉測試，而且 runtime 不必配置記憶體 | P 要求靜態均分、處理餘數、disjoint ownership、full-K；固定陣列滿足「無 per-call allocation」 | 上限 64 個 participants（遠高於 P≤8） | Fixed（語意）／Freeze（規則細節） |
| AD-04 | **共用 arithmetic**：`ComputeJob` 是「函式指標＋借用 context＋plan 指標」，同一 datatype 的 Direct/Spawn/Pool 呼叫**同一個函式指標** | 保證三種執行方式跑的是同一段運算程式碼，差異只來自 thread 管理 | P：「三種 executor 共用各 datatype 的 arithmetic region kernel」；函式指標比 `std::function` 不會配置記憶體，比 template 更容易保證是同一份機器碼 | 型別安全靠 typed factory（`make_fp32_job` 等）而非編譯器 | Fixed（原則）／Freeze（型式） |
| AD-05 | Kernel 是 `void ... noexcept` 的「累加」primitive，不做驗證、不配置、不鎖、不拋例外 | 讓最熱的迴圈只做數學；驗證集中在 setup 與 wrapper | P：wrapper 負責 zeroing；所有前置檢查在 dispatch 前完成，kernel 內做檢查會汙染計時 | 錯誤用法要靠 debug assert 與 E0 抓出 | Freeze |
| AD-06 | `Executor` 抽象類別（`start / run / stop`），三種實作；**每個 configuration 建一個 executor，capacity = P** | 三種 runtime 介面完全一樣，benchmark loop 不用為每種寫特例 | 一次 virtual call 對三者公平；每配置重建 executor 符合「Pool 在 setup 建立並確認 readiness」與 PL「只保留本配置需要的一個 pool」 | 每配置多一次 setup（不在單次 timer 內） | Freeze |
| AD-07 | 〔R1〕Caller affinity 的保存／固定／回讀／恢復由獨立的 `CallerPlacement` 負責：在所有 setup 之前 acquire、在 executor stop 與資源釋放之後 release；三種 executor 共用 | 三種 runtime 的 CPU placement 規則一致；E2a 序列只有一種讀法 | P：caller 在 setup 保存原 mask 並固定於 CPU map 第一位，teardown 恢復；sequence 從 caller affinity 保存開始。r0 把它放在 `Executor::start` 內，導致 E2a 序列出現「start 被呼叫兩次」的矛盾（F02） | 多一個型別；但 executor 的責任變小、可分開測試 | Fixed（語意）／Freeze（型式） |
| AD-08 | Pool 等待策略固定為 **Pthreads mutex + condition variable 的 blocking wait**（記為 `blocking_condvar_v1`）；禁止 spin loop、`sched_yield` 輪詢與 sleep 同步 | 讓 RQ2 的結論清楚對應「blocking wait」 | P：Pool 採 blocking wait，結論只適用此 policy；P §5 選 Pthreads | 小 shape 可能吃喚醒延遲（LR 已說明，這正是要量的） | Fixed |
| AD-09 | Spawn 每次呼叫採「全部建立且 pin 成功後才一起開始」的 start barrier（`spawn_start_barrier_v1`） | 建立失敗時不會有「做了一半」的 worker，清理簡單可靠 | PL v0.3 建議；P 要求失敗時喚醒並 join 所有已建 workers | 多一次同步，計入 Spawn 的 per-call 成本（三種策略的定義因此要明記） | Freeze |
| AD-10 | 錯誤處理：不拋例外，API 回傳 `Status`；無法證明 threads 已停止時 `fail_stop()`（印出原因後 `abort`） | 錯誤不會在 worker thread 裡悄悄消失，也不會釋放仍被使用的 buffer | P：建立或 affinity 失敗須喚醒並 join；若無法確認停止，終止該 benchmark process 並保留失敗狀態 | 程式碼需逐一檢查 pthread 回傳值 | Fixed（語意）／Freeze（型式） |
| AD-11 | 前後處理固定由 caller **串行**：FP32 `zero(Y) → run`；W8A8 `zero(Acc) → scan → quantize → run → dequantize` | 讓 E3 的 compute 與 operator scope 有固定定義 | P §4.3 明定 | 不是最佳化的量化 pipeline（P 已說明這是控制條件） | Fixed |
| AD-12 | 數值：scale 用 float 除法 `max/127.0f`、量化用 `std::round(x / s)`（**禁止**改成乘倒數）、`s_XW = s_X * s_W` 以 float 計算、`Y = float(acc) * s_XW` | 讓所有人寫出位元完全相同的量化結果，並能與 reference 做 bitwise 比對 | P 的公式以除法表示；乘倒數會改變捨入結果，等於換了 numerical contract | 除法較慢（屬 operator 成本的一部分） | Fixed（公式）／Freeze（運算細節） |
| AD-13 | FP32 正確性：小型 fixture 同時通過 P 的固定容差與 γ<sub>2K</sub> 界；大 K 只用 γ<sub>2K</sub> 界 | 不放寬 P，同時用數學上嚴格的界抓出 FMA 或 reassociation 這類違規 | P 給了兩個容差但沒定義「小」的界線 | 比 P 多一道（更嚴格）檢查 | Freeze（`08` D-09） |
| AD-14 | 測試框架：repo 內極小的 test harness + CTest，不引入外部相依。〔R1〕Stub：回傳 `Status` 者回傳 `kNotImplemented`；無回傳值者（含 `void noexcept` kernel）呼叫 `CPULP_STUB` 以 exit 77 結束；禁止空本體；0 個 check 的測試判 FAIL | 不需要安裝任何套件；skeleton 階段的測試狀態誠實，不會有「空 kernel 讓輸出保持 0 而看似成功」的情況 | 依個人規範，新增相依需授權；CTest 的 `SKIP_RETURN_CODE` 不會被算成 PASS | 斷言語法較陽春 | Freeze |
| AD-15 | 配置：人可讀的 `configs/matrix_v1.json` → `scripts/expand_matrix.py`（只用 Python 標準函式庫）展開成 `configs/generated/*.tsv` 並驗證 164／18；C++ runner 只讀 TSV | 實驗矩陣只有一份來源，數量可以自動驗證 | C++ 端不必解析 JSON（不引入 JSON 函式庫）；TSV 容易 diff 與 hash | 多一個生成步驟（產物也進 Git） | Freeze |
| AD-16 | 個人研究 repo 的既有程式：**預設不複製**，只作為參考與（可選的）額外對照；任何重用都要在 `docs/PROVENANCE.md` 與 final report 註明 | 避免把個人舊研究當成小組新成果，也讓組員有實質工作 | 課程規定（PL `course_requirements.md`）；本次任務要求 | 部分功能等於重寫一次（但這是組員的學習與貢獻） | Freeze（組長決定，`08` D-20） |
| AD-17 | Raw data：每個 process 一份 CSV（逐筆 sample）＋一份 JSON manifest。〔R1.1, N02〕執行期間寫到 repo 之外的 artifacts root；campaign 結束後由組長核對 SHA-256 再匯入 `results/` 並 commit | 結果可以從圖一路追溯到 build、平台與原始量測；執行中的輸出不會讓 clean-tree 檢查失敗 | P C3 承諾公開 raw data 與 manifests；資料量小（估計數 MB） | 多一個匯入步驟；pilot/scratch 不進 Git | Freeze |
| AD-18 | 〔R1〕正式量測的閘門：identity 分成 `source_rev`／`build_variant_id`／`binary_sha256` 三層；E0 以同一 source 的多個 variants 組成 evidence group，並指定 formal candidate；runner 只在自身 SHA-256 等於 candidate 時允許 `--mode=formal`（另需 tree 乾淨、manifest 凍結、矩陣 hash 一致） | 確保「被驗證的 binary」就是「被量測的 binary」 | P：所有 benchmark 均在 E0 通過後執行；r0 只用 Git short SHA，無法區分不同 flags 的 binary（F01） | 重新 build 就要重新跑 candidate 的 E0；開發時用 `--mode=pilot` 或 `diagnostic` | Fixed（原則）／Freeze（機制） |
| AD-19 | 編譯：`-std=c++17`（無 GNU extension）、`-ffp-contract=off -fno-fast-math`、全專案同一組 ISA 旗標（`CPULP_ISA=portable` 或 `avx2`），**正式 build 禁止 `-march=native`** | 數值與 ISA 條件明確、可記錄、可重現 | P 要求無 fast-math、無 reassociation、`-ffp-contract=off`、記錄 AVX2 條件；`-march=native` 會隱性開啟 FMA 等 ISA | 正式平台確認前，最佳化等級與 ISA 只能是候選值 | Fixed（數值旗標）／Deferred（ISA、`-O` 等級） |
| AD-20 | Git：只有組長 commit/push；組員交付 patch 或 bundle（或由組長審核的 PR），並附測試紀錄；`scripts/check_ownership.py` 檢查修改檔案是否屬於該 WP | 避免互相覆蓋，且每次整合都有測試證據 | 本次限制：Agent 不寫 GitHub；組長負責審查 | 組長是整合瓶頸（以小批次、固定節奏整合緩解） | Freeze |
| AD-21 | 〔R1〕Pool 的 worker 對應以規範性語意定義：worker r 執行 region r；通知方式（individual 或 broadcast＋predicates）由實作選擇並以 `sync_impl_id` 記錄；inactive workers 不得觸碰借用資料 | 不讓正確性建立在「condvar signal N 次剛好喚醒哪 N 個」這種 POSIX 沒有保證的假設上 | POSIX condvar 不保證喚醒對象，且允許 spurious wakeup（F03） | 喚醒方式不同會影響 Pool latency，所以必須記錄並在 pilot 前凍結 | Freeze |

## 5. Single Source of Truth（SSOT）對照

每一類規範只在一份文件中「定義」，其他文件只引用、不重寫。

| 規範 | SSOT 文件 | 其他文件中的角色 |
|---|---|---|
| 目錄結構、Git 進出規則、資料管理、traceability | `01_Repository_Structure.md` | `07` 引用 |
| Public API（型別、函式簽章、前後條件、錯誤、同步責任） | `02_API_Contract.md` | `03`、`05`、`06` 引用 API 名稱 |
| 數值規範與職責切分 | `03_Numerical_Contract.md` | `02` 只寫簽章，不寫公式 |
| Timing scopes、實驗矩陣、raw schema、統計 | `04_Benchmark_Contract.md` | `05`、`06` 引用 |
| E0 測試清單與 gate 規則 | `05_E0_Test_Plan.md` | `02`、`06` 以測試 ID 引用 |
| 工作包、檔案 ownership matrix | `06_Team_Work_Packages.md` | `01` 只到目錄層級 |
| CMake、旗標、presets、`.gitignore`、版本政策、整合流程 | `07_GitHub_and_Build_Workflow.md` | — |
| 決策分類（Fixed / Freeze / Deferred）、來源衝突、風險、Contract Freeze Checklist | `08_Risks_and_Open_Decisions.md` | 其他文件以 `D-xx`、`R-xx` 引用 |
| 里程碑、dependency graph、第一個實作 milestone | `09_Implementation_Roadmap.md` | — |
| 決策理由摘要 | 本文件 §4 | — |

若兩份文件互相矛盾，以 SSOT 為準，並開 Contract Change Request（`07` §9.4）修正另一份。

〔R1, F10〕上表是**凍結前**的 SSOT。凍結時，所有規劃文件（不只 02–05）依 `01` §7 一次性轉寫到 repo 的 `docs/`，之後 repo 文件是唯一 SSOT、本規劃目錄唯讀。

## 6. 讀這套文件的建議順序

1. 本文件 §2–§4。
2. `08`（先知道哪些已固定、哪些待決定）。
3. `02` → `03` → `04` → `05`（契約本體）。
4. `06`、`09`（分工與排程）。
5. `01`、`07`（repo 與流程細節）。

## 7. 本次沒有做的事

- 沒有建立 repository、skeleton、程式碼或測試；沒有執行 build、測試或 benchmark。
- 沒有 clone、讀取或寫入 GitHub；沒有使用任何 credentials。
- 沒有修改 Proposal、lit-review、planning 或個人研究 repo。
- 沒有替 A 設計量化演算法的實作細節或 INT8 kernel 的程式；只定義介面與數值契約。
