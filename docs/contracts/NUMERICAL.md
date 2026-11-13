# 03 — Numerical Contract（SSOT：FP32 與 W8A8 的數值規則與職責切分）

依據：Proposal §3、§4.3（P p.1–2）。本文件**不放寬** Proposal 的任何 correctness 要求；凡是 Proposal 沒寫清楚、需要由我們決定的細節，都標 **〔Freeze〕** 並對應 `08` 的決策編號。

版本：

| 契約 | ID | 寫入 raw data 的欄位 |
|---|---|---|
| FP32 路徑 | `fp32_ikj_v1` | `numerical_contract` |
| W8A8 路徑 | `symmetric_w8a8_tensor_v1` | `numerical_contract` |

任何會改變數值結果的修改都必須升版本、重跑 E0，並重建所有 matched baselines（P §4.1）。

---

## 1. 共通規則

| 規則 | 內容 | 依據 |
|---|---|---|
| 編譯 | 無 fast-math、無 reduction reassociation、`-ffp-contract=off`；正式 build 禁止 `-march=native`（它會隱性啟用 FMA 等 ISA）〔Freeze D-21〕 | P §4.3；`07` §2 |
| 浮點求值 | 要求 `FLT_EVAL_METHOD == 0`（x86-64 SSE/AVX 的預設）；以 `static_assert` 檢查〔Freeze D-10〕 | 確保 `float * float` 就是 IEEE single 運算 |
| 浮點環境 | 不改變 rounding mode，不開啟 FTZ/DAZ；保持預設 round-to-nearest-even | 與 reference 一致 |
| 邏輯元素 | 所有掃描、量化、清零、比較只針對邏輯元素（每列前 `cols` 個）；padding 不參與、不被修改 | PL `shared_interfaces_spec.md` §2 |
| 輸入資料（主實驗） | 固定 seed 的 finite uniform [−1, 1]；同 shape 的 treatments 用相同 FP32 X、W（產生方式見 `04` §4） | P §4.5 |

---

## 2. FP32 路徑（`fp32_ikj_v1`）

### 2.1 運算定義

對每個 output element：

$$y_{ij} = \Big(\cdots\big((0 + x_{i0}w_{0j}) + x_{i1}w_{1j}\big) + \cdots\Big) + x_{i,K-1}w_{K-1,j}$$

- 每次乘法與加法都是 IEEE single、round-to-nearest；**乘與加分開**（`-ffp-contract=off`，不得形成 FMA）。
- 加總順序為 `k = 0, 1, …, K-1`，由 ikj 迴圈保證；每個 element 只由一個 participant 計算，完整 K（P §4.1）。
- 起始值 0 由 wrapper 清零提供（§6）。

### 2.2 正確性 gate（硬性）

Reference：獨立的 FP64 實作（`tests/reference/fp64_gemm`，由 A 撰寫，見 `06`）：

$$r_{ij} = \sum_{k=0}^{K-1} \mathrm{double}(x_{ik})\cdot\mathrm{double}(w_{kj}),\qquad a_{ij} = \sum_{k} \big|\mathrm{double}(x_{ik})\cdot\mathrm{double}(w_{kj})\big|$$

兩者都以 double、k 遞增計算。每個 element 都必須：

1. `y_ij` 為 finite。
2. **γ 界（所有 K）**：$|y_{ij} - r_{ij}| \le \gamma_{2K}\, a_{ij} + 10^{-5}$，其中 $\gamma_t = \dfrac{t u}{1 - t u}$、$u = 2^{-24}$，以 double 計算（P §4.3）。
3. **固定容差（只限小型 fixture，K ≤ 64）**：$|y_{ij} - r_{ij}| \le 10^{-5} + 10^{-4}|r_{ij}|$（P §4.3）。

〔Freeze D-09〕Proposal 只說「小案例」用固定容差、「Large-K」用 γ 界，沒有定義界線。本契約提議：

- K ≤ 64 的 E0 fixture **同時**檢查固定容差與 γ 界；
- 其他所有情況（含正式 shapes 的 release validation）只檢查 γ 界。

這比 Proposal 更嚴格，沒有放寬任何一項。理由：γ 界在數學上對「無 FMA、k 遞增的遞迴加總」成立，對小 K 也成立；若某個 small case 通過固定容差卻違反 γ 界，表示發生了 FMA contraction 或 reassociation 這類契約違規，必須調查。

固定容差的 fixture 一律使用良態輸入；含大量抵消（cancellation）的對抗性 fixture 只用 γ 界判斷，以免固定容差誤報。

**γ 的定義域**：$\gamma_t$ 只在 $t u < 1$ 時有定義。本節的 $\gamma_{2K}$ 要求 $2Ku < 1$，即 $K \le 8{,}388{,}607$；本專題的 K 最大為 8192（$\gamma_{16384} \approx 9.78\times10^{-4}$）。容差工具遇到超出定義域的 K 必須回傳錯誤（例如 `kInvalidArgument`），不得用負值或無窮大的界判定通過。

### 2.2.1 非零起始值（只用於 kernel 單元測試 E0-U-F32-04）

Kernel 的語意是 `y += Σ x·w`（`02` C3.2）。Operator 與 runner 一律從 0 開始（§6），所以上面的 gate 不變。E0-U-F32-04 直接呼叫 kernel，起始值 $y^{(0)} \ne 0$，這時上面的界**不適用**。

反例：K=1、$y^{(0)} = 2^{20}$、x=`0.1f`、w=`0.2f`。正確的無 FMA kernel 得到 $y = 2^{20}$：乘積約 0.02，小於 $2^{20}$ 處半個 ulp（0.0625），加法後被捨去。$|y - (y^{(0)} + r)| \approx 0.02$，遠大於 $\gamma_2 a + 10^{-5} \approx 10^{-5}$。

E0-U-F32-04 改用下列 oracle 與界：

$$r'_{ij} = \mathrm{double}(y^{(0)}_{ij}) + r_{ij},\qquad |y_{ij} - r'_{ij}| \le \gamma_{2K+2}\,\big(|y^{(0)}_{ij}| + a_{ij}\big) + 10^{-5}$$

- 定義域：$(2K+2)u < 1$，即 $K \le 8{,}388{,}606$；超出時同上，回傳錯誤。
- 理由（DERIVED）：$y^{(0)}$ 經過 K 次 float 加法；每個乘積經過 1 次乘法與至多 K 次加法。所以 float 結果與精確值的差 $\le \gamma_K|y^{(0)}| + \gamma_{K+1}a \le \gamma_{K+1}(|y^{(0)}| + a)$。改用 $\gamma_{2K+2}$，保留與 §2.2 相同的一倍空間，吸收 FP64 reference 本身的捨入。
- 只用這個界，不套用固定容差（$y^{(0)}$ 與 $r$ 可能互相抵消）。
- 測試在呼叫 kernel **之前**保存 $y^{(0)}$ 的副本作為 oracle 輸入。Kernel 不得為測試加入任何特殊路徑。

### 2.3 Bitwise parity（診斷，不是 gate）

依推導（LR Part I A2.1），同一份 kernel 在相同 build 下，Direct、Spawn、Pool 以及 M、N 分工應產生 bitwise 相同的 FP32 輸出，因為每個 element 的加總順序與運算完全相同。

- 每個 E0 整合測試都記錄 `fp32_bitwise_parity ∈ {match, mismatch}`。
- mismatch **不取代** reference gate，也不自動判定失敗，但必須調查：檢查 codegen、tail 處理、FMA contraction、浮點環境（P §4.3）。

---

## 3. W8A8 路徑（`symmetric_w8a8_tensor_v1`）

### 3.1 Per-tensor scale

對一個完整的邏輯 tensor T（activation 為 M×K 的 X；weight 為 K×N 的 W）：

1. 掃描所有邏輯元素。任一元素非 finite（NaN 或 ±Inf）→ `kNonFiniteInput`；**錯誤在掃描階段回報，此時尚未量化任何元素**（`02` C5 Errors）。〔Freeze D-11〕掃描必須明確檢查 finite；只靠 `std::max` 與 `fabs` 比較會**默默忽略 NaN**，不符合契約。
2. $m = \max |t|$（float，精確，不涉及捨入）。
3. 若 $m = 0$：$s = 1.0$（P §4.3）。
4. 否則 $s = m \,/\, 127.0\mathrm{f}$，以 **float 除法**計算〔Freeze D-10〕。若結果為 0（極小的 subnormal $m$ 才會發生）→ `kInvalidScale`，不得改用其他 scale。

### 3.2 量化

對每個邏輯元素：

$$q = \mathrm{clamp}\big(\mathrm{round}(x \,/\, s),\ -127,\ 127\big)$$

〔Freeze D-10〕運算細節：

| 步驟 | 規定 |
|---|---|
| 除法 | `x / s`，float 除法（IEEE single，correctly rounded）。**禁止**改成 `x * (1/s)`：乘倒數的捨入結果可能不同，等於更換 numerical contract |
| 捨入 | `std::round(float)`：half away from zero（例如 2.5→3、−2.5→−3、0.5→1） |
| Clamp | 在轉成整數**之前**於 float 上 clamp 到 [−127, 127]，避免超出範圍的 float→int 轉換（undefined behaviour） |
| 轉型 | 轉為 `int8_t`；結果不會是 −128 |
| Zero point | 0（symmetric） |

說明：因為 $m$ 對應到 ±127，正常情況不會觸發 clamp；clamp 是防止捨入誤差越界的保險。

**輸入前提**（`quantize_symmetric`）：
- x 已通過 finite 掃描，而且從掃描到量化結束之間沒有被寫入。Operator 內，這個掃描就是同一次呼叫的 §3.1 scale scan；`prepare_w8a8_weights` 內則是對 W 的掃描。
- 在這個前提下，若 scale 為 finite 且 > 0，`x / s` 可能溢位成 ±Inf，但不會是 NaN。先在 float 上 clamp、再轉型（上表），就不會發生 float→int 的 undefined behaviour。
- scale 的檢查一定要做：非 finite 或 ≤ 0 → `kInvalidScale`（E0-U-Q-09）。這是 O(1) 的檢查。
- 直接呼叫時若傳入含 NaN／±Inf 的 x，屬於違反前提：q 的內容未指定，函式**不保證**回報錯誤碼。契約不要求逐元素檢查，因為那等於在每次 operator 呼叫的計時內多掃描一次 X。

### 3.3 Prepared weights 與 activation

| 項目 | 規定 | 依據 |
|---|---|---|
| Weight | 在 setup 對**完整** W 做 §3.1–§3.2 一次，得到 `wq` 與 `scale_w`；屬於 `setup_v1` 與 `sequence_total_v1` 的成本，不屬於單次 operator | P §3、§4.3 |
| Activation | **每次 operator 呼叫**都對**完整** X 重新執行 §3.1–§3.2 | P §3 |
| 共用 scale | 所有 participants 使用同一對 `scale_x`、`scale_w`；**不得**逐 region 計算 scale | P §4.3 |
| 外部 INT8 輸入 | 只在測試中直接提供 INT8 資料；必須通過 `validate_symmetric_int8`（不含 −128） | PL v0.3 |

### 3.4 INT8 × INT8 → INT32 累加

$$acc_{ij} = \sum_{k=0}^{K-1} \mathrm{int32}(q^X_{ik}) \cdot \mathrm{int32}(q^W_{kj})$$

- 每個乘積 $|\cdot| \le 127^2 = 16{,}129$；在 int32 中相乘、相加。
- **K 上界**：要求 $K \cdot 127^2 \le$ `INT32_MAX`，即 $K \le 133{,}144$（`kMaxKForInt32`）。這保證**從 0 開始**累加時，任何順序、任何抵消情況下都不溢位（P §4.3）。由 `validate_k_bound` 在 setup 檢查；本專題最大 K = 8192。
- **非零起始值**：kernel 的語意是 `acc += Σ`（`02` C3.3）。若呼叫時 acc 已有值 $acc^{(0)}$（例如 E0-U-I8-03 的累加語意測試），上面的 K 上界不夠，呼叫端還必須保證每個前綴都在 int32 範圍內。
  - 保守的充分條件：$|acc^{(0)}_{ij}| + K \cdot 127^2 \le$ `INT32_MAX`，以 int64 計算（$|$`INT32_MIN`$|$ 無法用 int32 表示）。
  - 理由：第 j 個前綴的絕對值 $\le |acc^{(0)}| + j \cdot 127^2 \le |acc^{(0)}| + K \cdot 127^2$。
  - 例：K = 133,144 時 $|acc^{(0)}|$ 最多 4,071；K = 1、$acc^{(0)}$ = `INT32_MAX` − 16,128 時，最後一步就會溢位。
  - 這是呼叫端的前提。kernel 不在計時路徑中逐元素檢查；違反時屬於 signed overflow（undefined behaviour），由 E0 的 fixture 設計避免，不由 kernel 偵測。
  - Operator 與 runner 一律先清零 acc（§6），所以正式路徑只需要 K ≤ 133,144。
- 迴圈次序與 FP32 相同（ikj）；整數加法精確，結果與次序無關。

**硬性 gate**：每個 `acc_ij` 必須與獨立 INT64 reference（`tests/reference/int64_gemm`，由 B 撰寫）**完全相等**（P §4.3）。

### 3.5 Scale 合成與 dequantization

〔Freeze D-10〕依 P 的運算順序 $Y = \mathrm{float}(Acc) \times \mathrm{float}(s_X s_W)$：

1. `scale_xw = scale_x * scale_w`：兩個 float 相乘，結果為 float（`FLT_EVAL_METHOD == 0`）。必須 finite 且 > 0，否則 `kInvalidScale`。
2. 對每個 element：`y_ij = static_cast<float>(acc_ij) * scale_xw`。
3. 〔釐清〕**Finite scale 不保證 finite 輸出。**
   - 反例：M=N=K=1、X=W=$2^{65}$（finite）。`scale_x` = `scale_w` = `0x1.020408p+58`，`scale_xw` = `0x1.040c2p+116`（finite 且 > 0，`combine_scales` 成功）。acc = 16,129，`float(acc) * scale_xw` = +Inf。
   - 規則：`dequantize` 計算每個 element 時判斷結果是否 finite。任一非 finite → 回傳 `kNonFiniteOutput`；y 的邏輯元素內容未定義（可能已部分寫入），padding 不變，呼叫端把 y 視為無效。
   - 判斷方式由實作決定，例如逐元素 `std::isfinite`，或在同一個迴圈內累積後於結束時回報。加入判斷不得改變第 2 點的 float 乘法，也不得改變元素的走訪順序。
   - 成本：這個判斷與乘法在同一趟迴圈內，屬於 dequantization 的成本（operator scope 計時內，`04` §2.2）。不另做第二趟掃描。
   - 正式輸入（$[-1, 1]$）下，$|y| \le K \cdot 127^2 \cdot s_X s_W \le K \le 8192$，不會觸發這個錯誤；它只影響直接呼叫 API 與 E0 fixture。

說明（DERIVED）：`int32 → float` 只有在 $|acc| \le 2^{24}$ 時精確；更大時依 round-to-nearest 捨入。這是契約的一部分（確定性的），reference 用同樣運算即可 bitwise 比對。

### 3.6 W8A8 operator 的端到端 gate（硬性）

由於 §3.1–§3.5 每一步都是確定性的 IEEE 運算，**W8A8 operator 的輸出必須與參考管線 bitwise 相等**：

```
參考管線（tests/reference，B 撰寫，逐字依本文件）：
  ref_scale_x  = 參考量化器對 X 的 scale
  ref_xq       = 參考量化器對 X 的量化結果
  ref_acc      = INT64 reference(ref_xq, prepared wq)（並確認 |acc| ≤ INT32_MAX）
  ref_y        = float(ref_acc) * (ref_scale_x * scale_w)
gate：scale_x == ref_scale_x（bitwise）、xq == ref_xq、acc == ref_acc（compute scope）、y == ref_y（bitwise）
```

另外，prepared weights 也要與參考量化器對 W 的結果 bitwise 相等。

這個 gate 比「誤差在容差內」嚴格得多，也是 Proposal「INT32 exact」要求在完整 operator 上的自然延伸。

- **Finite 先於 bitwise**：比對前先確認 y 與 `ref_y` 的每個邏輯元素都是 finite。任一非 finite → 失敗（`kNonFiniteOutput`），即使兩者 bitwise 相同（例如兩邊都是 +Inf）。
- **目前的實作狀態**：runner 的 untimed validation（`src/bench/validation.cpp` 的 `check_w8a8_operator`）目前只比對 `scale_x` 與 y 的位元。它**尚未**比對 `xq`，也**尚未**檢查 finite。這兩項補上之前，不能宣稱上面的 gate 已完整執行；補上的方式見 `04` §2.7。

---

## 4. 跨 datatype 誤差指標（報告用，不是 gate）

以 FP64 reference $r$（原始 FP32 X、W 的雙精度乘積，§2.2）為基準，報告 W8A8 operator 輸出 $y$ 的誤差（P §4.3）〔Freeze D-37：主要基準為 FP64 reference〕：

| 指標 | 定義 | 零向量規則 |
|---|---|---|
| MAE | $\frac{1}{MN}\sum |y-r|$ | — |
| RMSE | $\sqrt{\frac{1}{MN}\sum (y-r)^2}$ | — |
| max-abs | $\max |y-r|$ | — |
| relative-L2 | $\lVert y-r\rVert_2 / \lVert r\rVert_2$ | $r$ 與誤差皆為零 → 0；$r$ 為零但誤差非零 → 記為 `null` 並標 `zero_reference_nonzero_error`（PL v0.3） |
| cosine | $\frac{y\cdot r}{\lVert y\rVert \lVert r\rVert}$ | 兩者皆零 → 1；只有一者為零 → 0（PL v0.3） |

這些指標只描述「本合成輸入下的量化近似誤差」。我們的輸入沒有 activation outliers，結果不能外推到真實 LLM，也不是模型品質證據（LR Part II-E）。

---

## 5. Finite 檢查放在哪裡

Proposal 要求：遇到非法或非 finite 的 input、scale 或 output 必須明確回報失敗（P §4.3）。Proposal 同時把 FP32 operator scope 定義為「output zeroing、arithmetic 與 execution overhead」（P §4.3），沒有輸入掃描。若在每次 FP32 呼叫內掃描整個 W（q-like 16 MiB、up/down 64 MiB），等於在計時內加入 Proposal 沒列的工作。

〔R1, F04〕解決方式：**把 FP32 的 finite 要求變成「setup 時明確拒絕 ＋ immutability precondition ＋ 事後偵測」三層**，不降低要求、也不默默加入計時成本〔Freeze D-11〕：

1. **明確拒絕（唯一的執行點）**：每個 process block 開始時（timer 外），以 `validate_finite`（`02` C1）檢查 FP32 X 與 W。任一非 finite → 回報 `kNonFiniteInput`，該 block 的所有配置標 `invalid`、不進入任何計時。
2. **Immutability precondition**：通過驗證後，X、W 只以 `const` view 借出，直到 block 結束都不得被寫入（`02` C5）。`linear_fp32` 因此不需要、也**不保證**逐呼叫檢查。
3. **事後偵測**：每個配置的 validation（`04` §2.7）檢查輸出 finite；block 結束時重算 X、W 的 hash，若與開始時不同，整個 block 標 `invalid`（`04` §2.4）。
4. **測試**：E0-I-OPF32-06 驗證第 1 層確實拒絕含 NaN／Inf 的輸入，且不產生任何 timed sample（`05` §4）。

| 對象 | 檢查時機 | 是否在 timer 內 | 理由 |
|---|---|---|---|
| FP32 X、W（兩路徑） | `validate_finite`，產生輸入後、該 process block 的第一個配置之前；block 結束時以 hash 確認未被改寫 | 否 | 輸入固定且重用，一次明確檢查即可涵蓋所有呼叫；逐呼叫掃描會改變 P 定義的 FP32 operator scope |
| W8A8 的 X | §3.1 的 scale scan 本身就會檢查 | **是**（量化本來就要掃描） | P：activation 每次重新量化，scan 屬 operator 成本 |
| W8A8 的 W | `prepare_w8a8_weights` | 否（屬 setup） | — |
| Scales | `compute_symmetric_scale`、`combine_scales` | scale_x、scale_xw 在 timer 內 | 屬量化與反量化步驟 |
| 輸出 Y（兩路徑） | 每個配置的 validation 呼叫（`04` §2.7）：任一非 finite → 失敗，與 bitwise 比對結果無關 | 否 | P：validation 在單次 timer 外 |
| W8A8 的輸出 Y | `dequantize` 計算時一併判斷（§3.5 第 3 點） | **是** | 與 dequantization 同一趟，不另外掃描；FP32 沒有對應的後處理，仍只靠 validation |

---

## 6. 職責切分（誰做什麼，避免重複或遺漏）

| 工作 | Quantization（A） | INT8 kernel（A） | FP32 kernel（B） | Operator wrapper（A） | Executor（C） | Benchmark（Starter） | Reference / 測試 |
|---|---|---|---|---|---|---|---|
| 掃描 max\|x\|、finite 檢查、計算 scale | **做** | — | — | 呼叫 | — | — | 參考量化器（B） |
| 量化 X、W | **做** | — | — | X：每次呼叫；W：經 `prepare_w8a8_weights` | — | — | 參考量化器（B） |
| K 上界檢查 | 提供 `validate_k_bound` | 假設已檢查（非零起始值另需 §3.4 的前提，由呼叫端保證） | — | 在 prepare 時呼叫 | — | — | E0 邊界測試 |
| 輸出／accumulator 清零 | — | **不做** | **不做** | **做**（operator scope） | — | **做**（compute scope，在 timer 外） | — |
| Region 內乘加 | — | **做** | **做** | — | 只呼叫 `fn` | — | INT64（B）、FP64（A） |
| 把 region 分給 participants、同步完成 | — | — | — | — | **做** | — | probe job（Starter） |
| Scale 合成、dequantization | 提供函式 | — | — | **呼叫**（每次） | — | — | 參考管線（B） |
| Views／plan 驗證 | — | 假設已驗證 | 假設已驗證 | O(1) 每次檢查 | `validate_job` | setup 時完整驗證 | E0 |
| FP32 輸入 finite 與 immutability | — | — | — | 只依 precondition（不逐呼叫檢查） | — | block 開始 `validate_finite`、block 結束 hash 比對（timer 外） | E0-I-OPF32-06 |
| 輸出 finite 與正確性比對 | W8A8：`dequantize` 回報 `kNonFiniteOutput`（§3.5） | — | — | 傳回錯誤 | — | validation 呼叫（timer 外；先查 finite 再比對） | 容差／exact 比對（B 的工具） |
| 跨 dtype 誤差指標 | — | — | — | — | — | 記錄 | 計算（A 的 RQ3 分析） |

一句話版本：**量化函式負責「數值」、kernel 負責「乘加」、wrapper 負責「次序」、executor 負責「誰在何時做哪個 region」、benchmark 負責「計時與驗證」。**

---

## 7. 明確禁止（會改變契約的行為）

1. 逐 region 或逐 row 計算 scale（P 要求 full-tensor shared scale）。
2. 以乘倒數取代 `x / s`。
3. 融合 dequantization 與 kernel、平行化量化或反量化、加入 requantization。這些都屬於未來的新 operator 版本，不在主實驗（PL v0.3）。
4. 讓 compiler 產生 FMA、開 fast-math、改 rounding mode 或開 FTZ/DAZ。
5. 遇到非 finite 或 scale 下溢時「默默修正」，例如換成別的 scale。
6. 把 FP32 與量化結果的近似誤差當成 INT32 正確性 gate，或反過來。
