"""synthetic_fixture: hand-computable numerical examples."""
import json
import math
import unittest

from analysis.rq3.numerical import error_metrics


class TestNumerical(unittest.TestCase):
    def test_known_values(self):
        r = error_metrics([2, 2], [1, 3])
        self.assertEqual(r["count"], 2)
        self.assertEqual(r["mae"], 1)
        self.assertEqual(r["rmse"], 1)
        self.assertEqual(r["max_abs"], 1)
        self.assertAlmostEqual(r["relative_l2"], math.sqrt(2/10))
        self.assertAlmostEqual(r["cosine"], 8/math.sqrt(80))

    def test_perfect_nonzero(self):
        r = error_metrics([1,-3], [1,-3])
        for key in ("mae","rmse","max_abs","relative_l2"):
            self.assertEqual(r[key], 0)
        self.assertAlmostEqual(r["cosine"], 1)

    def test_both_zero(self):
        r = error_metrics([0,0],[0,0])
        self.assertEqual(r["relative_l2"], 0)
        self.assertEqual(r["relative_l2_status"], "defined")
        self.assertEqual(r["cosine"], 1)

    def test_zero_reference_nonzero_error(self):
        r = error_metrics([3,4],[0,0])
        self.assertIsNone(r["relative_l2"])
        self.assertEqual(r["relative_l2_status"], "zero_reference_nonzero_error")
        self.assertEqual(r["cosine"], 0)
        self.assertIsNone(json.loads(json.dumps(r, allow_nan=False))["relative_l2"])

    def test_zero_output_nonzero_reference(self):
        r = error_metrics([0,0],[3,4])
        self.assertEqual(r["relative_l2"], 1)
        self.assertEqual(r["cosine"], 0)

    def test_opposite_and_orthogonal(self):
        self.assertAlmostEqual(error_metrics([1,2],[-1,-2])["cosine"], -1)
        self.assertEqual(error_metrics([1,0],[0,1])["cosine"], 0)

    def test_large_and_small_finite(self):
        for scale in (1e200, 1e-200):
            r = error_metrics([scale,0],[0,scale])
            self.assertAlmostEqual(r["rmse"]/scale, 1)
            self.assertAlmostEqual(r["relative_l2"], math.sqrt(2))
            self.assertEqual(r["cosine"], 0)

    def test_invalid_input(self):
        for y,r in (([],[]),([1],[1,2]),([float("nan")],[1]),([1],[float("inf")]),([1e308],[-1e308])):
            with self.assertRaises(ValueError):
                error_metrics(y,r)


if __name__ == "__main__":
    unittest.main()
