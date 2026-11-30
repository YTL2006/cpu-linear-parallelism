"""synthetic_fixture: no benchmark or formal data."""
import unittest

from analysis.rq3.metrics import (
    DIRECT, expected_strategies, session_metrics,
    cross_dtype_ratios, benefit_transfer,
)


class TestSessionMetrics(unittest.TestCase):
    def setUp(self):
        self.c = {DIRECT: 100.0, "pool-n-p4": 40.0, "pool-n-p8": 25.0}

    def test_strategy_grid(self):
        self.assertEqual(len(expected_strategies(1)), 3)
        self.assertEqual(len(expected_strategies(8)), 5)
        self.assertEqual(expected_strategies(8), expected_strategies(128))
        with self.assertRaises(ValueError):
            expected_strategies(2)

    def test_exact_additive(self):
        o = {p: c + 40 for p, c in self.c.items()}
        result = session_metrics(1, self.c, o)
        self.assertAlmostEqual(result["a_hat_ns"], 40)
        self.assertAlmostEqual(result["a_plus_ns"], 40)
        self.assertAlmostEqual(result["fixed_fraction"], 40/140)
        for p, r in result["strategies"].items():
            self.assertAlmostEqual(r["bc_ns"], r["bo_ns"])
            self.assertAlmostEqual(r["residual_ns"], 0)
            self.assertAlmostEqual(r["d_minus_d1_ns"], 0)
            self.assertAlmostEqual(r["operator_speedup"], r["predicted_operator_speedup"])

    def test_strategy_dependent_overhead(self):
        o = {DIRECT: 140.0, "pool-n-p4": 90.0, "pool-n-p8": 95.0}
        result = session_metrics(1, self.c, o)
        self.assertAlmostEqual(result["a_hat_ns"], 160/3)
        p8 = result["strategies"]["pool-n-p8"]
        self.assertEqual(p8["bc_ns"], 75)
        self.assertEqual(p8["bo_ns"], 45)
        self.assertEqual(p8["d_ns"], 70)
        self.assertEqual(p8["d_minus_d1_ns"], 30)
        self.assertAlmostEqual(p8["residual_ns"], 70-160/3)
        self.assertAlmostEqual(p8["residual_fraction"], (70-160/3)/95)
        self.assertLess(self.c["pool-n-p8"], self.c["pool-n-p4"])
        self.assertGreater(o["pool-n-p8"], o["pool-n-p4"])
        for p in result["strategies"].values():
            self.assertAlmostEqual(p["bc_ns"]-p["bo_ns"], p["d_minus_d1_ns"])

    def test_negative_fit_not_hidden(self):
        result = session_metrics(1, self.c, {p: c-5 for p,c in self.c.items()})
        self.assertAlmostEqual(result["a_hat_ns"], -5)
        self.assertEqual(result["a_plus_ns"], 0)
        self.assertEqual(result["fixed_fraction"], 0)
        for r in result["strategies"].values():
            self.assertEqual(r["residual_ns"], -5)
            self.assertAlmostEqual(r["compute_speedup"], r["predicted_operator_speedup"])

    def test_complete_five_strategy_fit(self):
        for m in (8, 128):
            c = dict(zip(expected_strategies(m), (100, 40, 20, 50, 25)))
            o = {p: t + 12 for p,t in c.items()}
            self.assertAlmostEqual(session_metrics(m, c, o)["a_hat_ns"], 12)

    def test_incomplete_and_extra_strategies(self):
        with self.assertRaises(ValueError):
            session_metrics(8, self.c, self.c)
        with self.assertRaises(ValueError):
            session_metrics(1, self.c, {DIRECT: 100})
        with self.assertRaises(ValueError):
            session_metrics(1, self.c, dict(self.c, extra=5))

    def test_invalid_latency(self):
        for bad in (0, -1, float("nan"), float("inf")):
            for field in ("compute", "operator"):
                with self.subTest(bad=bad, field=field):
                    broken = dict(self.c)
                    broken[DIRECT] = bad
                    args = (broken, self.c) if field == "compute" else (self.c, broken)
                    with self.assertRaises(ValueError):
                        session_metrics(1, *args)

    def test_cross_dtype(self):
        fp32_o = {p: c+40 for p,c in self.c.items()}
        w8_c = {p: c/2 for p,c in self.c.items()}
        w8_o = {p: c+70 for p,c in w8_c.items()}
        r = cross_dtype_ratios(1, self.c, fp32_o, w8_c, w8_o)
        self.assertAlmostEqual(r[DIRECT]["operator_fp32_over_w8a8"], 140/120)
        self.assertEqual(r[DIRECT]["compute_fp32_over_w8a8_diagnostic"], 2)
        self.assertAlmostEqual(r["pool-n-p8"]["operator_fp32_over_w8a8"], 65/82.5)
        with self.assertRaises(ValueError):
            cross_dtype_ratios(1, self.c, fp32_o, w8_c, {DIRECT: 100})


class TestBenefitTransfer(unittest.TestCase):
    def test_stable_gain(self):
        r = benefit_transfer(75, 45, (3.8,4.2), (70,80))
        self.assertEqual(r["status"], "defined")
        self.assertAlmostEqual(r["value"], 0.6)

    def test_stable_loss(self):
        self.assertEqual(benefit_transfer(-20,-10,(0.7,0.9),(-30,-10))["value"], 0.5)

    def test_negative_transfer(self):
        self.assertEqual(benefit_transfer(20,-10,(1.2,1.5),(10,30))["value"], -0.5)

    def test_band_boundaries(self):
        for interval in ((0.9,1.1),(0.98,1.02),(1.05,1.2),(0.8,0.95),(0.95,1.05)):
            with self.subTest(interval=interval):
                r = benefit_transfer(10,5,interval,(5,15))
                self.assertEqual(r["status"], "undefined/unstable")
                self.assertIsNone(r["value"])

    def test_bc_crosses_or_touches_zero(self):
        for interval in ((-2,2),(0,2),(-2,0)):
            r = benefit_transfer(1,2,(1.1,1.2),interval)
            self.assertIsNone(r["value"])
            self.assertEqual(r["status"], "undefined/unstable")

    def test_zero_denominator(self):
        self.assertIsNone(benefit_transfer(0,10,(1.1,1.2),(1,2))["value"])

    def test_invalid_intervals(self):
        for sc, bc in (((4.2,3.8),(70,80)), ((0,1),(1,2)), ((2,3),(2,1)), ((2,float("inf")),(1,2))):
            with self.assertRaises(ValueError):
                benefit_transfer(75,45,sc,bc)


if __name__ == "__main__":
    unittest.main()
