"""Unit tests for analysis.rq2.metrics using synthetic_fixture data."""

import math
import unittest

from analysis.rq2.metrics import (
    DTYPES,
    E2A_R_VALUES,
    E2A_STRATEGIES,
    E2aCellSample,
    MainMatrixCounterpart,
    RunIdentity,
    SessionConfigSample,
    classify_ratio_interval,
    counterpart_config_id,
    evaluate_e2_session,
    evaluate_e2a_block,
    evaluate_e2a_counterpart_estimate,
    expected_e2a_cell_ids,
    geometric_mean,
    median,
    summarize_e2a_counterpart_pairing,
)


def _timed(val: float, n: int = 10) -> tuple[float, ...]:
    return tuple(val + float(i) for i in range(n))


class TestSharedPrimitives(unittest.TestCase):
    def test_median_and_geometric_mean(self) -> None:
        self.assertAlmostEqual(median([30.0, 10.0, 20.0]), 20.0)
        self.assertAlmostEqual(geometric_mean([1.0, 4.0]), 2.0)
        with self.assertRaises(ValueError):
            median([])
        with self.assertRaises(ValueError):
            median([math.nan, 1.0])
        with self.assertRaises(ValueError):
            median([0.0, 1.0])
        with self.assertRaises(ValueError):
            median([True, 1.0])  # type: ignore[list-item]
        with self.assertRaises(ValueError):
            geometric_mean([])
        with self.assertRaises(ValueError):
            geometric_mean([-1.0, 1.0])

    def test_classify_ratio_interval(self) -> None:
        self.assertEqual(classify_ratio_interval(1.06, 1.25), "gain")
        self.assertEqual(classify_ratio_interval(0.75, 0.94), "loss")
        self.assertEqual(classify_ratio_interval(0.95, 1.05), "equivalent")
        self.assertEqual(classify_ratio_interval(0.94, 1.05), "unresolved")
        self.assertEqual(classify_ratio_interval(1.05, 1.10), "unresolved")
        with self.assertRaises(ValueError):
            classify_ratio_interval(1.10, 1.00)
        with self.assertRaises(ValueError):
            classify_ratio_interval(0.0, 1.00)


class TestE2Session(unittest.TestCase):
    def test_valid_paired_ratios_and_same_p_flags(self) -> None:
        # Median of _timed(x, 10) is x + 4.5.
        spawn = SessionConfigSample("valid", _timed(195.5, 10))   # median 200.0
        pool = SessionConfigSample("valid", _timed(95.5, 10))     # median 100.0
        direct = SessionConfigSample("valid", _timed(295.5, 10))  # median 300.0

        res = evaluate_e2_session(
            m=1, dtype="fp32", partition="n", p=4,
            spawn=spawn, pool=pool, direct=direct,
        )
        self.assertAlmostEqual(res.spawn_median_ns, 200.0)
        self.assertAlmostEqual(res.pool_median_ns, 100.0)
        self.assertAlmostEqual(res.direct_median_ns, 300.0)
        self.assertAlmostEqual(res.t_spawn_over_t_pool.ratio, 2.0)
        self.assertTrue(res.t_spawn_over_t_pool.same_p)
        self.assertAlmostEqual(res.t_direct_over_t_pool.ratio, 3.0)
        self.assertFalse(res.t_direct_over_t_pool.same_p)
        self.assertAlmostEqual(res.t_direct_over_t_spawn.ratio, 1.5)
        self.assertFalse(res.t_direct_over_t_spawn.same_p)

    def test_insufficient_or_non_valid_samples_yield_not_run(self) -> None:
        spawn = SessionConfigSample("valid", _timed(100.0, 9))  # < 10 -> not_run
        pool = SessionConfigSample("valid", _timed(50.0, 10))
        direct = SessionConfigSample("invalid", _timed(300.0, 10))

        res = evaluate_e2_session(
            m=8, dtype="w8a8", partition="m", p=4,
            spawn=spawn, pool=pool, direct=direct,
        )
        self.assertIsNone(res.spawn_median_ns)
        self.assertIsNotNone(res.pool_median_ns)
        self.assertIsNone(res.direct_median_ns)
        self.assertIsNone(res.t_spawn_over_t_pool.ratio)
        self.assertIsNone(res.t_direct_over_t_pool.ratio)
        self.assertIsNone(res.t_direct_over_t_spawn.ratio)

    def test_rejects_m1_with_m_partition_and_invalid_grid(self) -> None:
        ok = SessionConfigSample("valid", _timed(10.0, 10))
        with self.assertRaises(ValueError):
            evaluate_e2_session(m=1, dtype="fp32", partition="m", p=4, spawn=ok, pool=ok)
        with self.assertRaises(ValueError):
            evaluate_e2_session(m=16, dtype="fp32", partition="n", p=4, spawn=ok, pool=ok)
        with self.assertRaises(ValueError):
            evaluate_e2_session(m=8, dtype="fp32", partition="n", p=3, spawn=ok, pool=ok)


class TestE2aBlockAndCounterpart(unittest.TestCase):
    def setUp(self) -> None:
        self.identity = RunIdentity(
            campaign_id="synthetic_fixture_camp",
            binary_sha256="deadbeef" * 8,
            platform_id="wsl2-test-platform",
        )

    def test_expected_18_cells_and_complete_block_evaluation(self) -> None:
        ids = expected_e2a_cell_ids()
        self.assertEqual(len(ids), 18)
        self.assertEqual(len(set(ids)), 18)
        self.assertIn("q-m1-fp32-pool-n-p4-seq-r16", ids)
        self.assertIn("q-m1-w8a8-direct-none-p1-seq-r256", ids)

        cells = []
        for dtype in DTYPES:
            for strategy in E2A_STRATEGIES:
                base = {"direct-none-p1": 400.0, "spawn-n-p4": 300.0, "pool-n-p4": 150.0}[strategy]
                for r in E2A_R_VALUES:
                    val = base * r
                    cells.append(
                        E2aCellSample(
                            dtype=dtype,
                            strategy=strategy,
                            r=r,
                            valid_sequence_ns=(val - 1.0, val, val + 1.0),
                        )
                    )

        ev = evaluate_e2a_block(cells, require_complete_grid=True)
        self.assertEqual(len(ev.cell_medians), 18)
        self.assertAlmostEqual(ev.cell_medians["q-m1-fp32-pool-n-p4-seq-r16"].l_ns, 150.0 * 16)
        self.assertAlmostEqual(ev.l_spawn_over_l_pool[("fp32", 16)].ratio, 2.0)
        self.assertTrue(ev.l_spawn_over_l_pool[("fp32", 16)].same_p)
        self.assertAlmostEqual(ev.l_direct_over_l_pool[("w8a8", 256)].ratio, 400.0 / 150.0)
        self.assertFalse(ev.l_direct_over_l_pool[("w8a8", 256)].same_p)

    def test_block_median_requires_3_valid_sequences(self) -> None:
        too_few = E2aCellSample("fp32", "pool-n-p4", 1, (100.0, 200.0), status="valid")
        self.assertIsNone(too_few.block_median())
        invalid_cell = E2aCellSample("fp32", "pool-n-p4", 1, (100.0, 200.0, 300.0), status="invalid")
        self.assertIsNone(invalid_cell.block_median())

    def test_counterpart_pairing_and_all_failure_modes(self) -> None:
        self.assertEqual(counterpart_config_id("fp32", "direct-none-p1"), "q-m1-fp32-direct-none-p1-op")
        self.assertEqual(counterpart_config_id("w8a8", "pool-n-p4"), "q-m1-w8a8-pool-n-p4-op")

        cell = E2aCellSample("fp32", "pool-n-p4", 16, (1000.0, 1200.0, 1400.0))  # measured L = 1200

        # Valid paired counterpart: S=100, F=50, t=60+4.5=64.5 => L_hat = 100 + 16*64.5 + 50 = 1182.0
        good_cp = MainMatrixCounterpart(
            config_id="q-m1-fp32-pool-n-p4-op",
            identity=self.identity,
            status="valid",
            valid_timed_ns=_timed(60.0, 10),
            setup_total_ns=100.0,
            setup_total_valid=True,
            teardown_ns=50.0,
            teardown_valid=True,
        )
        paired = evaluate_e2a_counterpart_estimate(self.identity, cell, good_cp)
        self.assertEqual(paired.status, "paired")
        self.assertAlmostEqual(paired.measured_l_ns, 1200.0)
        self.assertAlmostEqual(paired.l_hat_ns, 1182.0)
        self.assertAlmostEqual(paired.diff_ns, 18.0)
        self.assertAlmostEqual(paired.ratio_measured_over_hat, 1200.0 / 1182.0)

        # 1. Absent counterpart
        absent = evaluate_e2a_counterpart_estimate(self.identity, cell, None)
        self.assertEqual(absent.status, "missing_counterpart")
        self.assertEqual(absent.reason, "absent")
        self.assertAlmostEqual(absent.measured_l_ns, 1200.0)
        self.assertIsNone(absent.l_hat_ns)

        # 2. Mismatched identity (different binary_sha256)
        other_id = RunIdentity("synthetic_fixture_camp", "cafebabe" * 8, "wsl2-test-platform")
        mismatch = evaluate_e2a_counterpart_estimate(
            self.identity,
            cell,
            MainMatrixCounterpart(
                config_id=good_cp.config_id,
                identity=other_id,
                status="valid",
                valid_timed_ns=_timed(60.0, 10),
                setup_total_ns=100.0,
                teardown_ns=50.0,
            ),
        )
        self.assertEqual(mismatch.status, "mismatched_identity")
        self.assertAlmostEqual(mismatch.measured_l_ns, 1200.0)

        # 3. Counterpart status invalid / not_run
        bad_status = evaluate_e2a_counterpart_estimate(
            self.identity,
            cell,
            MainMatrixCounterpart(
                config_id=good_cp.config_id,
                identity=self.identity,
                status="not_run",
                valid_timed_ns=_timed(60.0, 10),
                setup_total_ns=100.0,
                teardown_ns=50.0,
            ),
        )
        self.assertEqual(bad_status.status, "missing_counterpart")
        self.assertEqual(bad_status.reason, "counterpart_status_not_run")

        # 4. Fewer than 10 valid timed samples
        too_few = evaluate_e2a_counterpart_estimate(
            self.identity,
            cell,
            MainMatrixCounterpart(
                config_id=good_cp.config_id,
                identity=self.identity,
                status="valid",
                valid_timed_ns=_timed(60.0, 9),
                setup_total_ns=100.0,
                teardown_ns=50.0,
            ),
        )
        self.assertEqual(too_few.status, "missing_counterpart")
        self.assertEqual(too_few.reason, "insufficient_valid_timed")

        # 5. Invalid setup_total or teardown
        bad_setup = evaluate_e2a_counterpart_estimate(
            self.identity,
            cell,
            MainMatrixCounterpart(
                config_id=good_cp.config_id,
                identity=self.identity,
                status="valid",
                valid_timed_ns=_timed(60.0, 10),
                setup_total_ns=100.0,
                setup_total_valid=False,
                teardown_ns=50.0,
                teardown_valid=True,
            ),
        )
        self.assertEqual(bad_setup.status, "missing_counterpart")
        self.assertEqual(bad_setup.reason, "invalid_setup_total")

        bad_teardown = evaluate_e2a_counterpart_estimate(
            self.identity,
            cell,
            MainMatrixCounterpart(
                config_id=good_cp.config_id,
                identity=self.identity,
                status="valid",
                valid_timed_ns=_timed(60.0, 10),
                setup_total_ns=100.0,
                setup_total_valid=True,
                teardown_ns=None,
                teardown_valid=False,
            ),
        )
        self.assertEqual(bad_teardown.status, "missing_counterpart")
        self.assertEqual(bad_teardown.reason, "invalid_teardown")

        # 6. Wrong P / executor substitution must raise ValueError
        wrong_executor = MainMatrixCounterpart(
            config_id="q-m1-fp32-pool-n-p8-op",
            identity=self.identity,
            status="valid",
            valid_timed_ns=_timed(60.0, 10),
            setup_total_ns=100.0,
            teardown_ns=50.0,
        )
        with self.assertRaises(ValueError):
            evaluate_e2a_counterpart_estimate(self.identity, cell, wrong_executor)

        # Summary preserves measured L_{cell,b} and tracks exact counts
        summary = summarize_e2a_counterpart_pairing(
            [paired, absent, mismatch, bad_setup]
        )
        cell_sum = summary[cell.cell_id()]
        self.assertEqual(cell_sum.total_blocks, 4)
        self.assertEqual(cell_sum.paired_count, 1)
        self.assertEqual(cell_sum.missing_counterpart_count, 2)
        self.assertEqual(cell_sum.mismatched_identity_count, 1)
        self.assertEqual(len(cell_sum.measured_medians_ns), 4)


if __name__ == "__main__":
    unittest.main()
