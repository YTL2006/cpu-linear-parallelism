"""Tests for analysis.common.stats. All inputs are synthetic_fixture values, not measurements."""

import math
import unittest

from analysis.common.stats import (
    EQUIVALENT,
    GAIN,
    LOSS,
    UNRESOLVED,
    RatioPoint,
    bootstrap_gm_interval,
    bootstrap_mean_interval,
    classify_ratio_interval,
    geometric_mean,
    group_by_day,
    leave_one_day_out,
    median,
    paired_ratio,
    percentile,
    ratio_of_ratios,
    session_median,
    summarize_ratios,
)

SPEC_RATIOS = [1.10, 1.20, 0.95, 1.05, 1.15, 1.00]  # B_SPEC §7 worked example


def points(ratios, days):
    return [
        RatioPoint(session_id=f"s{i}", replicate_id=f"r{i + 1}", day_id=d, ratio=r)
        for i, (r, d) in enumerate(zip(ratios, days))
    ]


class GeometricMeanTest(unittest.TestCase):
    def test_spec_worked_example(self):
        # B_SPEC §7: rho = 1.10, 1.20, 0.95, 1.05, 1.15, 1.00 -> GM = 1.0716
        self.assertAlmostEqual(geometric_mean(SPEC_RATIOS), 1.0716, places=4)

    def test_known_ratio_is_recovered(self):
        self.assertAlmostEqual(geometric_mean([1.2] * 6), 1.2, places=12)
        self.assertAlmostEqual(geometric_mean([2.0, 0.5]), 1.0, places=12)

    def test_rejects_bad_input(self):
        for bad in ([], [0.0], [-1.0], [math.nan], [math.inf], [True]):
            with self.assertRaises(ValueError):
                geometric_mean(bad)


class MedianAndRatioTest(unittest.TestCase):
    def test_session_median_needs_ten_valid_samples(self):
        self.assertIsNone(session_median([100.0] * 9))
        self.assertIsNone(session_median([]))
        self.assertEqual(session_median([float(v) for v in range(1, 11)]), 5.5)  # even: mean of middle two
        self.assertEqual(session_median([float(v) for v in range(1, 12)]), 6.0)

    def test_median_rejects_non_positive(self):
        with self.assertRaises(ValueError):
            median([1.0, 0.0])

    def test_paired_ratio_is_baseline_over_strategy(self):
        # > 1 means the strategy is faster (§7.3)
        self.assertEqual(paired_ratio(120.0, 100.0), 1.2)
        self.assertEqual(ratio_of_ratios(1.2, 0.8), 1.2 / 0.8)
        with self.assertRaises(ValueError):
            paired_ratio(100.0, 0.0)


class ClassificationTest(unittest.TestCase):
    def test_interval_crossing_1_05_is_unresolved(self):
        # B_SPEC §7: [1.01, 1.13] crosses 1.05 -> unresolved, not gain
        self.assertEqual(classify_ratio_interval(1.01, 1.13), UNRESOLVED)
        self.assertEqual(classify_ratio_interval(1.06, 1.12), GAIN)

    def test_all_four_classes_and_boundaries(self):
        self.assertEqual(classify_ratio_interval(0.90, 0.94), LOSS)
        self.assertEqual(classify_ratio_interval(0.95, 1.05), EQUIVALENT)  # band is inclusive
        self.assertEqual(classify_ratio_interval(0.97, 1.02), EQUIVALENT)
        self.assertEqual(classify_ratio_interval(1.05, 1.10), UNRESOLVED)  # gain needs all > 1.05
        self.assertEqual(classify_ratio_interval(0.90, 0.95), UNRESOLVED)  # loss needs all < 0.95
        self.assertEqual(classify_ratio_interval(0.80, 1.20), UNRESOLVED)

    def test_rejects_reversed_interval(self):
        with self.assertRaises(ValueError):
            classify_ratio_interval(1.2, 1.1)


class PercentileTest(unittest.TestCase):
    def test_linear_interpolation(self):
        v = [1.0, 2.0, 3.0, 4.0]
        self.assertEqual(percentile(v, 0.0), 1.0)
        self.assertEqual(percentile(v, 1.0), 4.0)
        self.assertEqual(percentile(v, 0.25), 1.75)  # h = 0.75
        self.assertEqual(percentile(v, 0.5), 2.5)
        self.assertEqual(percentile([7.0], 0.3), 7.0)
        with self.assertRaises(ValueError):
            percentile(v, 1.5)


class BootstrapTest(unittest.TestCase):
    def test_fixed_seed_is_reproducible(self):
        a = bootstrap_gm_interval(SPEC_RATIOS, seed=20261203)
        b = bootstrap_gm_interval(SPEC_RATIOS, seed=20261203)
        self.assertEqual((a.lower, a.upper), (b.lower, b.upper))
        self.assertEqual((a.replicates, a.level, a.seed, a.n_sessions), (10_000, 0.95, 20261203, 6))
        c = bootstrap_gm_interval(SPEC_RATIOS, seed=7)
        self.assertNotEqual((a.lower, a.upper), (c.lower, c.upper))

    def test_interval_brackets_gm_and_stays_in_data_range(self):
        iv = bootstrap_gm_interval(SPEC_RATIOS, seed=1)
        gm = geometric_mean(SPEC_RATIOS)
        self.assertLess(iv.lower, gm)
        self.assertGreater(iv.upper, gm)
        self.assertGreaterEqual(iv.lower, min(SPEC_RATIOS))
        self.assertLessEqual(iv.upper, max(SPEC_RATIOS))

    def test_constant_ratios_give_a_point_interval(self):
        iv = bootstrap_gm_interval([1.2] * 6, seed=3, replicates=500)
        self.assertAlmostEqual(iv.lower, 1.2, places=12)
        self.assertAlmostEqual(iv.upper, 1.2, places=12)

    def test_two_sessions_match_the_exact_distribution(self):
        # n = 2: the resampled mean is log a, (log a + log b)/2 or log b with probability
        # 1/4, 1/2, 1/4. The 2.5% and 97.5% percentiles therefore fall on log a and log b.
        iv = bootstrap_gm_interval([0.9, 1.3], seed=11)
        self.assertAlmostEqual(iv.lower, 0.9, places=12)
        self.assertAlmostEqual(iv.upper, 1.3, places=12)

    def test_data_crossing_1_05_is_unresolved_and_clear_gain_is_gain(self):
        crossing = bootstrap_gm_interval([1.00, 1.02, 1.04, 1.06, 1.08, 1.10], seed=5)
        self.assertLess(crossing.lower, 1.05)
        self.assertGreater(crossing.upper, 1.05)
        self.assertEqual(classify_ratio_interval(crossing.lower, crossing.upper), UNRESOLVED)
        gain = bootstrap_gm_interval([1.10, 1.12, 1.15, 1.18, 1.20, 1.22], seed=5)
        self.assertEqual(classify_ratio_interval(gain.lower, gain.upper), GAIN)

    def test_rejects_bad_arguments(self):
        with self.assertRaises(ValueError):
            bootstrap_gm_interval([1.1], seed=1)  # needs >= 2 sessions
        with self.assertRaises(ValueError):
            bootstrap_gm_interval(SPEC_RATIOS, seed=1.5)
        with self.assertRaises(ValueError):
            bootstrap_gm_interval(SPEC_RATIOS, seed=1, replicates=0)
        with self.assertRaises(ValueError):
            bootstrap_gm_interval(SPEC_RATIOS, seed=1, level=1.0)


class BootstrapMeanTest(unittest.TestCase):
    """§7.6 rule 1: signed session-level quantities (ns) such as B_C, B_O, D_p."""

    def test_signed_values_and_reproducibility(self):
        bc = [120.0, -30.0, 80.0, 10.0, 60.0, -5.0]  # B_C may be negative in some sessions
        a = bootstrap_mean_interval(bc, seed=9)
        self.assertEqual((a.lower, a.upper), (bootstrap_mean_interval(bc, seed=9).lower,
                                              bootstrap_mean_interval(bc, seed=9).upper))
        mean = sum(bc) / len(bc)
        self.assertLess(a.lower, mean)
        self.assertGreater(a.upper, mean)
        self.assertGreaterEqual(a.lower, min(bc))
        self.assertLessEqual(a.upper, max(bc))

    def test_two_sessions_match_the_exact_distribution(self):
        iv = bootstrap_mean_interval([-40.0, 100.0], seed=11)
        self.assertEqual((iv.lower, iv.upper), (-40.0, 100.0))

    def test_constant_and_zero_values(self):
        iv = bootstrap_mean_interval([0.0] * 6, seed=1, replicates=200)
        self.assertEqual((iv.lower, iv.upper), (0.0, 0.0))

    def test_rejects_bad_input(self):
        with self.assertRaises(ValueError):
            bootstrap_mean_interval([1.0], seed=1)
        with self.assertRaises(ValueError):
            bootstrap_mean_interval([1.0, math.nan], seed=1)


class DayClusteringTest(unittest.TestCase):
    DAYS = ["d1", "d1", "d2", "d2", "d3", "d3"]

    def test_group_by_day(self):
        groups = group_by_day(points(SPEC_RATIOS, self.DAYS))
        self.assertEqual([g.day_id for g in groups], ["d1", "d2", "d3"])
        self.assertEqual(groups[0].ratios, (1.10, 1.20))
        self.assertAlmostEqual(groups[0].geometric_mean, math.sqrt(1.10 * 1.20), places=12)

    def test_leave_one_day_out(self):
        rows = leave_one_day_out(points(SPEC_RATIOS, self.DAYS))
        self.assertEqual([r.removed_day_id for r in rows], ["d1", "d2", "d3"])
        self.assertEqual([r.n_sessions for r in rows], [4, 4, 4])
        self.assertAlmostEqual(rows[0].geometric_mean, geometric_mean([0.95, 1.05, 1.15, 1.00]), places=12)
        self.assertAlmostEqual(rows[2].geometric_mean, geometric_mean([1.10, 1.20, 0.95, 1.05]), places=12)
        with self.assertRaises(ValueError):
            leave_one_day_out(points([1.1, 1.2], ["d1", "d1"]))


class SummarizeTest(unittest.TestCase):
    def test_summary_keeps_points_and_is_reproducible(self):
        pts = points(SPEC_RATIOS, ["d1", "d1", "d2", "d2", "d3", "d3"])
        s1 = summarize_ratios("synthetic_fixture", pts, seed=42)
        s2 = summarize_ratios("synthetic_fixture", pts, seed=42)
        self.assertEqual(s1, s2)
        self.assertEqual(len(s1.points), 6)
        self.assertAlmostEqual(s1.geometric_mean, 1.0716, places=4)
        self.assertEqual(s1.classification, classify_ratio_interval(s1.interval.lower, s1.interval.upper))
        self.assertEqual(len(s1.day_groups), 3)
        self.assertEqual(len(s1.leave_one_day_out), 3)

    def test_single_day_has_empty_leave_one_day_out(self):
        s = summarize_ratios("synthetic_fixture", points([1.1, 1.2, 1.3], ["d1"] * 3), seed=1)
        self.assertEqual(s.leave_one_day_out, ())

    def test_duplicate_session_is_rejected(self):
        p = RatioPoint("s1", "r1", "d1", 1.1)
        with self.assertRaises(ValueError):
            summarize_ratios("synthetic_fixture", [p, p], seed=1)


if __name__ == "__main__":
    unittest.main()
