"""NUMERICAL §4: W8A8 operator output vs original-input FP64 reference.

Inputs are flattened logical elements (padding excluded) in matching order.
These are descriptive error metrics, never E0 correctness gates.
"""
import math


def error_metrics(y, r):
    y = tuple(float(v) for v in y)
    r = tuple(float(v) for v in r)
    n = len(y)
    if n == 0 or n != len(r):
        raise ValueError("nonempty, equal-length logical arrays required")
    if not all(math.isfinite(v) for v in y + r):
        raise ValueError("non-finite output or reference")
    e = tuple(a - b for a, b in zip(y, r))
    if not all(math.isfinite(v) for v in e):
        raise ValueError("non-finite difference")
    max_abs = max(abs(v) for v in e)
    if max_abs == 0:
        mae = rmse = 0.0
    else:
        # Scale before summation/squaring to avoid intermediate overflow.
        mae = max_abs * (math.fsum(abs(v) / max_abs for v in e) / n)
        rmse = max_abs * math.sqrt(math.fsum((v / max_abs)**2 for v in e) / n)
    yn = math.hypot(*y)
    rn = math.hypot(*r)
    en = math.hypot(*e)
    if not all(math.isfinite(v) for v in (yn, rn, en)):
        raise ValueError("non-finite norm")
    rel_status = "defined"
    if rn == 0:
        if en == 0:
            relative_l2 = 0.0
        else:
            relative_l2 = None
            rel_status = "zero_reference_nonzero_error"
    else:
        relative_l2 = en / rn
        if not math.isfinite(relative_l2):
            raise ValueError("non-finite relative-L2")
    if yn == 0 and rn == 0:
        cosine = 1.0
    elif yn == 0 or rn == 0:
        cosine = 0.0
    else:
        cosine = math.fsum((a / yn) * (b / rn) for a, b in zip(y, r))
        # Clamp only floating-point roundoff at the mathematical endpoints.
        cosine = min(1.0, max(-1.0, cosine))
    return {
        "count": n,
        "mae": mae,
        "rmse": rmse,
        "max_abs": max_abs,
        "relative_l2": relative_l2,
        "relative_l2_status": rel_status,
        "cosine": cosine,
    }
