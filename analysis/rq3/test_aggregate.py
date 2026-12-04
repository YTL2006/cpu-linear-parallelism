import copy
import json
import unittest

from analysis.rq3.aggregate import (
    aggregate_sessions,
    make_point,
    summarize,
    summarize_transfer,
)

from analysis.rq3.metrics import (
    DIRECT,
    expected_strategies,
    session_metrics,
)


SEED = 42
B = 200


def session(m=8, rep="r1", day="d1",
            window="morning", overhead=300):
    strategies = expected_strategies(m)

    c = {
        p: 1000.0 / (i + 1)
        for i, p in enumerate(strategies)
    }

    o = {
        p: t + overhead
        for p, t in c.items()
    }

    fit = session_metrics(m, c, o)

    return {
        "m": m,
        "session_id": f"test-{rep}-q-m{m}",
        "replicate_id": rep,
        "day_id": day,
        "time_window_id": window,
        "fits": {
            "fp32": copy.deepcopy(fit),
            "w8a8": copy.deepcopy(fit),
        },
        "contrasts": {
            "fp32": copy.deepcopy(fit["strategies"]),
            "w8a8": copy.deepcopy(fit["strategies"]),
        },
        "cross_dtype": {
            p: {
                "operator_fp32_over_w8a8": 2.0,
                "compute_fp32_over_w8a8_diagnostic": 2.0,
            }
            for p in strategies
        },
    }


def collection(*sessions):
    return {
        "identity": {"campaign_id": "test"},
        "sessions": list(sessions),
        "unobserved_shapes": [
            m for m in (1, 8, 128)
            if not any(s["m"] == m for s in sessions)
        ],
        "missing_formal_sessions": [],
    }


class AggregateTests(unittest.TestCase):

    def test_signed_mean_preserves_negative_values(self):
        s1 = session(rep="r1")
        s2 = session(rep="r2")

        result = summarize(
            [
                make_point(s1, -100),
                make_point(s2, 300),
            ],
            "mean", SEED, B,
        )

        self.assertEqual(result["estimate"], 100)
        self.assertEqual(result["n_sessions"], 2)
        self.assertIsNone(result["classification"])

    def test_geometric_mean(self):
        result = summarize(
            [
                make_point(session(rep="r1"), 2),
                make_point(session(rep="r2"), 8),
            ],
            "gm", SEED, B,
        )

        self.assertAlmostEqual(result["estimate"], 4)
        self.assertEqual(result["classification"], "gain")

    def test_zero_sessions(self):
        result = summarize([], "gm", SEED, B)

        self.assertEqual(result["status"], "no_data")
        self.assertIsNone(result["estimate"])
        self.assertIsNone(result["interval"])

    def test_one_session(self):
        result = summarize(
            [make_point(session(), 2.0)],
            "gm", SEED, B,
        )

        self.assertEqual(
            result["status"], "insufficient_sessions"
        )

        self.assertEqual(result["estimate"], 2.0)
        self.assertIsNone(result["interval"])
        self.assertIsNone(result["classification"])

    def test_day_window_and_lodo(self):
        points = [
            make_point(
                session(rep="r1", day="d1",
                        window="morning"), 2
            ),
            make_point(
                session(rep="r2", day="d1",
                        window="evening"), 4
            ),
            make_point(
                session(rep="r3", day="d2",
                        window="morning"), 8
            ),
        ]

        result = summarize(
            points, "gm", SEED, B
        )

        self.assertEqual(len(result["day_groups"]), 2)

        self.assertEqual(
            len(result["day_time_window_groups"]), 3
        )

        lodo = {
            r["removed_day_id"]: r
            for r in result["leave_one_day_out"]
        }

        self.assertAlmostEqual(
            lodo["d1"]["estimate"], 8
        )

        self.assertAlmostEqual(
            lodo["d2"]["estimate"], 8 ** 0.5
        )

    def test_duplicate_sessions_rejected(self):
        p = make_point(session(), 2.0)

        with self.assertRaises(ValueError):
            summarize([p, p], "gm", SEED, B)

    def test_determinism_and_input_order(self):
        points = [
            make_point(session(rep="r1"), 1.2),
            make_point(session(rep="r2"), 2.5),
            make_point(session(rep="r3"), 0.9),
        ]

        first = summarize(
            points, "gm", SEED, B
        )

        second = summarize(
            list(reversed(points)), "gm", SEED, B
        )

        self.assertEqual(first, second)

    def test_complete_shape_grid(self):
        sessions = [
            session(m=m, rep=rep)
            for m in (1, 8, 128)
            for rep in ("r1", "r2")
        ]

        result = aggregate_sessions(
            collection(*sessions),
            SEED, B,
        )

        self.assertEqual(
            set(result["shapes"]),
            {"1", "8", "128"},
        )

        for m in (1, 8, 128):
            shape = result["shapes"][str(m)]

            for dtype in ("fp32", "w8a8"):
                strategies = shape["dtypes"][
                    dtype
                ]["strategies"]

                self.assertEqual(
                    set(strategies),
                    set(expected_strategies(m)),
                )

                self.assertEqual(
                    shape["dtypes"][dtype]["fit"][
                        "a_hat_ns"
                    ]["n_sessions"],
                    2,
                )

        json.dumps(result, allow_nan=False)

    def test_negative_a_hat_not_clipped(self):
        s1 = session(overhead=-100)
        s2 = session(rep="r2", overhead=-100)

        result = aggregate_sessions(
            collection(s1, s2), SEED, B
        )

        fit = result["shapes"]["8"][
            "dtypes"
        ]["fp32"]["fit"]

        self.assertAlmostEqual(
            fit["a_hat_ns"]["estimate"], -100
        )

        self.assertEqual(
            fit["a_plus_ns"]["estimate"], 0
        )

    def test_incomplete_fit_retains_contrasts(self):
        s1 = session(rep="r1")
        s2 = session(rep="r2")

        s2["fits"]["fp32"] = None

        result = aggregate_sessions(
            collection(s1, s2), SEED, B
        )

        dtype = result["shapes"]["8"][
            "dtypes"
        ]["fp32"]

        self.assertEqual(
            dtype["fit"]["a_hat_ns"]["n_sessions"], 1
        )

        strategy = dtype["strategies"]["pool-n-p4"]

        self.assertEqual(
            strategy["contrasts"][
                "compute_speedup"
            ]["n_sessions"],
            2,
        )

        matched = strategy["complete_fit_metrics"]

        self.assertEqual(
            matched[
                "predicted_operator_speedup"
            ]["n_sessions"],
            1,
        )

        self.assertEqual(
            matched["operator_speedup"]["n_sessions"],
            1,
        )

    def test_transfer_uses_same_cohort(self):
        p = "pool-n-p4"

        s1 = session(rep="r1")
        s2 = session(rep="r2")
        s3 = session(rep="r3")

        for s, bc, bo in (
            (s1, 1000, 800),
            (s2, 800, None),
            (s3, 600, 500),
        ):
            values = s["contrasts"]["fp32"][p]

            values["compute_speedup"] = 2.0
            values["bc_ns"] = bc

            if bo is None:
                values.pop("bo_ns", None)
            else:
                values["bo_ns"] = bo

        result = summarize_transfer(
            [s1, s2, s3],
            "fp32", p, SEED, B,
        )

        self.assertEqual(result["n_sessions"], 2)
        self.assertEqual(result["status"], "defined")
        self.assertAlmostEqual(result["value"], 0.8125)

        self.assertEqual(
            result["missing_sessions"][0]["replicate_id"],
            "r2",
        )

    def test_transfer_compute_equivalent(self):
        p = "pool-n-p4"
        sessions = [
            session(rep="r1"),
            session(rep="r2"),
        ]

        for s in sessions:
            values = s["contrasts"]["fp32"][p]

            values.update(
                compute_speedup=1.01,
                bc_ns=10,
                bo_ns=20,
            )

        result = summarize_transfer(
            sessions, "fp32", p, SEED, B
        )

        self.assertIsNone(result["value"])

        self.assertEqual(
            result["status"], "undefined/unstable"
        )

    def test_transfer_bc_crosses_zero(self):
        p = "pool-n-p4"

        s1 = session(rep="r1")
        s2 = session(rep="r2")

        for s, bc in ((s1, -10), (s2, 20)):
            s["contrasts"]["fp32"][p].update(
                compute_speedup=2,
                bc_ns=bc,
                bo_ns=30,
            )

        result = summarize_transfer(
            [s1, s2], "fp32", p, SEED, B
        )

        self.assertIsNone(result["value"])

        self.assertEqual(
            result["reason"],
            "compute_benefit_crosses_or_touches_zero",
        )

    def test_missing_shape_and_duplicate_replicate(self):
        s = session()

        result = aggregate_sessions(
            collection(s), SEED, B
        )

        self.assertEqual(
            result["shapes"]["1"][
                "n_observed_sessions"
            ],
            0,
        )

        with self.assertRaises(ValueError):
            aggregate_sessions(
                collection(s, copy.deepcopy(s)),
                SEED, B,
            )

    def test_cross_dtype_ratio(self):
        result = aggregate_sessions(
            collection(
                session(rep="r1"),
                session(rep="r2"),
            ),
            SEED, B,
        )

        ratio = result["shapes"]["8"][
            "cross_dtype"
        ][DIRECT]["operator_fp32_over_w8a8"]

        self.assertAlmostEqual(ratio["estimate"], 2)

        self.assertEqual(ratio["n_sessions"], 2)


if __name__ == "__main__":
    unittest.main()
