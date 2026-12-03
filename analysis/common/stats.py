"""BENCHMARK §7.1-§7.3: shared statistical core for RQ1 (B), RQ2 (C) and RQ3 (A).

Standard library only (D-19). Every function works on session-level values: one session
median per configuration and session, and one paired ratio per session. Calls inside one
process are never treated as independent units (§7.1, §7.7 item 2).

Ratio convention (§7.3): baseline latency / strategy latency, so > 1 means the strategy is faster.
"""

from __future__ import annotations

from dataclasses import dataclass
import math
import random
import statistics
from typing import Iterable, Sequence

MIN_VALID_TIMED_SAMPLES = 10  # §7.1 item 2: fewer -> the config-session is not_run
BOOTSTRAP_REPLICATES = 10_000  # §7.2: B = 10,000
INTERVAL_LEVEL = 0.95  # §7.2: percentile 95% interval
THRESHOLD_LOW = 0.95  # §7.3: 5% engineering band
THRESHOLD_HIGH = 1.05

GAIN = "gain"
LOSS = "loss"
EQUIVALENT = "equivalent"
UNRESOLVED = "unresolved"


# ---------------------------------------------------------------------------------------------
# Input checks
# ---------------------------------------------------------------------------------------------


def finite_number(value: float, name: str) -> float:
    """Return value as float; reject bool, non-numbers, NaN and infinities."""
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{name} must be numeric, got {value!r}")
    fval = float(value)
    if not math.isfinite(fval):
        raise ValueError(f"non-finite {name}: {value!r}")
    return fval


def finite_positive(value: float, name: str) -> float:
    fval = finite_number(value, name)
    if fval <= 0.0:
        raise ValueError(f"non-positive {name}: {value!r}")
    return fval


# ---------------------------------------------------------------------------------------------
# §7.1: session median, paired ratio, geometric mean
# ---------------------------------------------------------------------------------------------


def median(values: Sequence[float], name: str = "latency") -> float:
    """Sample median of non-empty, finite, positive values (even count: mean of the middle two)."""
    if len(values) == 0:
        raise ValueError(f"empty {name} sequence")
    cleaned = [finite_positive(v, name) for v in values]
    return float(statistics.median(cleaned))


def session_median(valid_timed_ns: Sequence[float]) -> float | None:
    """§7.1 item 2: median of the valid timed samples, or None (not_run) if fewer than 10."""
    if len(valid_timed_ns) < MIN_VALID_TIMED_SAMPLES:
        return None
    return median(valid_timed_ns, "valid timed sample")


def paired_ratio(baseline: float, strategy: float) -> float:
    """§7.1 item 3 / §7.3: rho_s = baseline / strategy, both from the same session."""
    b = finite_positive(baseline, "baseline latency")
    s = finite_positive(strategy, "strategy latency")
    return finite_positive(b / s, "paired ratio")


def ratio_of_ratios(numerator: float, denominator: float) -> float:
    """§7.1 item 3: cross-shape comparison (e.g. Q_up / Q_down) inside one replicate."""
    n = finite_positive(numerator, "numerator ratio")
    d = finite_positive(denominator, "denominator ratio")
    return finite_positive(n / d, "ratio of ratios")


def geometric_mean(ratios: Sequence[float]) -> float:
    """§7.1 item 4: GM = exp(mean(log rho_s)). math.fsum keeps the log sum exact-rounded."""
    if len(ratios) == 0:
        raise ValueError("empty ratio sequence")
    logs = [math.log(finite_positive(r, "ratio")) for r in ratios]
    return finite_positive(math.exp(math.fsum(logs) / len(logs)), "geometric mean")


# ---------------------------------------------------------------------------------------------
# §7.2: session-block bootstrap (percentile interval)
# ---------------------------------------------------------------------------------------------


def percentile(sorted_values: Sequence[float], q: float) -> float:
    """Linear-interpolation percentile of an ascending sequence (Hyndman-Fan type 7).

    q in [0, 1]. Position h = (n - 1) * q; result = v[floor h] + (h - floor h) * (v[ceil h] -
    v[floor h]). This matches numpy.percentile's default, so results stay comparable if the
    team later approves numpy.
    """
    n = len(sorted_values)
    if n == 0:
        raise ValueError("percentile of an empty sequence")
    if not 0.0 <= q <= 1.0:
        raise ValueError(f"percentile q must be in [0, 1], got {q!r}")
    h = (n - 1) * q
    lo = math.floor(h)
    hi = min(lo + 1, n - 1)
    frac = h - lo
    return sorted_values[lo] + frac * (sorted_values[hi] - sorted_values[lo])


@dataclass(frozen=True)
class BootstrapInterval:
    """Percentile interval of the geometric mean, from resampling sessions (blocks)."""

    lower: float
    upper: float
    level: float
    replicates: int
    seed: int
    n_sessions: int


def bootstrap_gm_interval(
    ratios: Sequence[float],
    seed: int,
    replicates: int = BOOTSTRAP_REPLICATES,
    level: float = INTERVAL_LEVEL,
) -> BootstrapInterval:
    """§7.2: session-block bootstrap of log(rho_s), percentile interval for the GM.

    Each replicate draws n session ratios with replacement (one ratio per session, so a
    session is one block) and takes the mean of their logs. The interval is exp() of the
    (1-level)/2 and (1+level)/2 percentiles of those means. The same ratios and seed always give
    the same interval (random.Random is deterministic for a given seed). Descriptive only:
    more replicates do not add evidence (§7.2 "假設").
    """
    _check_bootstrap_args(seed, replicates, level, len(ratios))
    logs = [math.log(finite_positive(r, "ratio")) for r in ratios]
    n = len(logs)
    rng = random.Random(seed)
    means = []
    for _ in range(replicates):
        draw = [logs[rng.randrange(n)] for _ in range(n)]
        means.append(math.fsum(draw) / n)
    means.sort()
    alpha = (1.0 - level) / 2.0
    return BootstrapInterval(
        lower=math.exp(percentile(means, alpha)),
        upper=math.exp(percentile(means, 1.0 - alpha)),
        level=level,
        replicates=replicates,
        seed=seed,
        n_sessions=n,
    )


def _check_bootstrap_args(seed: int, replicates: int, level: float, n: int) -> None:
    if isinstance(seed, bool) or not isinstance(seed, int):
        raise ValueError(f"bootstrap seed must be an int, got {seed!r}")
    if isinstance(replicates, bool) or not isinstance(replicates, int) or replicates < 1:
        raise ValueError(f"bootstrap replicates must be a positive int, got {replicates!r}")
    if not 0.0 < level < 1.0:
        raise ValueError(f"interval level must be in (0, 1), got {level!r}")
    if n < 2:
        raise ValueError("bootstrap needs at least 2 sessions")


def bootstrap_mean_interval(
    values: Sequence[float],
    seed: int,
    replicates: int = BOOTSTRAP_REPLICATES,
    level: float = INTERVAL_LEVEL,
) -> BootstrapInterval:
    """§7.6 rule 1: session-block bootstrap of the arithmetic mean of signed session-level
    quantities (ns), e.g. D_{p,s} = O_p - C_p, B_{C,s} = C_1 - C_p, B_{O,s} = O_1 - O_p.

    Same resampling scheme as bootstrap_gm_interval (one value per session, n draws with
    replacement, percentile interval) but no logarithm, so values may be zero or negative.
    """
    _check_bootstrap_args(seed, replicates, level, len(values))
    vals = [finite_number(v, "session value") for v in values]
    n = len(vals)
    rng = random.Random(seed)
    means = []
    for _ in range(replicates):
        draw = [vals[rng.randrange(n)] for _ in range(n)]
        means.append(math.fsum(draw) / n)
    means.sort()
    alpha = (1.0 - level) / 2.0
    return BootstrapInterval(
        lower=percentile(means, alpha),
        upper=percentile(means, 1.0 - alpha),
        level=level,
        replicates=replicates,
        seed=seed,
        n_sessions=n,
    )


# ---------------------------------------------------------------------------------------------
# §7.3: 5% engineering threshold
# ---------------------------------------------------------------------------------------------


def classify_ratio_interval(lower: float, upper: float) -> str:
    """§7.3: whole interval > 1.05 gain; < 0.95 loss; inside [0.95, 1.05] equivalent; else
    unresolved (for example [1.01, 1.13], which crosses 1.05)."""
    lo = finite_positive(lower, "interval lower")
    hi = finite_positive(upper, "interval upper")
    if lo > hi:
        raise ValueError(f"interval lower {lo} exceeds upper {hi}")
    if lo > THRESHOLD_HIGH:
        return GAIN
    if hi < THRESHOLD_LOW:
        return LOSS
    if lo >= THRESHOLD_LOW and hi <= THRESHOLD_HIGH:
        return EQUIVALENT
    return UNRESOLVED


# ---------------------------------------------------------------------------------------------
# §7.2: day clustering and leave-one-day-out
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class RatioPoint:
    """One session-level paired ratio, kept with its labels so every point can be shown."""

    session_id: str
    replicate_id: str
    day_id: str
    ratio: float

    def __post_init__(self) -> None:
        if not self.session_id or not self.replicate_id or not self.day_id:
            raise ValueError("RatioPoint labels must be non-empty")
        finite_positive(self.ratio, "ratio")


@dataclass(frozen=True)
class DayGroup:
    """All ratio points of one day and their geometric mean (§7.2 群聚)."""

    day_id: str
    ratios: tuple[float, ...]
    geometric_mean: float


@dataclass(frozen=True)
class LeaveOneDayOut:
    """GM recomputed without one day (§7.2 leave-one-day-out sensitivity row)."""

    removed_day_id: str
    n_sessions: int
    geometric_mean: float


def _check_unique_sessions(points: Sequence[RatioPoint]) -> None:
    seen = set()
    for p in points:
        if p.session_id in seen:
            raise ValueError(f"duplicate session {p.session_id!r}: one ratio per session (§7.1)")
        seen.add(p.session_id)


def group_by_day(points: Iterable[RatioPoint]) -> tuple[DayGroup, ...]:
    """Group points by day_id (sorted by day_id), each with its own GM."""
    by_day: dict[str, list[float]] = {}
    for p in points:
        by_day.setdefault(p.day_id, []).append(p.ratio)
    return tuple(
        DayGroup(day_id=d, ratios=tuple(rs), geometric_mean=geometric_mean(rs))
        for d, rs in sorted(by_day.items())
    )


def leave_one_day_out(points: Sequence[RatioPoint]) -> tuple[LeaveOneDayOut, ...]:
    """For each day, the GM of all points from the other days. Needs at least 2 days."""
    days = sorted({p.day_id for p in points})
    if len(days) < 2:
        raise ValueError("leave-one-day-out needs points from at least 2 days")
    rows = []
    for d in days:
        kept = [p.ratio for p in points if p.day_id != d]
        rows.append(
            LeaveOneDayOut(removed_day_id=d, n_sessions=len(kept), geometric_mean=geometric_mean(kept))
        )
    return tuple(rows)


# ---------------------------------------------------------------------------------------------
# One-call summary used by the RQ analyses
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class RatioSummary:
    """Everything §7.1-§7.3 asks to report for one paired comparison."""

    name: str
    points: tuple[RatioPoint, ...]
    geometric_mean: float
    interval: BootstrapInterval
    classification: str
    day_groups: tuple[DayGroup, ...]
    leave_one_day_out: tuple[LeaveOneDayOut, ...]


def summarize_ratios(
    name: str,
    points: Sequence[RatioPoint],
    seed: int,
    replicates: int = BOOTSTRAP_REPLICATES,
) -> RatioSummary:
    """GM, bootstrap interval, 5% classification, day groups and leave-one-day-out for one
    comparison. Points stay in the result so every session can be shown with the GM (§7.1).

    Formal data spans at least 3 days (§6); with a single day (e.g. a pilot debug run) the
    leave-one-day-out table is empty instead of an error.
    """
    pts = tuple(points)
    _check_unique_sessions(pts)
    ratios = [p.ratio for p in pts]
    interval = bootstrap_gm_interval(ratios, seed=seed, replicates=replicates)
    n_days = len({p.day_id for p in pts})
    return RatioSummary(
        name=name,
        points=pts,
        geometric_mean=geometric_mean(ratios),
        interval=interval,
        classification=classify_ratio_interval(interval.lower, interval.upper),
        day_groups=group_by_day(pts),
        leave_one_day_out=leave_one_day_out(pts) if n_days >= 2 else (),
    )
