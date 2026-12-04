import copy
import unittest

from analysis.rq3.evidence import (
    array_hash,
    fnv1a64,
    target_from_rows,
    validate_evidence,
    verify_platform,
)

from analysis.rq3.metrics import (
    DIRECT,
    expected_strategies,
)

from scripts import capture_platform


def fixture():
    campaign = {
        "campaign_id": "synthetic",
        "source_rev": "test-rev",
        "build_variant_id": "test-build",
        "binary_sha256": "a" * 64,
        "plan_sha256": "b" * 64,
        "cpu_map": "0,2,4,6,8,10,12,14",
        "input_seed_scheme": "cpulp-input-v2",
    }

    session = {
        "m": 1,
        "session_id": "synthetic-r1-q-m1",
        "replicate_id": "r1",
        "day_id": "d1",
        "time_window_id": "w1",
    }

    y = [1.0] * 2048
    r = [2.0] * 2048

    checksum = array_hash(y, "<f")

    rows = []

    for strategy in expected_strategies(1):
        base = {
            "config_id": f"q-m1-w8a8-{strategy}-op",
            "status": "valid",
            "input_seed": "1",
            "x_hash": "a" * 16,
            "w_hash": "b" * 16,
            "wq_hash": "c" * 16,
            "scale_x": "0x1p-7",
            "scale_w": "0x1p-7",
        }

        for kind in ("validation_pre", "validation_post"):
            rows.append({
                **base,
                "sample_kind": kind,
                "correctness": "pass",
                "checksum": checksum,
                "elapsed_ns": "",
            })

        for i in range(10):
            rows.append({
                **base,
                "sample_kind": "timed",
                "sample_index": str(i),
                "correctness": "not_checked",
                "checksum": "",
                "elapsed_ns": "100",
            })

    target, problem = target_from_rows(
        session, rows, campaign
    )

    assert problem is None

    evidence = {
        **target["expected"],
        "reference_hash": array_hash(r, "<d"),
        "y_w8a8": [v.hex() for v in y],
        "r_fp64": [v.hex() for v in r],
    }

    return campaign, session, rows, target, evidence


class EvidenceTests(unittest.TestCase):

    def test_fnv_known_answer(self):
        self.assertEqual(
            fnv1a64(b"hello"),
            "a430d84680aabd0b",
        )

    def test_actual_metrics(self):
        _, _, _, target, evidence = fixture()

        result = validate_evidence(
            evidence, target
        )

        e = result["metrics"]

        self.assertEqual(e["count"], 2048)
        self.assertEqual(e["mae"], 1.0)
        self.assertEqual(e["rmse"], 1.0)
        self.assertEqual(e["max_abs"], 1.0)
        self.assertEqual(e["relative_l2"], 0.5)
        self.assertAlmostEqual(e["cosine"], 1.0)

        self.assertEqual(
            len(result["matched_configs"]), 3
        )

    def test_input_identity_mismatch(self):
        _, _, _, target, evidence = fixture()

        evidence["x_hash"] = "d" * 16

        with self.assertRaisesRegex(
            ValueError, "x_hash mismatch"
        ):
            validate_evidence(evidence, target)

    def test_output_tampering(self):
        _, _, _, target, evidence = fixture()

        evidence["y_w8a8"][0] = (3.0).hex()

        with self.assertRaisesRegex(
            ValueError, "output checksum mismatch"
        ):
            validate_evidence(evidence, target)

    def test_reference_tampering(self):
        _, _, _, target, evidence = fixture()

        evidence["r_fp64"][0] = (3.0).hex()

        with self.assertRaisesRegex(
            ValueError, "reference hash mismatch"
        ):
            validate_evidence(evidence, target)

    def test_non_fp32_output_rejected(self):
        _, _, _, target, evidence = fixture()

        evidence["y_w8a8"][0] = (
            1.0 + 2.0**-40
        ).hex()

        with self.assertRaisesRegex(
            ValueError, "representable as FP32"
        ):
            validate_evidence(evidence, target)

    def test_missing_output_element(self):
        _, _, _, target, evidence = fixture()

        evidence["y_w8a8"].pop()

        with self.assertRaisesRegex(
            ValueError, "element count mismatch"
        ):
            validate_evidence(evidence, target)

    def test_strategy_checksum_disagreement(self):
        campaign, session, rows, _, _ = fixture()

        for row in rows:
            if (
                "pool-n-p4" in row["config_id"]
                and row["sample_kind"].startswith("validation")
            ):
                row["checksum"] = "d" * 16

        with self.assertRaisesRegex(
            ValueError, "strategies disagree"
        ):
            target_from_rows(
                session, rows, campaign
            )

    def test_missing_validation_post(self):
        campaign, session, rows, _, _ = fixture()

        rows = [
            row for row in rows
            if not (
                "pool-n-p4" in row["config_id"]
                and row["sample_kind"] == "validation_post"
            )
        ]

        with self.assertRaisesRegex(
            ValueError, "missing validation_post"
        ):
            target_from_rows(
                session, rows, campaign
            )

    def test_missing_direct_counterpart(self):
        campaign, session, rows, _, _ = fixture()

        rows = [
            row for row in rows
            if DIRECT not in row["config_id"]
        ]

        target, missing = target_from_rows(
            session, rows, campaign
        )

        self.assertIsNone(target)

        self.assertEqual(
            missing["reason"],
            "direct1_counterpart_missing",
        )

    def test_partial_grid(self):
        campaign, session, rows, _, _ = fixture()

        rows = [
            row for row in rows
            if "pool-n-p8" not in row["config_id"]
        ]

        target, missing = target_from_rows(
            session, rows, campaign
        )

        self.assertIsNone(missing)
        self.assertEqual(len(target["matched_configs"]), 2)
        self.assertEqual(len(target["missing_configs"]), 1)

    def test_platform_and_cpu_map(self):
        campaign, _, _, _, _ = fixture()

        platform = {
            "cpu_model": "synthetic",
            "isa_flags": ["avx2"],
            "sockets": "1",
            "cores": "8",
            "threads_per_core": "2",
            "numa_nodes": "1",
            "allowed_cpus": "0-15",
        }

        platform["platform_id"] = (
            capture_platform.platform_id_of(platform)
        )

        campaign["platform_id"] = platform["platform_id"]

        verify_platform(platform, campaign)

        wrong_cpu = copy.deepcopy(platform)
        wrong_cpu["allowed_cpus"] = "0-3"

        with self.assertRaisesRegex(
            ValueError, "outside the allowed"
        ):
            verify_platform(wrong_cpu, campaign)

        wrong_model = copy.deepcopy(platform)
        wrong_model["cpu_model"] = "another-cpu"

        with self.assertRaisesRegex(
            ValueError, "platform mismatch"
        ):
            verify_platform(wrong_model, campaign)


if __name__ == "__main__":
    unittest.main()
