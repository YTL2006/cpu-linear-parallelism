"""Tests for analysis.common.raw on synthetic_fixture rows (never pilot or formal data)."""

import json
import os
import tempfile
import unittest

from analysis.common.raw import (
    RawValidationError,
    check_single_identity,
    load_manifest,
    load_raw,
    paired_points,
    ratio_of_ratios_by_replicate,
    session_medians,
)
from analysis.common.stats import RatioPoint, summarize_ratios
from analysis.common.synthetic import SYNTHETIC_LABEL, make_row, timed_rows, write_csv

POOL = "q-m8-fp32-pool-n-p4-op"
DIRECT = "q-m8-fp32-direct-none-p1-op"


def manifest(session_id, platform_id="plat-synthetic", policy="pin_and_verify",
             cpu_map_id="cpumap-synthetic", binary="f" * 64):
    return {
        "schema_version": "manifest_v1",
        "session_id": session_id,
        "campaign_id": SYNTHETIC_LABEL,
        "mode": "pilot",
        "build": {"binary_sha256": binary},
        "platform": {"platform_id": platform_id},
        "placement": {"cpu_map_id": cpu_map_id, "policy": policy},
    }


class RawTestCase(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = self._tmp.name

    def tearDown(self):
        self._tmp.cleanup()

    def csv_of(self, rows, name="raw.csv"):
        path = os.path.join(self.dir, name)
        write_csv(path, rows)
        return path


class LoadRawTest(RawTestCase):
    def test_valid_file_round_trips(self):
        rows = timed_rows(POOL, [1000] * 10)
        loaded = load_raw([self.csv_of(rows)])
        self.assertEqual(loaded, rows)
        self.assertTrue(all(r["campaign_id"] == SYNTHETIC_LABEL for r in loaded))

    def test_validator_errors_are_raised(self):
        bad = timed_rows(POOL, [1000] * 10)
        bad[3]["status"] = "maybe"  # unknown enum (§5.5 item 1)
        with self.assertRaises(RawValidationError) as ctx:
            load_raw([self.csv_of(bad)])
        self.assertTrue(any("unknown status" in e for e in ctx.exception.errors))

        dup = timed_rows(POOL, [1000] * 10)
        dup[1]["sample_index"] = "0"  # duplicate key
        with self.assertRaises(RawValidationError):
            load_raw([self.csv_of(dup, "dup.csv")])

    def test_no_files_is_an_error(self):
        with self.assertRaises(ValueError):
            load_raw([])


class SessionMedianTest(unittest.TestCase):
    def test_median_and_exclusions(self):
        rows = timed_rows(POOL, [100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 10**9])
        rows[0]["status"] = "invalid"
        rows[1]["status"] = "not_run"
        rows[2]["elapsed_ns"] = ""
        # non-timed rows never count
        rows.append(make_row(**{**rows[3], "sample_kind": "warmup", "elapsed_ns": "1"}))
        m = session_medians(rows)[(rows[3]["session_id"], POOL)]
        # used: 130..190 (7 values) + the slow 1e9 sample, which is kept (§5.5 item 3) -> 8 < 10
        self.assertEqual(m.n_valid_timed, 8)
        self.assertEqual(m.status, "not_run")
        self.assertIsNone(m.median_ns)
        self.assertEqual(
            [(e.sample_index, e.rule) for e in m.excluded],
            [("0", "status_invalid"), ("1", "status_not_run"), ("2", "missing_elapsed_ns")],
        )

    def test_ten_valid_samples_give_a_median(self):
        rows = timed_rows(POOL, [100 + 10 * i for i in range(10)] + [10**9])
        m = session_medians(rows)[(rows[0]["session_id"], POOL)]
        self.assertEqual((m.status, m.n_valid_timed), ("valid", 11))
        self.assertEqual(m.median_ns, 150.0)  # slow sample kept; median is robust to it

    def test_config_without_timed_rows_is_not_run(self):
        rows = [make_row(sample_kind="validation_pre", elapsed_ns="")]
        m = session_medians(rows)[(rows[0]["session_id"], rows[0]["config_id"])]
        self.assertEqual((m.status, m.n_valid_timed, m.excluded), ("not_run", 0, ()))

    def test_session_labels_must_be_consistent(self):
        rows = timed_rows(POOL, [100] * 10)
        rows[4]["day_id"] = "d9"
        with self.assertRaises(ValueError):
            session_medians(rows)


class PairingTest(unittest.TestCase):
    def test_known_ratio_is_recovered_per_session(self):
        rows = []
        for rep, day, ratio in (("r1", "d1", 1.25), ("r2", "d1", 1.5), ("r3", "d2", 2.0)):
            rows += timed_rows(DIRECT, [int(800 * ratio)] * 10, rep, day)
            rows += timed_rows(POOL, [800] * 10, rep, day)
        pairs = paired_points(session_medians(rows), DIRECT, POOL)
        self.assertEqual([p.ratio for p in pairs.points], [1.25, 1.5, 2.0])
        self.assertEqual([p.day_id for p in pairs.points], ["d1", "d1", "d2"])
        self.assertEqual(pairs.missing, ())

    def test_missing_and_not_run_sessions_are_listed_not_filled(self):
        rows = timed_rows(DIRECT, [1200] * 10, "r1") + timed_rows(POOL, [1000] * 10, "r1")
        rows += timed_rows(DIRECT, [1200] * 10, "r2")  # pool absent in r2
        rows += timed_rows(DIRECT, [1200] * 10, "r3") + timed_rows(POOL, [1000] * 9, "r3")  # 9 < 10
        pairs = paired_points(session_medians(rows), DIRECT, POOL)
        self.assertEqual(len(pairs.points), 1)
        self.assertEqual(
            [(m.unit_id.split("-")[-3], m.reason) for m in pairs.missing],
            [("r2", "strategy_absent"), ("r3", "strategy_not_run")],
        )

    def test_ratio_of_ratios_pairs_by_replicate(self):
        num = [RatioPoint("up-1", "r1", "d1", 1.2), RatioPoint("up-2", "r2", "d2", 1.5)]
        den = [RatioPoint("dn-1", "r1", "d1", 0.8), RatioPoint("dn-3", "r3", "d3", 1.0)]
        points, missing = ratio_of_ratios_by_replicate(num, den)
        self.assertEqual(len(points), 1)
        self.assertAlmostEqual(points[0].ratio, 1.5, places=12)
        self.assertEqual(points[0].replicate_id, "r1")
        self.assertEqual([(m.unit_id, m.reason) for m in missing],
                         [("r2", "denominator_absent"), ("r3", "numerator_absent")])
        # different days stay visible
        p2, _ = ratio_of_ratios_by_replicate([RatioPoint("a", "r1", "d1", 1.0)],
                                             [RatioPoint("b", "r1", "d2", 1.0)])
        self.assertEqual(p2[0].day_id, "d1|d2")


class IdentityTest(RawTestCase):
    def test_single_identity_passes(self):
        rows = timed_rows(POOL, [100] * 10, "r1") + timed_rows(POOL, [100] * 10, "r2")
        sessions = sorted({r["session_id"] for r in rows})
        ident = check_single_identity(rows, [manifest(s) for s in sessions])
        self.assertEqual(ident.values["build_variant_id"], "bv-synthetic")
        self.assertEqual((ident.platform_id, ident.placement_policy), ("plat-synthetic", "pin_and_verify"))

    def test_mixed_build_or_cpu_map_is_rejected(self):
        for col in ("build_variant_id", "binary_sha256", "cpu_map_id", "campaign_id"):
            rows = timed_rows(POOL, [100] * 10, "r1") + timed_rows(POOL, [100] * 10, "r2")
            rows[-1][col] = "other"
            with self.assertRaises(ValueError, msg=col):
                check_single_identity(rows)

    def test_mixed_platform_or_policy_in_manifests_is_rejected(self):
        rows = timed_rows(POOL, [100] * 10, "r1") + timed_rows(POOL, [100] * 10, "r2")
        s1, s2 = sorted({r["session_id"] for r in rows})
        with self.assertRaises(ValueError):
            check_single_identity(rows, [manifest(s1), manifest(s2, platform_id="other-node")])
        with self.assertRaises(ValueError):
            check_single_identity(rows, [manifest(s1), manifest(s2, policy="unpinned")])
        with self.assertRaises(ValueError):
            check_single_identity(rows, [manifest(s1)])  # s2 has no manifest
        with self.assertRaises(ValueError):
            check_single_identity(rows, [manifest(s1, binary="0" * 64), manifest(s2, binary="0" * 64)])

    def test_load_manifest(self):
        path = os.path.join(self.dir, "m.json")
        with open(path, "w") as f:
            json.dump(manifest("s1"), f)
        self.assertEqual(load_manifest(path)["session_id"], "s1")
        bad = manifest("s1")
        del bad["placement"]["policy"]
        with open(path, "w") as f:
            json.dump(bad, f)
        with self.assertRaises(ValueError):
            load_manifest(path)


class EndToEndTest(RawTestCase):
    def test_six_replicates_over_three_days(self):
        # Direct / Pool latency ratio per replicate is known; the pipeline must recover it.
        truth = {"r1": 1.10, "r2": 1.20, "r3": 0.95, "r4": 1.05, "r5": 1.15, "r6": 1.00}
        days = {"r1": "d1", "r2": "d1", "r3": "d2", "r4": "d2", "r5": "d3", "r6": "d3"}
        rows = []
        for rep, ratio in truth.items():
            rows += timed_rows(DIRECT, [int(2000 * ratio)] * 10, rep, days[rep])
            rows += timed_rows(POOL, [2000] * 10, rep, days[rep])
        loaded = load_raw([self.csv_of(rows)])
        check_single_identity(loaded)
        pairs = paired_points(session_medians(loaded), DIRECT, POOL)
        self.assertEqual([p.ratio for p in pairs.points], list(truth.values()))
        summary = summarize_ratios("direct/pool", pairs.points, seed=2026)
        self.assertAlmostEqual(summary.geometric_mean, 1.0716, places=4)
        self.assertEqual(len(summary.leave_one_day_out), 3)


if __name__ == "__main__":
    unittest.main()
