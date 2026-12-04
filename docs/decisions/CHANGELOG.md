# Project Changelog

## Starter Development Baseline — M1 / WP-0

- Starter skeleton was prepared in an isolated staging tree and subsequently integrated into the team repository by the integration coordinator.
- Contract clarifications C1–C3 are implemented in the Starter; formal approval status is tracked only in `docs/decisions/M1_CONTRACT_ERRATA.md`.
- `docs/` transcribed verbatim from the R1.1 planning set (SHA-256 map in `docs/decisions/TRANSCRIPTION_SHA256.tsv`).
- Version strings are still the pre-freeze values (`cpulp_api_v0.1`); the lead bumps them at `contract-v1.0`.
- Frozen matrix SHA-256 (to be recorded at freeze): see README / REVIEW evidence.

## Starter Infrastructure Repair — M1-R1

- F01 single formal authorization: `scripts/formal_preflight.py`, used by `cpulp_bench --mode formal`
  (child process, fail closed) and `run_campaign.py --mode formal`; requires complete E0 evidence.
- F02 platform binding: `capture_platform.py` defines `platform_id`; `e0_gate.py --candidate-platform`.
- F03 campaign identity checked on append; E2a sessions record and use the E2a TSV hash.
- F04 one order entry = one call (no second loop over `timed`); formal requires a frozen, validated order.
- F05 `e0_gate.py` re-hashes every executable listed in `build_info.json`.
- F06 `build_variant_id` includes linker flags / linker identity / `cpulp_bench` link inputs; limits in `build_info.json` `build_variant_id_scope`.

## Starter Lean Simplification — M1-R2

- L1 formal authority = `run_campaign.py` (one preflight per invocation, light per-session check) +
  `import_results.py` validation; `cpulp_bench` runs no Python and refuses direct `--mode formal`.
- L3 no script hashes compiled into C++; `source_rev` is provenance at formal entry when
  `source_tree_sha256` and binary SHA match; Python path removed from `build_variant_id` inputs.
- L4 formal order frozen per campaign (order copy + seed + hash + validation in the campaign directory).
- R2-E1–E4 are ACCEPTED for Starter development; `M1_CONTRACT_ERRATA.md` is the authority for the approval scope. Formal Contract v1.0 remains pending.

## Unreleased — Documentation and Developer Onboarding

- Reorganized README, Getting Started, Architecture, Experiments, Glossary and Contributing around the three team members' actual development workflows.
- Preserved the original design-stage architecture in `docs/decisions/ARCHITECTURE_DECISIONS.md`.
- Renamed the file responsibility table to `docs/MODULE_RESPONSIBILITIES.tsv` (`implementer` replaces the people-assignment column `owner`) and its checker to `scripts/check_responsibilities.py`; added `CONTRIBUTING.md` responsibility row.
- API, numerical rules, benchmark configuration and E0 IDs are unchanged. The script rename changes `source_tree_sha256`; there is no genuine E0 evidence to invalidate.

## Unreleased — Pre-implementation specification corrections (lead decisions of 2026-11-13 applied)

- Numerical: oracle and gamma bound for a nonzero FP32 starting value (E0-U-F32-04); the gamma
  domain is stated; caller precondition for a nonzero INT32 starting accumulator (E0-U-I8-03).
- W8A8: finite scales do not imply a finite output. Lead decision: `dequantize` checks finiteness
  in the same pass, without changing the float multiply or the element order, and returns
  `kNonFiniteOutput`; `y` is then invalid (may be partly written) and padding is unchanged. The
  check is part of the timed W8A8 operator scope; there is no second pass. Untimed validation must
  reject non-finite output even when the bit patterns match; the runner does not yet compare `xq`
  or check finiteness (runner follow-up, not done).
- Operator errors are split into operator-checkable errors (outputs unchanged) and executor
  run-time errors (outputs invalid). `validate_job` checks only observable fields.
  `quantize_symmetric` states its input precondition.
- Lead decision: a successful `start(placement)` binds `placement.owner_thread()` as the executor's
  owner. Without an owner, `run()` returns `kExecutorNotStarted` (Created) or `kExecutorStopped`
  (failed start) and `stop()` is a successful no-op that keeps the state; with an owner,
  `kWrongThread` comes first. E0-S-SHUT-01 means 100 new executor objects, each start -> stop ->
  destroy; the state machine has no Stopped -> Ready transition.
- Work packages: E0-U-Q-11 is accepted with WP-A3; A completes `validate_job` before WP-C2a
  integration. Lead decision: E0-U-MAT-10 (c) is an integration acceptance (dev variants report
  NOT_RUN until the test-only hook exists; the candidate runs (a)(b) only). The hook reaches
  `Matrix::allocate` through a test-only Core bridge, so `cpulp_core` never depends on
  `cpulp_runtime` (A coordinates, C sets it from the fault plan, B reads it); not implemented yet.
  The MAT-10 (b) fixture is separated from E0-U-MAT-04 (b).
- Errata C1–C3 are ACCEPTED for Starter development (lead decision); their wording is still not
  verified against the missing freeze review. Contract sentences they supersede are marked.
- E2a estimate counterparts and session pairing are defined. E0-I-SCOPE-01 expectations are split
  by dtype. E0-U-MAT-04 names its two target functions. The `Matrix<const T>` wording is corrected.
  Accepted errata R2-E1–E4 are marked next to the contract sentences they supersede.
- Unchanged: public signatures and ABI, E0 IDs and CTest registration, the 164 + 18 matrix, the
  numerical formulas, and the `FROZEN-SHA256` section.
- Header and test-shell edits are comments and labels only, but they change
  `source_tree_sha256`; no genuine E0 evidence exists yet. The contract files no longer match
  `TRANSCRIPTION_SHA256.tsv`, which is a historical record and is not edited.
- `contract-v1.0` is still pending.

## Frozen input hashes (machine-readable; read by `scripts/formal_preflight.py`)

At freeze the lead adds one line per frozen input, exactly in this form (no Markdown around it):

    FROZEN-SHA256 configs/generated/main_matrix_v1.tsv <64 lowercase hex>
    FROZEN-SHA256 configs/generated/e2a_cells_v1.tsv <64 lowercase hex>

Execution orders are NOT listed here: since M1-R2 (L4) each formal campaign stores its own order
copy, seed and hash in its campaign directory.

(The indented lines above are examples and do not match: the reader requires the line to start
with `FROZEN-SHA256`.) Status: **no input is frozen yet**, so every formal preflight is rejected.

## Contract Freeze Checklist (08 §6, transcribed verbatim; pending — completion is recorded here at freeze)

## 6. Contract Freeze Checklist

Contract Review 會議中逐項勾選；全部完成後，組長依 `01` §7 把 `00`–`09` **全部**一次性轉寫到 repo 的 `docs/`（不只 02–05），版本改為 v1.0，並建立 `contract-v1.0` tag（組長手動）。之後本規劃目錄唯讀（D-42）。

**A. 研究條件**

- [ ] 三人確認 §1 的 F-01～F-20 與 Proposal 一致，沒有被本設計改寫。
- [ ] §4 的 C-01～C-12 處理方式獲得同意（特別是 C-04、C-05、C-12）。

**B. API（`02`）**

- [ ] 型別與簽章：MatrixView、Matrix、Shape、Region、PartitionPlan、ComputeJob、kernels、quantization、affinity、executor、operator。
- [ ] D-02～D-08、D-23～D-27、D-36、D-43、D-44 決定（〔R1.1〕解構政策：基底不 dispatch、Ready 解構即 fail_stop）。
- [ ] Template 明確實例化的做法（`02` C1）可接受。
- [ ] 〔R1〕`CallerPlacement` 與 executor 的拆分、唯一的 setup／teardown 順序（`02` C4.2）可接受；owner thread 規則與前置檢查順序（C 確認可實作）。
- [ ] 〔R1〕Pool 的規範性語意（worker r ↔ region r、通知方式的自由度、inactive workers 限制）與 synchronization note 的要求可接受。

**C. 數值（`03`）**

- [ ] D-09、D-10、D-11、D-37 決定（〔R1〕D-11 的三層 FP32 finite 方案）。
- [ ] 職責切分表（`03` §6）三人確認，沒有遺漏或重複。
- [ ] W8A8 bitwise gate（C-12）接受或降級。

**D. Benchmark（`04`）**

- [ ] Scope 表的起訖點（`04` §2.2）三人確認。
- [ ] D-12～D-16、D-28～D-33、D-35、D-38、D-39 決定。
- [ ] D-17（追加 sessions）明確決議：採用或不採用。
- [ ] 主要對照（`04` §3.6）沒有被改動。

**E. E0（`05`）**

- [ ] 測試清單與 gate 規則（`05` §7）同意；〔R1〕E0 evidence group、formal candidate 綁定、`PASS_WITH_WAIVERS` 與 TSan waiver 條件同意；E0-I-REL-02（E2a）同意。〔R1.1〕每個新防護都有負面測試：stub（E0-U-STUB-01～04）、gate 的 case 核對（E0-U-GATE-01～05）、解構（E0-S-SHUT-05～07、E0-U-AFF-07）、binary 雜湊（E0-U-SHA-01）；這些在 M1／M2 實際執行，目前皆為 NOT_RUN。
- [ ] Oracle 撰寫者分配同意。

**F. 工程（`01`、`06`、`07`）**

- [ ] 目錄結構與 ownership matrix（`06` §7）同意。
- [ ] D-18、D-19、D-20、D-21、D-34、D-40、D-41、D-42、D-45、D-46 決定（〔R1.1〕artifacts root、clean-tree 時機、E0 registry、兩類 stub 計數）。
- [ ] 工作量調整（`06` §2）同意。

**G. 完成凍結後**

- [ ] 版本字串改為 `cpulp_api_v1.0`。
- [ ] 依 `01` §7 完成 `docs/` 轉寫，轉寫 commit 附每份檔案的 SHA-256 對照。
- [ ] 建立 WP-0 skeleton（下一個 milestone，`09` §3）。

## Experimental matrix freeze — 2026-12-04

The project lead freezes the existing main and E2a matrices without changing the experimental treatments. Formal execution remains subject to the existing E0 and preflight gates.

FROZEN-SHA256 configs/generated/main_matrix_v1.tsv f9bcf24bd3d23dc0bb207d324d5d2ac5c012de7fb4daf13851a73fbec9d067f8
FROZEN-SHA256 configs/generated/e2a_cells_v1.tsv c382b5cb0706cc4f31035fcce2df4c90e63119be3785739ff1e948166b50d053
