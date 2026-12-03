"""BENCHMARK §7.6: metrics for already-paired session medians (ns).

The caller must validate session, campaign, build, platform, placement, dtype
and shape identity. No raw parsing, resampling or aggregation is done here.
"""
import math

DIRECT = "direct-none-p1"


def expected_strategies(m):
    if m not in (1, 8, 128):
        raise ValueError("E3 M must be 1, 8 or 128")
    partitions = ("n",) if m == 1 else ("m", "n")
    return (DIRECT,) + tuple(
        f"pool-{part}-p{p}" for part in partitions for p in (4, 8)
    )


def _finite(value, name):
    if not math.isfinite(value):
        raise ValueError(f"non-finite {name}")
    return value


def _validate_medians(m, medians):
    strategies = expected_strategies(m)
    if set(medians) != set(strategies):
        missing = sorted(set(strategies) - set(medians))
        extra = sorted(set(medians) - set(strategies))
        raise ValueError(f"incomplete E3 grid: missing={missing}, extra={extra}")
    for p in strategies:
        t = _finite(medians[p], p)
        if t <= 0:
            raise ValueError(f"non-positive latency: {p}")
    return strategies


def _ratio(a, b):
    value = _finite(a / b, "ratio")
    if value <= 0:
        raise ValueError("non-positive ratio")
    return value


def session_metrics(m, compute, operator):
    """One q-like session, one M, one dtype; complete E3 grid required."""
    strategies = _validate_medians(m, compute)
    _validate_medians(m, operator)
    c1, o1 = compute[DIRECT], operator[DIRECT]
    d = {p: operator[p] - compute[p] for p in strategies}
    # Divide before summation to avoid overflowing the sum of finite differences.
    a_hat = math.fsum(d[p] / len(strategies) for p in strategies)
    a_plus = max(0.0, a_hat)
    # Equivalent to A+ / (A+ + C1), with no overflow in the sum.
    scale = max(a_plus, c1)
    f = (a_plus / scale) / (a_plus / scale + c1 / scale)
    result = {}
    for p in strategies:
        c, o = compute[p], operator[p]
        sc, so = _ratio(c1, c), _ratio(o1, o)
        residual = _finite(d[p] - a_plus, "residual")
        # (C1 + A+) / (Cp + A+), algebraically the same as
        # 1 / (f + (1-f)/SC), without cancellation when f rounds to 1.
        denom_scale = max(c1, c, a_plus)
        predicted = _ratio(
            c1 / denom_scale + a_plus / denom_scale,
            c / denom_scale + a_plus / denom_scale,
        )
        result[p] = {
            "compute_ns": c,
            "operator_ns": o,
            "bc_ns": c1 - c,
            "bo_ns": o1 - o,
            "d_ns": d[p],
            "residual_ns": residual,
            "residual_fraction": _finite(residual / o, "residual fraction"),
            "d_minus_d1_ns": _finite(d[p] - d[DIRECT], "direct anchor"),
            "compute_speedup": sc,
            "operator_speedup": so,
            "predicted_operator_speedup": predicted,
        }
    return {
        "a_hat_ns": a_hat,
        "a_plus_ns": a_plus,
        "fixed_fraction": f,
        "strategies": result,
    }


def cross_dtype_ratios(m, fp32_compute, fp32_operator,
                       w8a8_compute, w8a8_operator):
    """Same session, same shape and strategy: FP32 / W8A8, not speedup."""
    strategies = _validate_medians(m, fp32_compute)
    for medians in (fp32_operator, w8a8_compute, w8a8_operator):
        _validate_medians(m, medians)
    return {
        p: {
            "operator_fp32_over_w8a8": _ratio(fp32_operator[p], w8a8_operator[p]),
            "compute_fp32_over_w8a8_diagnostic": _ratio(fp32_compute[p], w8a8_compute[p]),
        }
        for p in strategies
    }


def _interval(interval, name, positive=False):
    lo, hi = interval
    _finite(lo, name)
    _finite(hi, name)
    if lo > hi or (positive and lo <= 0):
        raise ValueError(f"invalid {name} interval")
    return lo, hi


def benefit_transfer(bc, bo, sc_interval, bc_interval):
    """Guard a caller-supplied paired point estimate; intervals come from B5.

    BENCHMARK §7.6: SC interval must be wholly outside [0.95, 1.05].
    A_SPEC §4.7: BC crossing/touching zero is undefined/unstable as well.
    This function does not define an aggregate estimator or bootstrap a ratio.
    """
    _finite(bc, "BC")
    _finite(bo, "BO")
    lo, hi = _interval(sc_interval, "SC", positive=True)
    bc_lo, bc_hi = _interval(bc_interval, "BC")
    reason = None
    if not (lo > 1.05 or hi < 0.95):
        reason = "compute_interval_not_outside_band"
    elif bc == 0 or bc_lo <= 0 <= bc_hi:
        reason = "compute_benefit_crosses_or_touches_zero"
    if reason is not None:
        return {"value": None, "status": "undefined/unstable", "reason": reason}
    return {"value": _finite(bo / bc, "transfer"), "status": "defined", "reason": None}
