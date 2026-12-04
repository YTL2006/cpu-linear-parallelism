"""RQ3 Phase 2B: session-level statistical aggregation.

BENCHMARK sections 7.1-7.3 and 7.6.
No raw samples are resampled here.
"""

import math
from dataclasses import asdict

from analysis.common.stats import (
    BOOTSTRAP_REPLICATES,
    bootstrap_gm_interval,
    bootstrap_mean_interval,
    classify_ratio_interval,
    finite_number,
    finite_positive,
    geometric_mean,
)

from analysis.rq3.metrics import (
    expected_strategies,
    benefit_transfer,
)


SHAPES = (1, 8, 128)
DTYPES = ("fp32", "w8a8")

CONTRAST_METRICS = {
    "compute_speedup": "gm",
    "operator_speedup": "gm",
    "bc_ns": "mean",
    "bo_ns": "mean",
    "d_ns": "mean",
    "d_minus_d1_ns": "mean",
}

FIT_METRICS = {
    "a_hat_ns": "mean",
    "a_plus_ns": "mean",
    "fixed_fraction": "mean",
}

FIT_STRATEGY_METRICS = {
    "residual_ns": "mean",
    "residual_fraction": "mean",
    "predicted_operator_speedup": "gm",
    "operator_speedup": "gm",
}

CROSS_DTYPE_METRICS = (
    "operator_fp32_over_w8a8",
    "compute_fp32_over_w8a8_diagnostic",
)


def arithmetic_mean(values):
    if not values:
        raise ValueError("empty mean")

    values = [
        finite_number(v, "session value")
        for v in values
    ]

    return math.fsum(
        v / len(values) for v in values
    )


def estimate(values, method):
    if method == "gm":
        return geometric_mean(values)

    if method == "mean":
        return arithmetic_mean(values)

    raise ValueError(f"unknown estimator: {method}")


def make_point(session, value):
    return {
        "session_id": session["session_id"],
        "replicate_id": session["replicate_id"],
        "day_id": session["day_id"],
        "time_window_id": session.get("time_window_id"),
        "value": value,
    }


def validate_points(points, method):
    seen_sessions = set()
    seen_replicates = set()

    for point in points:
        sid = point["session_id"]
        rep = point["replicate_id"]

        if not sid or not rep or not point["day_id"]:
            raise ValueError("missing session labels")

        if sid in seen_sessions:
            raise ValueError(f"duplicate session: {sid}")

        if rep in seen_replicates:
            raise ValueError(f"duplicate replicate: {rep}")

        seen_sessions.add(sid)
        seen_replicates.add(rep)

        if method == "gm":
            finite_positive(point["value"], "ratio")
        else:
            finite_number(point["value"], "session value")


def grouped_points(points, method, include_window=False):
    groups = {}

    for point in points:
        if include_window:
            key = (
                point["day_id"],
                point["time_window_id"] or None,
            )
        else:
            key = (point["day_id"],)

        groups.setdefault(key, []).append(point)

    result = []

    for key in sorted(groups, key=lambda k: tuple(
        "" if x is None else str(x) for x in k
    )):
        members = groups[key]

        row = {
            "day_id": key[0],
            "n_sessions": len(members),
            "session_ids": [
                p["session_id"] for p in members
            ],
            "estimate": estimate(
                [p["value"] for p in members],
                method,
            ),
        }

        if include_window:
            row["time_window_id"] = key[1]

        result.append(row)

    return result


def leave_one_day_out(points, method):
    days = sorted({
        point["day_id"] for point in points
    })

    if len(days) < 2:
        return []

    result = []

    for day in days:
        kept = [
            point for point in points
            if point["day_id"] != day
        ]

        result.append({
            "removed_day_id": day,
            "n_sessions": len(kept),
            "estimate": estimate(
                [p["value"] for p in kept],
                method,
            ),
        })

    return result


def summarize(points, method, seed,
              replicates=BOOTSTRAP_REPLICATES):
    if method not in ("gm", "mean"):
        raise ValueError("invalid summary method")

    if type(seed) is not int or not 0 <= seed < 2**64:
        raise ValueError("invalid bootstrap seed")

    if type(replicates) is not int or replicates < 1:
        raise ValueError("invalid bootstrap replicate count")

    points = sorted(
        points,
        key=lambda p: (
            p["replicate_id"],
            p["session_id"],
        )
    )

    validate_points(points, method)

    n = len(points)

    result = {
        "method": method,
        "n_sessions": n,
        "points": points,
        "estimate": None,
        "interval": None,
        "classification": None,
        "status": "no_data",
        "day_groups": [],
        "day_time_window_groups": [],
        "leave_one_day_out": [],
    }

    if n == 0:
        return result

    values = [p["value"] for p in points]

    result["estimate"] = estimate(values, method)

    result["day_groups"] = grouped_points(
        points, method
    )

    result["day_time_window_groups"] = grouped_points(
        points, method, include_window=True
    )

    result["leave_one_day_out"] = leave_one_day_out(
        points, method
    )

    if n < 2:
        result["status"] = "insufficient_sessions"
        return result

    if method == "gm":
        interval = bootstrap_gm_interval(
            values,
            seed=seed,
            replicates=replicates,
        )

        result["classification"] = classify_ratio_interval(
            interval.lower,
            interval.upper,
        )

    else:
        interval = bootstrap_mean_interval(
            values,
            seed=seed,
            replicates=replicates,
        )

    result["interval"] = asdict(interval)
    result["status"] = "ok"

    return result


def summarize_metric(sessions, getter, method, seed,
                     replicates=BOOTSTRAP_REPLICATES):
    points = []
    missing = []

    for session in sessions:
        value = getter(session)

        if value is None:
            missing.append({
                "session_id": session["session_id"],
                "replicate_id": session["replicate_id"],
                "reason": "required_session_metric_missing",
            })
            continue

        points.append(make_point(session, value))

    result = summarize(
        points, method, seed, replicates
    )

    result["missing_sessions"] = missing

    return result


def contrast_value(session, dtype, strategy, metric):
    return (
        session["contrasts"]
        .get(dtype, {})
        .get(strategy, {})
        .get(metric)
    )


def fit_value(session, dtype, metric):
    fit = session["fits"].get(dtype)

    if fit is None:
        return None

    return fit.get(metric)


def fit_strategy_value(session, dtype, strategy, metric):
    fit = session["fits"].get(dtype)

    if fit is None:
        return None

    return (
        fit["strategies"]
        .get(strategy, {})
        .get(metric)
    )


def summarize_transfer(sessions, dtype, strategy,
                       seed,
                       replicates=BOOTSTRAP_REPLICATES):
    """Ratio of paired cohort means, not mean of per-session ratios."""

    matched = []
    missing = []

    for session in sessions:
        sc = contrast_value(
            session, dtype, strategy, "compute_speedup"
        )

        bc = contrast_value(
            session, dtype, strategy, "bc_ns"
        )

        bo = contrast_value(
            session, dtype, strategy, "bo_ns"
        )

        if any(v is None for v in (sc, bc, bo)):
            missing.append({
                "session_id": session["session_id"],
                "replicate_id": session["replicate_id"],
                "reason": "incomplete_transfer_pair",
            })
            continue

        matched.append((session, sc, bc, bo))

    sc_summary = summarize(
        [make_point(s, sc) for s, sc, _, _ in matched],
        "gm", seed, replicates,
    )

    bc_summary = summarize(
        [make_point(s, bc) for s, _, bc, _ in matched],
        "mean", seed, replicates,
    )

    bo_summary = summarize(
        [make_point(s, bo) for s, _, _, bo in matched],
        "mean", seed, replicates,
    )

    result = {
        "estimator": "mean_BO_over_mean_BC",
        "n_sessions": len(matched),
        "missing_sessions": missing,
        "compute_speedup": sc_summary,
        "bc_ns": bc_summary,
        "bo_ns": bo_summary,
        "value": None,
        "status": "undefined/unstable",
        "reason": "insufficient_matched_sessions",
    }

    if len(matched) < 2:
        return result

    si = sc_summary["interval"]
    bi = bc_summary["interval"]

    transfer = benefit_transfer(
        bc_summary["estimate"],
        bo_summary["estimate"],
        (si["lower"], si["upper"]),
        (bi["lower"], bi["upper"]),
    )

    result.update(transfer)

    return result


def aggregate_sessions(
    collection,
    seed,
    replicates=BOOTSTRAP_REPLICATES,
):
    """Aggregate a validated Phase 2A collection."""

    if type(seed) is not int or not 0 <= seed < 2**64:
        raise ValueError("invalid bootstrap seed")

    if type(replicates) is not int or replicates < 1:
        raise ValueError("invalid bootstrap replicate count")

    sessions = collection["sessions"]

    seen = set()
    seen_ids = set()

    for session in sessions:
        m = session["m"]

        if m not in SHAPES:
            raise ValueError(f"unexpected shape: {m}")

        key = (m, session["replicate_id"])
        sid = session["session_id"]

        if key in seen or sid in seen_ids:
            raise ValueError(
                f"duplicate session/replicate: {key}"
            )

        seen.add(key)
        seen_ids.add(sid)

    result = {
        "identity": collection["identity"],
        "bootstrap_seed": seed,
        "bootstrap_replicates": replicates,
        "interval_level": 0.95,
        "unobserved_shapes": collection.get(
            "unobserved_shapes", []
        ),
        "missing_formal_sessions": collection.get(
            "missing_formal_sessions", []
        ),
        "shapes": {},
    }

    for m in SHAPES:
        selected = [
            s for s in sessions if s["m"] == m
        ]

        selected.sort(
            key=lambda s: (
                s["replicate_id"],
                s["session_id"],
            )
        )

        shape_result = {
            "m": m,
            "n_observed_sessions": len(selected),
            "dtypes": {},
            "cross_dtype": {},
        }

        for dtype in DTYPES:
            dtype_result = {
                "fit": {},
                "strategies": {},
            }

            for metric, method in FIT_METRICS.items():
                dtype_result["fit"][metric] = (
                    summarize_metric(
                        selected,
                        lambda s: fit_value(
                            s, dtype, metric
                        ),
                        method,
                        seed,
                        replicates,
                    )
                )

            for strategy in expected_strategies(m):
                strategy_result = {
                    "contrasts": {},
                    "complete_fit_metrics": {},
                }

                for metric, method in (
                    CONTRAST_METRICS.items()
                ):
                    strategy_result["contrasts"][metric] = (
                        summarize_metric(
                            selected,
                            lambda s: contrast_value(
                                s, dtype, strategy, metric
                            ),
                            method,
                            seed,
                            replicates,
                        )
                    )

                # Predicted and observed speedup use the
                # same complete-fit cohort.
                for metric, method in (
                    FIT_STRATEGY_METRICS.items()
                ):
                    strategy_result[
                        "complete_fit_metrics"
                    ][metric] = summarize_metric(
                        selected,
                        lambda s: fit_strategy_value(
                            s, dtype, strategy, metric
                        ),
                        method,
                        seed,
                        replicates,
                    )

                strategy_result["benefit_transfer"] = (
                    summarize_transfer(
                        selected,
                        dtype,
                        strategy,
                        seed,
                        replicates,
                    )
                )

                dtype_result["strategies"][strategy] = (
                    strategy_result
                )

            shape_result["dtypes"][dtype] = dtype_result

        for strategy in expected_strategies(m):
            shape_result["cross_dtype"][strategy] = {}

            for metric in CROSS_DTYPE_METRICS:
                shape_result["cross_dtype"][
                    strategy
                ][metric] = summarize_metric(
                    selected,
                    lambda s: (
                        s["cross_dtype"]
                        .get(strategy, {})
                        .get(metric)
                    ),
                    "gm",
                    seed,
                    replicates,
                )

        result["shapes"][str(m)] = shape_result

    return result
