"""End-to-end tests for analysis.rq2.pipeline using synthetic_fixture raw_v1 CSVs and manifests."""

import json
import os
import tempfile
import unittest

from analysis.common.synthetic import SYNTHETIC_LABEL, config_fields, make_row, timed_rows, write_csv
from analysis.rq2.pipeline import (
    format_markdown_report,
    main as pipeline_main,
    report_to_dict,
    run_e2_analysis,
    run_e2a_analysis,
)


def _make_manifest(
    session_id: str,
    *,
    campaign_id: str = SYNTHETIC_LABEL,
    binary_sha256: str = "f" * 64,
    platform_id: str = "wsl2-synthetic-node",
    cpu_map_id: str = "cpumap-synthetic",
    policy: str = "pin_and_verify",
) -> dict:
    return {
        "schema_version": "manifest_v1",
        "session_id": session_id,
        "campaign_id": campaign_id,
        "mode": "pilot",
        "build": {"binary_sha256": binary_sha256},
        "platform": {"platform_id": platform_id},
        "placement": {"cpu_map_id": cpu_map_id, "policy": policy},
    }


def _write_manifest(directory: str, manifest: dict) -> str:
    path = os.path.join(directory, f"{manifest['session_id']}.manifest.json")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(manifest, f)
    return path


def _e2a_rows(
    dtype: str,
    strategy: str,
    r_val: int,
    elapsed_seq: list[int],
    *,
    replicate_id: str,
    day_id: str,
    binary_sha256: str = "f" * 64,
    invalid_last: bool = False,
) -> list[dict[str, str]]:
    executor, partition, p_tok = {
        "direct-none-p1": ("direct", "none", "1"),
        "spawn-n-p4": ("spawn", "n", "4"),
        "pool-n-p4": ("pool", "n", "4"),
    }[strategy]
    cid = f"q-m1-{dtype}-{strategy}-seq-r{r_val}"
    sid = f"{SYNTHETIC_LABEL}-{replicate_id}-e2a"
    rows = []
    for idx, ns in enumerate(elapsed_seq):
        is_bad = invalid_last and idx == len(elapsed_seq) - 1
        rows.append(
            make_row(
                binary_sha256=binary_sha256,
                replicate_id=replicate_id,
                process_block_id="e2a",
                session_id=sid,
                manifest_id=sid,
                day_id=day_id,
                config_id=cid,
                experiments="E2a",
                family="q",
                m="1",
                k="2048",
                n="2048",
                ldx="2048",
                ldw="2048",
                ldy="2048",
                dtype=dtype,
                numerical_contract="fp32_ikj_v1" if dtype == "fp32" else "symmetric_w8a8_tensor_v1",
                kernel_id="fp32_ikj_unpacked_v1" if dtype == "fp32" else "w8a8_kernel_v1",
                executor=executor,
                wait_policy={
                    "direct": "none",
                    "spawn": "spawn_start_barrier_v1+join",
                    "pool": "blocking_condvar_v1",
                }[executor],
                partition=partition,
                requested_p=p_tok,
                active_p=p_tok,
                capacity=p_tok,
                scope="sequence_total_v1",
                sample_kind="sequence",
                sample_index=str(idx),
                sequence_id=f"seq-{idx}",
                sequence_r=str(r_val),
                elapsed_ns=str(ns),
                status="invalid" if is_bad else "valid",
                error_code="non_finite_output" if is_bad else "ok",
            )
        )
    return rows


def _main_counterpart_rows(
    dtype: str,
    strategy: str,
    timed_vals: list[int],
    setup_ns: int,
    teardown_ns: int,
    *,
    replicate_id: str,
    day_id: str,
    binary_sha256: str = "f" * 64,
    setup_status: str = "valid",
    teardown_status: str = "valid",
) -> list[dict[str, str]]:
    cid = f"q-m1-{dtype}-{strategy}-op"
    fields = config_fields(cid)
    sid = f"{SYNTHETIC_LABEL}-{replicate_id}-q-m1"
    rows = timed_rows(
        cid,
        timed_vals,
        replicate_id=replicate_id,
        day_id=day_id,
        binary_sha256=binary_sha256,
        experiments="E1;E2;E3",
    )
    for idx, kind, ns, st in (
        ("0", "setup_total", setup_ns, setup_status),
        ("0", "teardown", teardown_ns, teardown_status),
    ):
        vals = dict(
            fields,
            binary_sha256=binary_sha256,
            experiments="E1;E2;E3",
            replicate_id=replicate_id,
            day_id=day_id,
            session_id=sid,
            manifest_id=sid,
            sample_kind=kind,
            sample_index=idx,
            elapsed_ns=str(ns),
            status=st,
            error_code="ok" if st == "valid" else "internal",
        )
        rows.append(make_row(**vals))
    return rows


class TestRq2PipelineEndToEnd(unittest.TestCase):
    def test_e2_end_to_end_with_exclusions_and_missing_session(self) -> None:
        days = [("r1", "d1"), ("r2", "d1"), ("r3", "d2"), ("r4", "d2"), ("r5", "d3"), ("r6", "d3")]
        with tempfile.TemporaryDirectory() as tmp:
            rows = []
            manifest_paths = []
            for rep, day in days:
                sid = f"{SYNTHETIC_LABEL}-{rep}-q-m1"
                manifest_paths.append(_write_manifest(tmp, _make_manifest(sid)))
                # Pool clearly faster than Spawn (200 / 100 = 2.0) and Direct (400 / 100 = 4.0).
                rows.extend(timed_rows("q-m1-fp32-direct-none-p1-op", [400] * 10, rep, day))
                pool_rows = timed_rows("q-m1-fp32-pool-n-p4-op", [100] * 10 + [999], rep, day)
                if rep == "r1":
                    # Inject one invalid row (kept and listed in excluded_rows, not dropped).
                    pool_rows[-1]["status"] = "invalid"
                    pool_rows[-1]["error_code"] = "non_finite_output"
                rows.extend(pool_rows)
                # r6 has only 9 valid spawn samples -> must be excluded from pairing cleanly.
                spawn_n = 9 if rep == "r6" else 10
                rows.extend(timed_rows("q-m1-fp32-spawn-n-p4-op", [200] * spawn_n, rep, day))

            csv_path = os.path.join(tmp, "e2.csv")
            write_csv(csv_path, rows)

            report = run_e2_analysis(
                raw_paths=[csv_path],
                manifest_paths=manifest_paths,
                seed=42,
                replicates=200,
            )

            self.assertEqual(len(report.excluded_rows), 1)
            self.assertEqual(report.excluded_rows[0].rule, "status_invalid")

            by_cmp = {c.comparison: c for c in report.contrasts}
            sp = by_cmp["T_spawn/T_pool"]
            self.assertTrue(sp.primary)
            self.assertTrue(sp.same_p)
            self.assertEqual(len(sp.missing), 1)
            self.assertEqual(sp.missing[0].reason, "baseline_not_run")
            assert sp.summary is not None
            self.assertEqual(len(sp.summary.points), 5)
            self.assertAlmostEqual(sp.summary.geometric_mean, 2.0)
            self.assertEqual(sp.summary.classification, "gain")
            self.assertEqual(len(sp.summary.day_groups), 3)
            self.assertEqual(len(sp.summary.leave_one_day_out), 3)

            dp = by_cmp["T_direct/T_pool"]
            self.assertTrue(dp.primary)
            self.assertFalse(dp.same_p)
            assert dp.summary is not None
            self.assertEqual(len(dp.summary.points), 6)
            self.assertAlmostEqual(dp.summary.geometric_mean, 4.0)

    def test_e2a_and_counterpart_pairing_end_to_end(self) -> None:
        blocks = [("b1", "r1", "d1"), ("b2", "r2", "d1"), ("b3", "r3", "d2"),
                  ("b4", "r4", "d2"), ("b5", "r5", "d3"), ("b6", "r6", "d3")]
        with tempfile.TemporaryDirectory() as tmp:
            e2a_rows = []
            e2a_manifests = []
            main_rows = []
            main_manifests = []

            for b_id, r_id, day in blocks:
                e2a_sid = f"{SYNTHETIC_LABEL}-{b_id}-e2a"
                e2a_manifests.append(_write_manifest(tmp, _make_manifest(e2a_sid)))
                main_sid = f"{SYNTHETIC_LABEL}-{r_id}-q-m1"
                main_manifests.append(_write_manifest(tmp, _make_manifest(main_sid)))

                for dtype in ("fp32", "w8a8"):
                    for r_val in (1, 16, 256):
                        # Include an invalid sequence on (b1, fp32, pool, r=16) so 3 valid remain.
                        if b_id == "b1" and dtype == "fp32" and r_val == 16:
                            e2a_rows.extend(
                                _e2a_rows(
                                    dtype, "pool-n-p4", r_val, [150 * r_val] * 3 + [99999],
                                    replicate_id=b_id, day_id=day, invalid_last=True,
                                )
                            )
                        else:
                            e2a_rows.extend(
                                _e2a_rows(
                                    dtype, "pool-n-p4", r_val, [150 * r_val] * 3,
                                    replicate_id=b_id, day_id=day,
                                )
                            )
                        e2a_rows.extend(
                            _e2a_rows(
                                dtype, "spawn-n-p4", r_val, [300 * r_val] * 3,
                                replicate_id=b_id, day_id=day,
                            )
                        )
                        e2a_rows.extend(
                            _e2a_rows(
                                dtype, "direct-none-p1", r_val, [450 * r_val] * 3,
                                replicate_id=b_id, day_id=day,
                            )
                        )

                # Main matrix counterparts for fp32 only (leave w8a8 absent to test missing_counterpart);
                # mark r6 pool teardown invalid so 5 paired + 1 missing_counterpart.
                main_rows.extend(
                    _main_counterpart_rows(
                        "fp32", "pool-n-p4", [100] * 10, setup_ns=500, teardown_ns=200,
                        replicate_id=r_id, day_id=day,
                        teardown_status="invalid" if r_id == "r6" else "valid",
                    )
                )
                main_rows.extend(
                    _main_counterpart_rows(
                        "fp32", "spawn-n-p4", [250] * 10, setup_ns=100, teardown_ns=50,
                        replicate_id=r_id, day_id=day,
                    )
                )
                main_rows.extend(
                    _main_counterpart_rows(
                        "fp32", "direct-none-p1", [420] * 10, setup_ns=10, teardown_ns=5,
                        replicate_id=r_id, day_id=day,
                    )
                )

            e2a_csv = os.path.join(tmp, "e2a.csv")
            main_csv = os.path.join(tmp, "main.csv")
            write_csv(e2a_csv, e2a_rows)
            write_csv(main_csv, main_rows)

            report = run_e2a_analysis(
                e2a_raw_paths=[e2a_csv],
                e2a_manifest_paths=e2a_manifests,
                main_raw_paths=[main_csv],
                main_manifest_paths=main_manifests,
                seed=7,
                replicates=200,
            )

            self.assertEqual(len(report.block_cells), 6 * 18)
            self.assertEqual(len(report.excluded_rows), 1)
            self.assertEqual(report.excluded_rows[0].rule, "status_invalid")

            by_contrast = {(c.dtype, c.r, c.comparison): c for c in report.contrasts}
            sp16 = by_contrast[("fp32", 16, "L_spawn/L_pool")]
            self.assertTrue(sp16.same_p)
            assert sp16.summary is not None
            self.assertAlmostEqual(sp16.summary.geometric_mean, 2.0)

            dp256 = by_contrast[("w8a8", 256, "L_direct/L_pool")]
            self.assertFalse(dp256.same_p)
            assert dp256.summary is not None
            self.assertAlmostEqual(dp256.summary.geometric_mean, 3.0)

            # fp32 pool r16: 5 paired (500 + 16*100 + 200 = 2300.0 ns), 1 missing_counterpart (r6 teardown).
            pool_r16 = report.counterpart_summaries["q-m1-fp32-pool-n-p4-seq-r16"]
            self.assertEqual(pool_r16.paired_count, 5)
            self.assertEqual(pool_r16.missing_counterpart_count, 1)
            self.assertEqual(pool_r16.mismatched_identity_count, 0)
            self.assertEqual(len(pool_r16.measured_medians_ns), 6)

            paired_b1 = next(
                m.estimate
                for m in report.counterpart_matches
                if m.replicate_id == "b1" and m.estimate.cell_id == "q-m1-fp32-pool-n-p4-seq-r16"
            )
            self.assertEqual(paired_b1.status, "paired")
            self.assertAlmostEqual(paired_b1.l_hat_ns, 2300.0)
            self.assertAlmostEqual(paired_b1.measured_l_ns, 2400.0)
            self.assertAlmostEqual(paired_b1.diff_ns, 100.0)

            # w8a8 counterpart absent -> all 6 missing_counterpart, measured medians intact.
            w8_r1 = report.counterpart_summaries["q-m1-w8a8-pool-n-p4-seq-r1"]
            self.assertEqual(w8_r1.paired_count, 0)
            self.assertEqual(w8_r1.missing_counterpart_count, 6)
            self.assertEqual(len(w8_r1.measured_medians_ns), 6)

    def test_e2a_mismatched_identity_never_substitutes_and_preserves_measured(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            e2a_sid = f"{SYNTHETIC_LABEL}-b1-e2a"
            main_sid = f"{SYNTHETIC_LABEL}-r1-q-m1"
            e2a_m = _write_manifest(tmp, _make_manifest(e2a_sid, platform_id="node-a"))
            main_m = _write_manifest(tmp, _make_manifest(main_sid, platform_id="node-b"))

            e2a_csv = os.path.join(tmp, "e2a.csv")
            main_csv = os.path.join(tmp, "main.csv")
            write_csv(e2a_csv, _e2a_rows("fp32", "pool-n-p4", 1, [300, 310, 320], replicate_id="b1", day_id="d1"))
            write_csv(main_csv, _main_counterpart_rows("fp32", "pool-n-p4", [100] * 10, 50, 20, replicate_id="r1", day_id="d1"))

            report = run_e2a_analysis(
                e2a_raw_paths=[e2a_csv],
                e2a_manifest_paths=[e2a_m],
                main_raw_paths=[main_csv],
                main_manifest_paths=[main_m],
                seed=99,
                replicates=100,
            )
            sm = report.counterpart_summaries["q-m1-fp32-pool-n-p4-seq-r1"]
            self.assertEqual(sm.paired_count, 0)
            self.assertEqual(sm.mismatched_identity_count, 1)
            self.assertEqual(sm.measured_medians_ns, (310.0,))
            self.assertEqual(report.counterpart_matches[0].estimate.status, "mismatched_identity")

    def test_cli_writes_valid_json_and_markdown(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            rows = []
            for rep, day in (("r1", "d1"), ("r2", "d2")):
                rows.extend(timed_rows("q-m1-fp32-direct-none-p1-op", [300] * 10, rep, day))
                rows.extend(timed_rows("q-m1-fp32-spawn-n-p4-op", [200] * 10, rep, day))
                rows.extend(timed_rows("q-m1-fp32-pool-n-p4-op", [100] * 10, rep, day))
            e2_csv = os.path.join(tmp, "e2.csv")
            e2a_csv = os.path.join(tmp, "e2a.csv")
            write_csv(e2_csv, rows)
            write_csv(
                e2a_csv,
                _e2a_rows("fp32", "spawn-n-p4", 1, [200] * 3, replicate_id="b1", day_id="d1")
                + _e2a_rows("fp32", "pool-n-p4", 1, [100] * 3, replicate_id="b1", day_id="d1")
                + _e2a_rows("fp32", "spawn-n-p4", 1, [200] * 3, replicate_id="b2", day_id="d2")
                + _e2a_rows("fp32", "pool-n-p4", 1, [100] * 3, replicate_id="b2", day_id="d2"),
            )
            json_out = os.path.join(tmp, "out.json")
            md_out = os.path.join(tmp, "out.md")

            rc = pipeline_main(
                [
                    "--e2-raw", e2_csv,
                    "--e2a-raw", e2a_csv,
                    "--seed", "123",
                    "--replicates", "100",
                    "--json-out", json_out,
                    "--md-out", md_out,
                ]
            )
            self.assertEqual(rc, 0)
            with open(json_out, encoding="utf-8") as f:
                data = json.load(f)
            self.assertIn("e2", data)
            self.assertIn("e2a", data)
            with open(md_out, encoding="utf-8") as f:
                md = f.read()
            self.assertIn("E2 Same-Session Lifecycle Contrasts", md)
            self.assertIn("E2a Finite-Call Amortization Contrasts", md)
            self.assertIn("no break-even R is extrapolated", md)

            # Smoke check serialization & formatting helpers directly.
            rep_e2 = run_e2_analysis(raw_paths=[e2_csv], seed=123, replicates=50)
            self.assertIn("e2", report_to_dict(e2_report=rep_e2))
            self.assertIn("q-m1-fp32-n-p4", format_markdown_report(e2_report=rep_e2))


if __name__ == "__main__":
    unittest.main()
