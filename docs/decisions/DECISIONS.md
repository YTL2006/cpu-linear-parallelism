# 08 — Risks and Open Decisions（SSOT：決策分類、來源衝突、風險、Contract Freeze Checklist）

---

## 1. Fixed by Proposal（不得擅自改動）

| ID | 研究條件 | 位置 |
|---|---|---|
| F-01 | 研究對象：CPU 上 row-major、dense、無 bias 的 $Y = XW$ | P §3 |
| F-02 | FP32 路徑；symmetric per-tensor W8A8：FP32 輸入與輸出、INT8 operands、INT32 accumulation、weights 可預先準備、activation 每次呼叫重新量化 | P §3 |
| F-03 | 量化公式：$s = \max|x|/127$，全零時 $s=1$；`std::round` half-away-from-zero；clamp [−127, 127]；zero point 0；所有 workers 共用整個 X、W 的 scales | P §4.3 |
| F-04 | $K \cdot 127^2 \le$ `INT32_MAX`；INT32 對獨立 INT64 reference 必須 exact；dequantization 為 `float(Acc) × float(s_X s_W)` | P §4.3 |
| F-05 | 非法或非 finite 的 input、scale、output 必須明確回報失敗 | P §4.3 |
| F-06 | FP32 對 FP64 reference；小案例 $10^{-5} + 10^{-4}|ref|$；Large-K 為 $\gamma_{2K}\sum|x_kw_k| + 10^{-5}$；無 fast-math、無 reassociation、`-ffp-contract=off`；FP32 bitwise parity 為診斷；跨 dtype 報 MAE、RMSE、max-abs、relative-L2、cosine | P §4.3 |
| F-07 | 三種策略：Direct 1T、Spawn/Join（每次 create／pin／join）、Persistent Pool（setup 建立、確認 readiness、**blocking wait**） | P §3、§4.2 |
| F-08 | $P$ = caller + (P−1) workers，無專用 coordinator；記錄 requested P 與 $P_{active}$；M 分工取 min(P, M)、N 分工取 min(P, N)；M=1 的 M 分工退化，不列為多核 scaling | P §4.2 |
| F-09 | M/N 靜態均分 output regions，處理餘數；每個 output 只由一位 participant 寫入並完成全 K；不做 split-K 或 atomic accumulation；N tile 沿用 global leading dimension | P §4.1 |
| F-10 | 三種 executor 共用各 datatype 的 region kernel；未 packing、compiler-vectorized ikj backend；記錄 AVX2 編譯條件；kernel identity、compiler version 與 flags 於正式量測前固定；更換 arithmetic 須重過 E0 並重建 matched baselines | P §4.1 |
| F-11 | Happens-before；返回前 workers 不再引用 borrowed buffers；shutdown/join 後才釋放；一次只接受一個 synchronous job；重複 dispatch 不得遺漏、重做或讀到先前 input | P §4.2 |
| F-12 | Affinity：caller 保存原 mask 並固定於 CPU map 第一位；workers 各自設定並驗證；Pool pinning 屬 setup、Spawn 屬 per-call；teardown 恢復；失敗時喚醒並 join 所有已建 workers，無法確認停止則終止 process | P §4.2 |
| F-13 | Timing scopes：`compute_prequantized_v1`、`operator_preallocated_v1`、`setup_v1`、teardown、`runtime_empty_v1`（不得從 median 相減）、`sequence_total_v1`；前後處理由 caller 串行 | P §4.3–4.4 |
| F-14 | Shapes：q-like (2048, 2048)、up-like (2048, 8192)、down-like (8192, 2048)；M ∈ {1, 8, 128}；Direct P=1、平行 P ∈ {2, 4, 8} | P §4.4 |
| F-15 | E0–E3 的設計與數量：108 + 30 + 26 = 164（138 operator、26 compute）；E2a 18 cells；主要對照 | P §4.4、Table 1 |
| F-16 | 量測：preallocated buffers、monotonic clock、固定 seed uniform [−1, 1]、同 shape 相同輸入與 hash、不把 random generation 放進 timer、不假定 weights 常駐 cache；6 個 fresh-process sessions、至少 3 個日期；同 shape 在同一 process block 配對；5 warmups + 至少 10 timings；E2a 6 blocks、每 cell 至少 3 sequences | P §4.5 |
| F-17 | 統計：session median → paired ratios → geometric mean + 全部 session 點；95% block bootstrap 只作描述；day 群聚與 leave-one-day-out；5% 工程門檻；exploratory 不作多重校正 | P §4.5 |
| F-18 | 平台：同一 reference platform；記錄 manifest；明確 binding 並回讀；WSL2 限制須記錄；login nodes 不量測；缺測配置標記，不以其他配置替代 | P §4.5 |
| F-19 | C++17 + Pthreads；Python 只負責 orchestration、驗證、統計、繪圖；不以 BLIS、gemmlowp、ruy、oneDNN 取代自行實作的核心 | P §5 |
| F-20 | E3 additive null model 及其解讀限制（$O-C$ 不是純量化成本；偏離時先查數值、同步、scope 等） | P §3、§4.4 |

## 2. To Freeze Before Implementation（本次需要決定；附提議預設值）

「決定者」欄：Lead＝組長決定即可；Team＝三人同意。

〔R1, F11；R1.1 更新〕編號範圍 D-01～D-46；其中 **D-22 為 RETIRED**（改列 DF-05），所以**有效決策共 45 項**。r0 回報時說的「40 項」是錯的（r0 實際為 39 項有效：D-01～D-40 扣除 D-22）；R1 新增 D-41～D-43，R1.1 新增 D-44～D-46。

| ID | 決策 | 提議預設 | 定義於 | 決定者 |
|---|---|---|---|---|
| D-01 | Library 與 namespace | 單一靜態函式庫 `cpulp`，headers 在 `include/cpulp/` | `00` AD-01、`01` | Lead |
| D-02 | 錯誤模型 | 不拋例外；`Status`；`fail_stop` | `02` C0 | Team |
| D-03 | 零維度與 aliasing | 任一維度為 0 → `kInvalidShape`；不支援 in-place；輸出與輸入或 workspace 重疊 → `kAliasing` | `02` C1 | Team |
| D-04 | 餘數分配 | 前 `r` 個 participants 各多 1；region 依 index 遞增；region 0 給 caller | `02` C2 | Team |
| D-05 | Direct 的 plan | `kNone`、P=1、單一 region | `02` C2 | Team |
| D-06 | Executor 生命週期 | 每個配置一個 executor，capacity = P | `00` AD-06 | Team |
| D-07 | Caller affinity 與 thread 規則 | 〔R1, F02〕由獨立的 `CallerPlacement` 處理（acquire 在所有 setup 之前、release 在 executor stop 與資源釋放之後）；`acquire / start / run / stop / release` 必須同一 owner thread | `02` C4.1–C4.2 | Team |
| D-08 | ComputeJob 形式 | 函式指標 + 借用 ctx + plan 指標 | `02` C3 | Team |
| D-09 | FP32 小案例界線 | K ≤ 64 的 fixture 同時檢查固定容差與 γ 界；其他只用 γ 界（比 P 嚴格，不放寬） | `03` §2.2 | Team |
| D-10 | 量化運算細節 | float 除法、禁止乘倒數、clamp 後轉型、`scale_xw` 為 float 乘積、`FLT_EVAL_METHOD == 0` | `03` §3 | A |
| D-11 | Finite 檢查位置 | 〔R1, F04〕FP32 輸入：block 開始 `validate_finite` 明確拒絕＋immutability precondition＋block 結束 hash 比對（皆 timer 外），`linear_fp32` 不保證逐呼叫檢查；W8A8 activation：scale scan 逐呼叫檢查（timer 內）；輸出：validation 檢查 | `03` §5、`02` C5 | Team |
| D-12 | Validation policy | 每個配置在計時前後各一次 untimed validation；兩次 checksum 必須相同 | `04` §2.7 | Team |
| D-13 | Teardown scope 名稱 | `teardown_v1`（P 寫作「teardown」） | `04` §2.2 | Lead |
| D-14 | Raw 格式 | 每 process 一份 CSV（`raw_v1`）＋ manifest JSON ＋ placement JSONL | `04` §5 | Team |
| D-15 | 配置格式 | `matrix_v1.json` → `generated/*.tsv`（進 Git、hash 凍結） | `04` §3 | Lead |
| D-16 | Bootstrap 細節 | session 為 block、log ratio、B = 10,000、percentile、固定 seed | `04` §7.2 | Team |
| D-17 | 追加 sessions | **不採用**（P 規定 6 個）；若要採用，必須在任何 formal 資料前決議並記入 CHANGELOG | `04` §7.7 | Team |
| D-18 | 測試框架與 stub | repo 內極小 harness ＋ CTest；exit 77 = NOT_RUN；〔R1, F05〕禁止空本體 stub（`CPULP_STUB` → exit 77）；0 個 check 的測試判 FAIL；`stub_count` 寫入 build_info | `00` AD-14、`05` §1–§2、`07` §5.1 | Lead |
| D-19 | 分析相依 | 核准 numpy／pandas／matplotlib（釘版本、裝在 `.venv/`）；gate 相關腳本只用標準函式庫 | `07` §4 | Team |
| D-20 | 既有個人程式的重用 | **預設不複製**；只作參考。若組長決定重用某段，逐項記入 `docs/PROVENANCE.md` 並在 final report 聲明，且該段不計入組員的貢獻 | `00` AD-16 | Lead（須告知 B、C） |
| D-21 | 編譯旗標 | 數值旗標固定（Fixed）；ISA 以 `CPULP_ISA` 選擇；Release 候選 `-O3`；禁止 `-march=native`、`-mfma`、`-flto`、fast-math 類；最終值在 pilot 前凍結 | `07` §2 | Team（數值部分 Fixed） |
| D-22 | （RETIRED）Pool 內部同步設計 | r0 草稿曾編號為 D-22，因屬實作細節改列為 **DF-05**；本編號保留不用，以免引用混淆 | — | — |
| D-23 | Spawn 的 start barrier | `spawn_start_barrier_v1`：全部建立且 pin 成功後才一起開始 | `00` AD-09、`02` C4 | Team |
| D-24 | Pool 的 worker 對應與通知 | 〔R1, F03〕外部保證 worker r 執行 region r；允許 individual notification 或 broadcast＋predicates，正確性不依賴喚醒順序；inactive workers 可被喚醒但不得讀 `job.ctx`／`job.plan`、不得執行 region、不得遞減完成計數；實作以 `sync_impl_id` 記錄 | `02` C4.2 | Team |
| D-25 | Generation | 64-bit 單調；耗盡回傳 `kGenerationExhausted` | `02` C4 | C |
| D-26 | `run()` 前置檢查順序 | 〔R1, F08〕`kWrongThread` → lifecycle（`kExecutorNotStarted`／`kExecutorStopped`）→ `kBusy`（只可能由同 thread 重入造成）→ job／plan 驗證；不排隊 | `02` C4.2 | Team |
| D-27 | 記憶體配置 | 64-byte 對齊；正式量測 contiguous（`ld == cols`）；padded 只在 E0 | `02` C1 | Team |
| D-28 | 輸入產生與 hash | SplitMix64、`04` §4 的映射、FNV-1a 64 | `04` §4 | Lead |
| D-29 | Clock | `steady_clock` ＋ signal fences；不扣 overhead | `04` §2.1 | Team |
| D-30 | Execution order | 固定 seed 的 base permutation ＋ 6 個循環位移 | `04` §3.5 | Team |
| D-31 | E2a process 模型 | 6 個 blocks，各一個 fresh process，每 cell 3 sequences，順序平衡 | `04` §6 | Team |
| D-32 | 主矩陣 process 模型 | 每個 replicate 9 個 processes（每個 (family, M) 一個） | `04` §2.4、§6 | Team |
| D-33 | Formal 閘門 | `04` §1.1 的七個條件（〔R1〕綁定 formal candidate 的 binary SHA-256） | `04` §1.1 | Team |
| D-34 | 版本政策 | `07` §8 | `07` §8 | Lead |
| D-35 | 每配置的資源 | 每個配置新建 executor、輸出、workspace、prepared weights、plan；X、W 在 process block 內共用 | `04` §2.3 | Team |
| D-36 | `kMaxParticipants` | 64 | `02` C2 | Lead |
| D-37 | 跨 dtype 誤差的基準 | FP64 reference | `03` §4 | A |
| D-38 | Diagnostic block | setup／teardown 隨主矩陣記錄；`runtime_empty_v1` 每 replicate 1 個 diagnostic process，7 個配置 | `04` §3.7 | Team |
| D-39 | Compute scope 的計時外準備 | 每次 timed 呼叫前都重做清零（W8A8 另含量化） | `04` §2.3 | Team |
| D-40 | 整合流程 | 組員交付 patch／bundle（或 PR），只有組長合併與 push；Agent 不寫 GitHub | `07` §9 | Lead |
| D-41 | Build identity 與 E0 evidence group | 〔R1, F01〕`source_rev`＋`build_variant_id`＋`binary_sha256` 三層 identity；E0 以同一 `source_rev` 的 variants 組成 evidence group，並指定 formal candidate binary；gate 值 `PASS`／`PASS_WITH_WAIVERS`／`FAIL` | `07` §5、`05` §7 | Team |
| D-42 | Repo 文件 SSOT | 〔R1, F10〕凍結時把 `00`–`09` 一次性轉寫到 `01` §7 的對應檔案；之後規劃目錄唯讀；ownership 以 `docs/OWNERSHIP.tsv` 為 SSOT | `01` §7 | Lead |
| D-43 | Capacity 與配置錯誤語意 | 〔R1, F12〕View 不帶容量，capacity 是呼叫端 precondition；`Matrix::allocate` 不拋例外、失敗時 `*out` 不變、拒絕配置到非空物件；bench 函式非 `noexcept`、例外只在 `main` 攔截 | `02` 共同規則、C1、C6 | Team |
| D-44 | Executor 與 CallerPlacement 的解構政策 | 〔R1.1, N01〕基底 `~Executor()` 為 `= default`，不呼叫任何 virtual 函式；owner 必須在釋放借用資料前明確 `stop()`；derived 解構子只在 Created／Stopped 時釋放資源，Ready 或 Poisoned → `fail_stop`；`CallerPlacement` 仍 acquired 時只能由 owner 解構（自動 release），否則 `fail_stop` | `02` C4.1–C4.2 | Team |
| D-45 | Artifacts root 與 clean-tree 檢查 | 〔R1.1, N02〕執行期輸出一律寫到 repo 之外的 `--artifacts-root`；`check_source_clean.py` 在 build、E0 gate、每個 session 啟動前執行（整個 repo 無變更、source 目錄無被 ignore 的檔案、`source_tree_sha256` 重算一致）；結果由組長以 `import_results.py` 匯入 `results/` | `07` §5、§5.2；`04` §1.1 | Team |
| D-46 | E0 case registry 與 stub 計數 | 〔R1.1, N03／N04〕`tests/e0_registry.tsv` 把每個 E0 ID 對應到一個 CTest test、case selector 與必跑 variants；gate 只看 case 層級結果；兩類 stub 巨集（`CPULP_STUB`、`CPULP_STATUS_STUB`）以 source＋binary 靜態計數 | `05` §7.4、`07` §5.1 | Team |

## 3. Deferred Until Platform Selection / Implementation

| ID | 項目 | 何時決定 | 誰 |
|---|---|---|---|
| DF-01 | Reference platform：NYCU HPC compute node 或本地固定平台（P §4.5；PL 平台政策） | 最晚在 pilot 前 | Team |
| DF-02 | CPU map、physical core／SMT／NUMA 政策、P=8 是否可得 | 平台確定後，由 `capture_platform.py` 證據決定 | C 提案、Team 確認 |
| DF-03 | ISA（是否支援 AVX2）、compiler 版本與 module、最終 `-O` 等級 | 平台確定後、pilot 前 | Team |
| DF-04 | Kernel identity 凍結（審閱實際 codegen 後） | E0 通過後、pilot 前 | A（INT8）、B（FP32） |
| DF-05 | Pool 內部同步設計（mutex／condvar 數量、slot、通知方式 (a) individual 或 (b) broadcast＋predicates）與 `sync_impl_id` | WP-C3 實作期間；以 synchronization note＋E0 審查；**pilot 前凍結**（它影響 Pool latency） | C |
| DF-06 | Spawn 內部細節（barrier 實作方式、per-call 控制區塊） | WP-C2b 實作期間 | C |
| DF-07 | 選配 diagnostics：participant 時間戳、PMU counters、spin-then-block 對照、working-set 介入 | 主結果穩定後；需要 CCR 與 diagnostic ID | Team |
| DF-08 | 記憶體預算、thread stack size、NUMA first-touch 政策；〔R1.1, N07〕是否需要以 diagnostic（例如 `/proc/self/numa_maps`）驗證 X／W 與 Y／workspace 的實際放置 | 平台確定後 | C |
| DF-09 | Campaign 日期與時間窗 | 平台確定後 | Team |
| DF-10 | TSan 在該環境是否可執行 | 第一次跑 `dev-tsan` 時 | C |

## 4. 來源之間的差異與衝突（不默默改寫 Proposal）

| ID | 差異 | 來源 | 本設計的處理 |
|---|---|---|---|
| C-01 | PL 有「主要對照 CV > 10% 可追加一次 6 個 sessions」；P 沒有 | PL `experiment_plan.md` vs P §4.5 | 依 P，預設不採用（D-17） |
| C-02 | PL 有 E4（2D grid）、E5（working-set、policy）與 worker1 diagnostics；P 只提到「選配項目」而未定義 | PL vs P §8 | v0.1 的 API 與矩陣不含這些；主結果完成後若要做，以 CCR 新增並另立版本 |
| C-03 | PL 的舊工作包（A：matrix／partition、B：executors、C：numerics…） | PL `team_project_brief.md` | 以本次指示的 ownership 取代（`06`） |
| C-04 | PL 寫「既有 source 作共同實作起點」；本次要求不提前完成 A 的核心、組員要有實質工作；課程規定不能把個人舊研究當成小組新成果 | PL vs 本次指示 vs PL `course_requirements.md` | D-20：預設不複製 |
| C-05 | P 的時程：E0 在 11/12 前完成、主 benchmark 11/13–12/02；截至 2026-11-08 尚無任何程式 | P Table 2 | `09` 提出平移後的時程；final report 必須說明時程變動（P 說明「若進度不足，優先取消選配項目」） |
| C-06 | P 沒有定義「小案例」與「Large-K」的界線 | P §4.3 | D-09（更嚴格，不放寬） |
| C-07 | P 寫「setup_v1 與 teardown」，teardown 沒有版本名 | P §4.3 | D-13：`teardown_v1` |
| C-08 | PL 提供 E2a 的 break-even 估計公式；P 規定三個 R 只描述趨勢、不外推 crossover | PL vs P §4.4 | 依 P，不報告 break-even R（`04` §7.5） |
| C-09 | PL v0.3 的 kernel 回傳 `Status`；本設計為 `void noexcept` | PL `shared_interfaces_spec.md` §4 | 不涉及 P；理由見 `00` AD-05 |
| C-10 | LR R1 的轉移比例規則與 Var／Cov 處理 | LR `06_PartV` | 與 P 相容（只是更保守的報告方式），採用（`04` §7.6） |
| C-11 | 個人 repo 的舊 build 沒有明確寫 `-ffp-contract=off` | `edge-llm-phase-bench/CMakeLists.txt` | 新 build 明確寫出，並禁止 `-march=native`、`-mfma`（`07` §2） |
| C-12 | 本設計要求 W8A8 operator 輸出與參考管線 **bitwise** 相等；P 只明文要求 INT32 exact | `03` §3.6 vs P §4.3 | 是 P 的延伸、更嚴格；因為每一步都是確定性 IEEE 運算，理論上必然成立。若審查認為過嚴，可降為「`acc` exact ＋ Y 與參考的差為 0 ulp 的診斷」，但不建議 |
