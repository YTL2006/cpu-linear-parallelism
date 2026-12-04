"""synthetic_fixture: RQ3 pipeline tests, not benchmark results."""

import json
import os
import tempfile
import unittest

from analysis.common.synthetic import timed_rows, write_csv
from analysis.rq3.metrics import DIRECT, expected_strategies
from analysis.rq3.pipeline import (
    config_id,
    expected_configs,
    collect_sessions,
    collect_from_files,
)


def fixture(m=8, rep="r1", day="d1"):
    rows = []

    for dtype in ("fp32", "w8a8"):
        for i, p in enumerate(expected_strategies(m)):
            c = 1000 // (i + 1)

            if dtype == "w8a8":
                c //= 2

            overhead = 100 if dtype == "fp32" else 300

            for scope in ("cp", "op"):
                t = c if scope == "cp" else c + overhead

                rows.extend(timed_rows(
                    config_id(m, dtype, p, scope),
                    [t] * 10,
                    replicate_id=rep,
                    day_id=day,
                    x_hash="a" * 16,
                    w_hash="b" * 16,
                    wq_hash="c" * 16 if dtype == "w8a8" else "",
                    experiments="E3",
                ))

    manifest = {
        "schema_version": "manifest_v1",
        "session_id": rows[0]["session_id"],
        "campaign_id": "synthetic_fixture",
        "mode": "pilot",
        "build": {
            "source_rev": "0" * 40,
            "build_variant_id": "bv-synthetic",
            "binary_sha256": "f" * 64,
        },
        "platform": {
            "platform_id": "plat-synthetic",
        },
        "placement": {
            "cpu_map_id": "cpumap-synthetic",
            "policy": "pin_and_verify",
        },
        "time": {
            "day_id": day,
            "time_window_id": None,
        },
        "seeds": {
            "input_seed": "1",
        },
    }

    return rows, manifest


class PipelineTest(unittest.TestCase):

    def test_expected_config_count(self):
        configs = expected_configs()

        self.assertEqual(len(configs), 52)

        self.assertFalse(any(
            c.startswith("q-m1-") and "-pool-m-" in c
            for c in configs
        ))

        self.assertFalse(any("-spawn-" in c for c in configs))

    def test_complete_grid(self):
        rows, manifest = fixture()
        result = collect_sessions(rows, [manifest])
        session = result["sessions"][0]

        self.assertEqual(session["missing_configs"], [])
        self.assertEqual(session["excluded_timed_rows"], [])

        self.assertAlmostEqual(
            session["fits"]["fp32"]["a_hat_ns"], 100
        )

        self.assertAlmostEqual(
            session["fits"]["w8a8"]["a_hat_ns"], 300
        )

        self.assertAlmostEqual(
            session["cross_dtype"][DIRECT][
                "compute_fp32_over_w8a8_diagnostic"
            ], 2
        )

    def test_all_shapes(self):
        rows = []
        manifests = []

        for m in (1, 8, 128):
            r, manifest = fixture(m)
            rows.extend(r)
            manifests.append(manifest)

        result = collect_sessions(rows, manifests)

        self.assertEqual(len(result["sessions"]), 3)
        self.assertEqual(result["unobserved_shapes"], [])

        n = sum(
            len(grid[scope])
            for s in result["sessions"]
            for grid in s["grids"].values()
            for scope in ("cp", "op")
        )

        self.assertEqual(n, 52)

    def test_incomplete_grid_preserves_contrasts(self):
        rows, manifest = fixture()
        missing = config_id(8, "fp32", "pool-n-p8", "op")

        rows = [r for r in rows if r["config_id"] != missing]

        s = collect_sessions(rows, [manifest])["sessions"][0]

        self.assertIsNone(s["fits"]["fp32"])
        self.assertIsNotNone(s["fits"]["w8a8"])

        self.assertEqual(s["missing_configs"], [{
            "config_id": missing,
            "reason": "config_absent",
        }])

        self.assertIn(
            "compute_speedup",
            s["contrasts"]["fp32"]["pool-n-p8"],
        )

        self.assertNotIn(
            "operator_speedup",
            s["contrasts"]["fp32"]["pool-n-p8"],
        )

        self.assertIn(
            "operator_speedup",
            s["contrasts"]["fp32"]["pool-n-p4"],
        )

    def test_insufficient_samples(self):
        rows, manifest = fixture()
        target = config_id(8, "fp32", "pool-n-p4", "cp")

        for r in rows:
            if r["config_id"] == target and r["sample_index"] == "0":
                r["status"] = "invalid"
                break

        s = collect_sessions(rows, [manifest])["sessions"][0]

        self.assertIsNone(s["fits"]["fp32"])

        self.assertEqual(s["missing_configs"], [{
            "config_id": target,
            "reason": "insufficient_valid_timed_samples",
            "n_valid_timed": 9,
        }])

        self.assertEqual(len(s["excluded_timed_rows"]), 1)

    def test_input_hash_mismatch(self):
        rows, manifest = fixture()
        rows[-1]["x_hash"] = "d" * 16

        with self.assertRaises(ValueError):
            collect_sessions(rows, [manifest])

    def test_quantized_weight_hash_mismatch(self):
        rows, manifest = fixture()
        rows[-1]["wq_hash"] = "d" * 16

        with self.assertRaises(ValueError):
            collect_sessions(rows, [manifest])

    def test_missing_input_hash(self):
        rows, manifest = fixture()

        for r in rows:
            r["w_hash"] = ""

        with self.assertRaises(ValueError):
            collect_sessions(rows, [manifest])

    def test_manifest_mismatch(self):
        rows, manifest = fixture()
        manifest["seeds"]["input_seed"] = "2"

        with self.assertRaises(ValueError):
            collect_sessions(rows, [manifest])

    def test_treatment_mismatch(self):
        rows, manifest = fixture()
        rows[0]["k"] = "1024"

        with self.assertRaises(ValueError):
            collect_sessions(rows, [manifest])

    def test_mixed_build_rejected(self):
        rows, manifest = fixture()
        rows[0]["binary_sha256"] = "a" * 64

        with self.assertRaises(ValueError):
            collect_sessions(rows, [manifest])

    def test_missing_manifest(self):
        rows, _ = fixture()

        with self.assertRaises(ValueError):
            collect_sessions(rows, [])

    def test_sessions_not_pooled(self):
        rows1, manifest1 = fixture(rep="r1", day="d1")
        rows2, manifest2 = fixture(rep="r2", day="d2")

        for r in rows2:
            r["elapsed_ns"] = str(int(r["elapsed_ns"]) * 2)

        result = collect_sessions(
            rows1 + rows2,
            [manifest1, manifest2],
        )

        s1, s2 = result["sessions"]

        self.assertEqual(s1["grids"]["fp32"]["cp"][DIRECT], 1000)
        self.assertEqual(s2["grids"]["fp32"]["cp"][DIRECT], 2000)

        self.assertEqual(s1["day_id"], "d1")
        self.assertEqual(s2["day_id"], "d2")

    def test_file_loading(self):
        rows, manifest = fixture()

        with tempfile.TemporaryDirectory() as tmp:
            raw_path = os.path.join(tmp, "raw.csv")
            manifest_path = os.path.join(tmp, "manifest.json")

            write_csv(raw_path, rows)

            with open(manifest_path, "w", encoding="utf-8") as f:
                json.dump(manifest, f)

            result = collect_from_files(
                [raw_path], [manifest_path]
            )

            self.assertEqual(len(result["sessions"]), 1)
            self.assertEqual(result["sessions"][0]["missing_configs"], [])


if __name__ == "__main__":
    unittest.main()
