# M1 Contract Errata (C1–C3) — narrow cross-file clarifications for the WP-0 skeleton

| Field | Value |
|---|---|
| Status | **ACCEPTED for starter development** by the project lead (2026-11-13, Phase 1 lead review decision `PP_Phase1_Lead_Review_Decision.md`, outside the repo). `contract-v1.0` is not frozen yet; C1–C3 become part of it only at the freeze |
| Approval scope | The lead approved the C1–C3 rules below as currently written and implemented in the Starter. This approval does not verify the wording against `PP_M0A_R1_1_Freeze_Review.md`: that file is still missing, so the provenance caveat in the "Source of C1–C3" row still applies |
| Date | 2026-11-09 (written); 2026-11-13 (accepted for starter development) |
| Base | R1.1 planning set (`/home/meizz/pp-final/m0a-design/`, SHA-256 in `TRANSCRIPTION_SHA256.tsv`) |
| Source of C1–C3 | The task brief names three items from `PP_M0A_R1_1_Freeze_Review.md`: "external E0 case-result path, candidate-scoped stub scan, E0 per-case source identity". **That file was not present in the workspace**, so the wording below is derived from the R1.1 documents and the brief only (UNVERIFIED against the freeze review) |
| Scope | Clarifies conflicts between existing sections. No architecture change, no numerical formula, timing scope, 164/18 matrix, ownership or dependency change |

## C1 — E0 case results are written outside the checkout

**Conflict.** `07` §3 (N08) sets `CPULP_E0_RESULTS_DIR` to `build/<preset>/e0_cases/`, i.e. inside the source checkout. `01` §6, `04` §1 and `07` §5 rule 6 / §5.2 require every run-time output, including "各 variant 的 CTest log 與 case 結果", to go to the artifacts root.

**Clarification (replaces the `e0_cases` path in `07` §3; refines `05` §2 and §7.4).**

1. Case records are written to `<artifacts-root>/e0-cases/<preset>/<ID>.<preset>.json`.
2. The artifacts root is the CMake cache variable `CPULP_ARTIFACTS_ROOT` (default: environment `CPULP_ARTIFACTS_ROOT`, else `$HOME/cpulp-artifacts`). Configure fails if it is relative, inside the checkout, or an ancestor of the checkout.
3. CTest passes it to each test through the test `ENVIRONMENT` property, not `testPresets`. The path is then identical with and without presets (`07` §3 fallback).
4. The C++ harness and `tests/support/py_cases.py` refuse a results directory inside the checkout (exit 2 = FAIL).
5. `e0_gate.py --results-root` defaults to `<artifacts-root>/e0-cases`. It copies the records it used into `<artifacts-root>/e0/<e0_group_id>/cases/<preset>/`, next to `e0_report.json`.

## C2 — The stub count is scoped to the formal candidate's link closure

**Conflict.** `07` §5 defines `source_stub_count` over "該 variant 的 `compile_commands.json` 所列 translation units". That list includes every test executable. E0-U-STUB-04 (`05` §3.8) requires a test executable that contains a never-called stub, so every variant would count it, and the candidate could never reach `stub_count = 0`. N03 states the intent: "count both in every source linked to the candidate".

**Clarification (replaces the compile_commands wording in `07` §5).**

1. `source_stub_count` counts `CPULP_STUB(` and `CPULP_STATUS_STUB(` occurrences, excluding `#define` lines.
   - It covers the translation units linked into `cpulp_bench`. CMake writes them to `build/<preset>/candidate_sources.txt`: `cpulp_core`, `cpulp_kernels`, `cpulp_quant`, `cpulp_runtime`, `cpulp_operator`, `cpulp_test_reference`, `cpulp_bench_lib` and `cpulp_bench`.
   - It also covers the headers in those directories and in `include/`.
2. `binary_stub_markers` is the number of distinct `CPULP_STUB_MARKER:` strings in that variant's `bin/cpulp_bench`. `cpulp_bench` links the candidate libraries whole-archive, so every candidate translation unit is present in the binary even when nothing references it yet.
3. Test-only code is outside the scope: `tests/support`, test executables, `cpulp_stub_marker_probe` and `tests/fixtures`. Negative-test fixtures therefore never change the candidate's count. `check_stubs.py --binary/--sources/--source-root` can still scan any file explicitly, which is how E0-U-STUB-01..04 run.
4. The bypass rule is unchanged: any `ErrorCode::kNotImplemented` under `src/` is a violation.

Note: `tests/reference` is in the closure because `04` §2.4 requires the runner to compute and cache the FP64 / W8A8 references. Its stubs therefore count toward the candidate.

## C3 — Each E0 case record carries its source identity

**Conflict.** `05` §2 lists the record fields `id, variant, build_variant_id, binary_sha256, result, checks_executed, reason`, and they carry no source identity. Two things depend on comparing records with the group's `source_tree_sha256`: `05` §7.3 rule 1 / `07` §5 rule 1 (group consistency) and E0-U-GATE-05. Python cases have no compiled binary at all, and a stale record from an earlier source can survive in a reused results directory.

**Clarification (extends `05` §2; `05` §7.4 item 3 checks the new fields).**

1. Every record adds the following fields:
   - `schema_version = "e0_case_result_v1"`
   - `executable`: the path relative to `build/<preset>/bin/`, or `tests/support/py_cases.py`
   - `source_rev` and `source_tree_sha256`, copied at run time from the variant's `build_info.json` (passed as `CPULP_BUILD_INFO`)
   - `started_utc` and `finished_utc`
2. `e0_gate.py` rejects a record in any of these cases:
   - its `source_rev` or `source_tree_sha256` differs from the group's;
   - its `binary_sha256` differs from `build_info.json` `binaries[executable]`. For Python cases the comparison is with the SHA-256 of the script in the checkout;
   - its `executable` differs from the registry.
3. A provisional `FAIL` record is written when a case starts. A crash therefore leaves FAIL, a stub exit (77) leaves NOT_RUN, and only a completed case can leave PASS.

---

# M1-R2 Accepted Starter-Development Contract Errata (L1, L3, L4)

Status: ACCEPTED for starter development by the project lead.

R2-E1 through R2-E4 supersede conflicting earlier implementation
instructions for the starter-dev baseline.

The formal Contract v1.0 has not yet been tagged.

## R2-E1 — Formal authority is the campaign pipeline, not the runner (04 §1.1 heading, 07 §5 rule 3)

**Frozen text.** 04 §1.1: "runner 與 `run_campaign.py` 都要檢查"; 07 §5 rule 3: "runner 啟動時自行計算 SHA-256；不相等就拒絕 formal".
**Proposal.** `run_campaign.py` runs the full preflight once per invocation and records a PASS authorization (`<campaign>/authorizations/<id>.json`). `cpulp_bench` runs no preflight. A direct `--mode formal` without `--formal-authorization` is rejected. With it, the bench still computes its own SHA-256 and records it in every raw row and manifest. `import_results.py` accepts formal sessions only with a matching PASS authorization, the campaign binary SHA, the campaign plan hash and the campaign order hash. The runner still refuses fault-injection and trace builds and still requires `--order`.

## R2-E2 — Per-session check is lighter (04 §1.1 rule 0)

**Frozen text.** "在**每一個** session process 啟動前，`check_source_clean.py` 通過" (clean tree + recomputed `source_tree_sha256`).
**Proposal.** The full check, including the `source_tree_sha256` recompute, runs once per `run_campaign.py` invocation. Before each further session, `run_campaign.session_check` verifies:
- the bench SHA-256, plan SHA-256 and order SHA-256 are unchanged;
- `git status --porcelain` is empty.

No source tree re-hash and no E0 re-parse happen per session.

## R2-E3 — `source_rev` is provenance at formal entry (04 §1.1 rule 2)

**Frozen text.** The report's `source_rev` and `source_tree_sha256` must equal the checkout.
**Proposal.** At formal entry, only `source_tree_sha256`, `dirty = false`, the candidate binary SHA-256 and `build_variant_id` must match. A different `source_rev` with an identical `source_tree_sha256` is recorded as an informational note in the authorization record, for example after a docs-only commit; `docs/` is outside the digest scope (07 §5 rule 7). The E0 gate itself is unchanged (05 §7.3 rule 1: one `source_rev` per evidence group).

## R2-E4 — The order is frozen per campaign (04 §3.5)

**Frozen text.** "輸出 `order_<campaign>.tsv`…，進 Git 並記 hash".
**Proposal.** A formal campaign gives `--order` and `--order-seed`. The order must be byte-identical to `make_order.py` output for that seed and must pass `make_order.validate_order`. `run_campaign.py` copies it to `<campaign>/order.tsv`. The campaign identity in `campaign.json` records its SHA-256, the seed and the validation result, and a resume with another order or seed is refused. The order reaches `results/` through `import_results.py` instead of a source commit. The main and E2a matrix hashes remain `FROZEN-SHA256` lines in `docs/decisions/CHANGELOG.md`; they are set once, as contract assets.
