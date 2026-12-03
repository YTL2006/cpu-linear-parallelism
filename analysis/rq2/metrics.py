"""BENCHMARK §7.1-§7.5 & C_SPEC §10: RQ2 (E2 / E2a) metrics and counterpart pairing.

Standard-library mathematical and pairing core operating on validated session/block
measurements (nanoseconds). Raw CSV parsing, block bootstrap, day clustering, and
leave-one-day-out sensitivity belong to analysis/common/ (WP-B5).
"""

from __future__ import annotations

from dataclasses import dataclass
import math
import statistics
from typing import Iterable, Mapping, Sequence

DTYPES = ("fp32", "w8a8")
E2_M_VALUES = (1, 8, 128)
E2_PARTITIONS = ("m", "n")
E2_P_VALUES = (2, 4, 8)
E2A_STRATEGIES = ("direct-none-p1", "spawn-n-p4", "pool-n-p4")
E2A_R_VALUES = (1, 16, 256)
MIN_VALID_TIMED_SAMPLES = 10
MIN_VALID_E2A_SEQUENCES = 3
THRESHOLD_LOW = 0.95
THRESHOLD_HIGH = 1.05
VALID_RECORD_STATUSES = ("valid", "invalid", "not_run")


def _finite_number(value: float, name: str) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{name} must be numeric")
    fval = float(value)
    if not math.isfinite(fval):
        raise ValueError(f"non-finite {name}")
    return fval


def _finite_positive(value: float, name: str) -> float:
    fval = _finite_number(value, name)
    if fval <= 0.0:
        raise ValueError(f"non-positive {name}")
    return fval


def _finite_non_negative(value: float, name: str) -> float:
    fval = _finite_number(value, name)
    if fval < 0.0:
        raise ValueError(f"negative {name}")
    return fval


def _validate_status(status: str, name: str) -> str:
    if status not in VALID_RECORD_STATUSES:
        raise ValueError(f"invalid {name}: {status!r}")
    return status


def median(values: Sequence[float], name: str = "latency") -> float:
    """Compute sample median over non-empty finite positive measurements."""
    if not values:
        raise ValueError(f"empty {name} sequence")
    cleaned = [_finite_positive(v, name) for v in values]
    med = float(statistics.median(cleaned))
    return _finite_positive(med, f"{name} median")


def geometric_mean(ratios: Sequence[float]) -> float:
    """BENCHMARK §7.1: GM = exp(mean(log(rho_s))) over positive finite ratios."""
    if not ratios:
        raise ValueError("empty ratios sequence")
    logs = [math.log(_finite_positive(r, "ratio")) for r in ratios]
    return _finite_positive(math.exp(math.fsum(logs) / len(logs)), "geometric_mean")


def _ratio(baseline: float, strategy: float, name: str) -> float:
    b = _finite_positive(baseline, f"{name} baseline")
    s = _finite_positive(strategy, f"{name} strategy")
    return _finite_positive(b / s, name)


def classify_ratio_interval(lower: float, upper: float) -> str:
    """BENCHMARK §7.3: classify 95% interval against the 5% engineering band."""
    lo = _finite_positive(lower, "interval lower")
    hi = _finite_positive(upper, "interval upper")
    if lo > hi:
        raise ValueError("interval lower bound exceeds upper bound")
    if lo > THRESHOLD_HIGH:
        return "gain"
    if hi < THRESHOLD_LOW:
        return "loss"
    if lo >= THRESHOLD_LOW and hi <= THRESHOLD_HIGH:
        return "equivalent"
    return "unresolved"


@dataclass(frozen=True)
class SessionConfigSample:
    """Timed samples for one configuration within one process session."""

    status: str = "valid"
    valid_timed_ns: tuple[float, ...] = ()

    def __post_init__(self) -> None:
        _validate_status(self.status, "session config status")

    def session_median(self) -> float | None:
        """Return session median if valid with >= 10 samples, else None (not_run)."""
        if self.status != "valid":
            return None
        cleaned = [_finite_positive(v, "valid_timed_ns") for v in self.valid_timed_ns]
        if len(cleaned) < MIN_VALID_TIMED_SAMPLES:
            return None
        return median(cleaned, "valid_timed_ns")


@dataclass(frozen=True)
class PairedRatioResult:
    """One paired baseline / strategy latency ratio (>1 means strategy faster)."""

    name: str
    ratio: float | None
    same_p: bool


@dataclass(frozen=True)
class E2SessionEvaluation:
    """Same-session paired E2 lifecycle evaluation for one (M, dtype, partition, P)."""

    m: int
    dtype: str
    partition: str
    p: int
    spawn_median_ns: float | None
    pool_median_ns: float | None
    direct_median_ns: float | None
    t_spawn_over_t_pool: PairedRatioResult
    t_direct_over_t_pool: PairedRatioResult
    t_direct_over_t_spawn: PairedRatioResult


def evaluate_e2_session(
    m: int,
    dtype: str,
    partition: str,
    p: int,
    spawn: SessionConfigSample,
    pool: SessionConfigSample,
    direct: SessionConfigSample | None = None,
) -> E2SessionEvaluation:
    """Evaluate same-session E2 paired ratios for one q-like cell.

    Spawn vs Pool compares equal P (`same_p=True`). Comparisons involving Direct
    use Direct1 (`P = 1`), so `same_p=False` because parallelism and lifecycle
    effects are both present (C_SPEC §10).
    """
    if m not in E2_M_VALUES:
        raise ValueError(f"E2 M must be in {E2_M_VALUES}, got {m!r}")
    if dtype not in DTYPES:
        raise ValueError(f"invalid dtype {dtype!r}")
    if partition not in E2_PARTITIONS:
        raise ValueError(f"invalid E2 partition {partition!r}")
    if m == 1 and partition == "m":
        raise ValueError("M = 1 uses N partition only; M partition is invalid")
    if p not in E2_P_VALUES:
        raise ValueError(f"E2 P must be in {E2_P_VALUES}, got {p!r}")

    spawn_med = spawn.session_median()
    pool_med = pool.session_median()
    direct_med = direct.session_median() if direct is not None else None

    spawn_pool = (
        _ratio(spawn_med, pool_med, "t_spawn/t_pool")
        if spawn_med is not None and pool_med is not None
        else None
    )
    direct_pool = (
        _ratio(direct_med, pool_med, "t_direct/t_pool")
        if direct_med is not None and pool_med is not None
        else None
    )
    direct_spawn = (
        _ratio(direct_med, spawn_med, "t_direct/t_spawn")
        if direct_med is not None and spawn_med is not None
        else None
    )

    return E2SessionEvaluation(
        m=m,
        dtype=dtype,
        partition=partition,
        p=p,
        spawn_median_ns=spawn_med,
        pool_median_ns=pool_med,
        direct_median_ns=direct_med,
        t_spawn_over_t_pool=PairedRatioResult("T_spawn/T_pool", spawn_pool, same_p=True),
        t_direct_over_t_pool=PairedRatioResult("T_direct/T_pool", direct_pool, same_p=False),
        t_direct_over_t_spawn=PairedRatioResult("T_direct/T_spawn", direct_spawn, same_p=False),
    )


@dataclass(frozen=True)
class RunIdentity:
    """Campaign, binary, and platform identity required for E2a counterpart pairing."""

    campaign_id: str
    binary_sha256: str
    platform_id: str

    def __post_init__(self) -> None:
        if not self.campaign_id or not self.binary_sha256 or not self.platform_id:
            raise ValueError("RunIdentity fields must be non-empty")


@dataclass(frozen=True)
class E2aCellSample:
    """Sequence-total observations for one E2a cell within one matched block."""

    dtype: str
    strategy: str
    r: int
    valid_sequence_ns: tuple[float, ...] = ()
    status: str = "valid"

    def __post_init__(self) -> None:
        if self.dtype not in DTYPES:
            raise ValueError(f"invalid dtype {self.dtype!r}")
        if self.strategy not in E2A_STRATEGIES:
            raise ValueError(f"invalid E2a strategy {self.strategy!r}")
        if self.r not in E2A_R_VALUES:
            raise ValueError(f"invalid E2a R {self.r!r}")
        _validate_status(self.status, "E2a cell status")

    def cell_id(self) -> str:
        return f"q-m1-{self.dtype}-{self.strategy}-seq-r{self.r}"

    def block_median(self) -> float | None:
        """Return L_{cell,b} if valid with >= 3 sequences, else None (not_run)."""
        if self.status != "valid":
            return None
        cleaned = [_finite_positive(v, "valid_sequence_ns") for v in self.valid_sequence_ns]
        if len(cleaned) < MIN_VALID_E2A_SEQUENCES:
            return None
        return median(cleaned, "valid_sequence_ns")


def expected_e2a_cell_ids() -> tuple[str, ...]:
    """Return the canonical 18 E2a config IDs matching e2a_cells_v1.tsv."""
    return tuple(
        f"q-m1-{dtype}-{strategy}-seq-r{r}"
        for dtype in DTYPES
        for strategy in E2A_STRATEGIES
        for r in E2A_R_VALUES
    )


@dataclass(frozen=True)
class E2aCellMedian:
    """Block-level summary for one E2a cell."""

    cell_id: str
    dtype: str
    strategy: str
    r: int
    l_ns: float | None
    effective_status: str


@dataclass(frozen=True)
class E2aBlockEvaluation:
    """Block-level E2a cell medians and same-block paired contrasts."""

    cell_medians: Mapping[str, E2aCellMedian]
    l_spawn_over_l_pool: Mapping[tuple[str, int], PairedRatioResult]
    l_direct_over_l_pool: Mapping[tuple[str, int], PairedRatioResult]


def evaluate_e2a_block(
    cells: Iterable[E2aCellSample],
    require_complete_grid: bool = False,
) -> E2aBlockEvaluation:
    """Compute per-cell E2a block medians and same-block paired ratios.

    Notice: L_spawn / L_pool is same-P (P = 4); L_direct / L_pool compares
    Direct1 against Pool4 (`same_p=False`). Does not extrapolate break-even R.
    """
    by_key: dict[tuple[str, str, int], E2aCellSample] = {}
    medians: dict[str, E2aCellMedian] = {}
    for cell in cells:
        key = (cell.dtype, cell.strategy, cell.r)
        if key in by_key:
            raise ValueError(f"duplicate E2a cell in block: {cell.cell_id()}")
        by_key[key] = cell
        med = cell.block_median()
        eff_status = "valid" if med is not None else "not_run"
        medians[cell.cell_id()] = E2aCellMedian(
            cell_id=cell.cell_id(),
            dtype=cell.dtype,
            strategy=cell.strategy,
            r=cell.r,
            l_ns=med,
            effective_status=eff_status,
        )

    if require_complete_grid:
        expected_keys = {
            (d, s, r) for d in DTYPES for s in E2A_STRATEGIES for r in E2A_R_VALUES
        }
        missing = sorted(expected_keys - set(by_key))
        if missing:
            raise ValueError(f"incomplete E2a block grid: missing={missing}")

    spawn_pool: dict[tuple[str, int], PairedRatioResult] = {}
    direct_pool: dict[tuple[str, int], PairedRatioResult] = {}
    for dtype in DTYPES:
        for r in E2A_R_VALUES:
            pool_cell = by_key.get((dtype, "pool-n-p4", r))
            spawn_cell = by_key.get((dtype, "spawn-n-p4", r))
            direct_cell = by_key.get((dtype, "direct-none-p1", r))

            if pool_cell is None and spawn_cell is None and direct_cell is None:
                continue

            l_pool = pool_cell.block_median() if pool_cell is not None else None
            l_spawn = spawn_cell.block_median() if spawn_cell is not None else None
            l_direct = direct_cell.block_median() if direct_cell is not None else None

            if spawn_cell is not None or pool_cell is not None:
                sp_ratio = (
                    _ratio(l_spawn, l_pool, f"L_spawn/L_pool({dtype},R={r})")
                    if l_spawn is not None and l_pool is not None
                    else None
                )
                spawn_pool[(dtype, r)] = PairedRatioResult(
                    "L_spawn/L_pool", sp_ratio, same_p=True
                )

            if direct_cell is not None or pool_cell is not None:
                dp_ratio = (
                    _ratio(l_direct, l_pool, f"L_direct/L_pool({dtype},R={r})")
                    if l_direct is not None and l_pool is not None
                    else None
                )
                direct_pool[(dtype, r)] = PairedRatioResult(
                    "L_direct/L_pool", dp_ratio, same_p=False
                )

    return E2aBlockEvaluation(
        cell_medians=medians,
        l_spawn_over_l_pool=spawn_pool,
        l_direct_over_l_pool=direct_pool,
    )


def counterpart_config_id(dtype: str, strategy: str) -> str:
    """BENCHMARK §7.5: map an E2a strategy/dtype to its main-matrix counterpart ID."""
    if dtype not in DTYPES:
        raise ValueError(f"invalid dtype {dtype!r}")
    if strategy not in E2A_STRATEGIES:
        raise ValueError(f"invalid E2a strategy {strategy!r}")
    return f"q-m1-{dtype}-{strategy}-op"


@dataclass(frozen=True)
class MainMatrixCounterpart:
    """Main-matrix q-m1 counterpart session supplying S, t, F for L_hat(R)."""

    config_id: str
    identity: RunIdentity
    status: str = "valid"
    valid_timed_ns: tuple[float, ...] = ()
    setup_total_ns: float | None = None
    setup_total_valid: bool = True
    teardown_ns: float | None = None
    teardown_valid: bool = True

    def __post_init__(self) -> None:
        _validate_status(self.status, "counterpart status")


@dataclass(frozen=True)
class CounterpartEstimateResult:
    """Descriptive comparison between measured L_{cell,b} and L_hat(R) = S + R*t + F."""

    cell_id: str
    dtype: str
    strategy: str
    r: int
    measured_l_ns: float | None
    status: str  # "paired" | "missing_counterpart" | "mismatched_identity"
    reason: str | None
    l_hat_ns: float | None
    diff_ns: float | None
    ratio_measured_over_hat: float | None


def evaluate_e2a_counterpart_estimate(
    block_identity: RunIdentity,
    cell_sample: E2aCellSample,
    counterpart: MainMatrixCounterpart | None,
) -> CounterpartEstimateResult:
    """Evaluate descriptive L_hat(R) = S + R*t + F against one E2a block cell.

    Preserves `measured_l_ns` even when the counterpart is missing or mismatched.
    Marks `mismatched_identity` on build/platform/campaign mismatch and
    `missing_counterpart` when absent, invalid, not_run, <10 valid timed samples,
    or invalid setup_total/teardown rows. Never substitutes another session, P,
    or executor, and computes no confidence interval or break-even R (§7.5).
    """
    measured_l = cell_sample.block_median()
    cell_id = cell_sample.cell_id()

    if counterpart is None:
        return CounterpartEstimateResult(
            cell_id=cell_id,
            dtype=cell_sample.dtype,
            strategy=cell_sample.strategy,
            r=cell_sample.r,
            measured_l_ns=measured_l,
            status="missing_counterpart",
            reason="absent",
            l_hat_ns=None,
            diff_ns=None,
            ratio_measured_over_hat=None,
        )

    expected_cp = counterpart_config_id(cell_sample.dtype, cell_sample.strategy)
    if counterpart.config_id != expected_cp:
        raise ValueError(
            f"counterpart config mismatch for {cell_id}: "
            f"expected {expected_cp!r}, got {counterpart.config_id!r}"
        )

    if counterpart.identity != block_identity:
        return CounterpartEstimateResult(
            cell_id=cell_id,
            dtype=cell_sample.dtype,
            strategy=cell_sample.strategy,
            r=cell_sample.r,
            measured_l_ns=measured_l,
            status="mismatched_identity",
            reason="identity_mismatch",
            l_hat_ns=None,
            diff_ns=None,
            ratio_measured_over_hat=None,
        )

    missing_reason: str | None = None
    if counterpart.status != "valid":
        missing_reason = f"counterpart_status_{counterpart.status}"
    elif len(counterpart.valid_timed_ns) < MIN_VALID_TIMED_SAMPLES:
        missing_reason = "insufficient_valid_timed"
    elif not counterpart.setup_total_valid or counterpart.setup_total_ns is None:
        missing_reason = "invalid_setup_total"
    elif not counterpart.teardown_valid or counterpart.teardown_ns is None:
        missing_reason = "invalid_teardown"

    if missing_reason is not None:
        return CounterpartEstimateResult(
            cell_id=cell_id,
            dtype=cell_sample.dtype,
            strategy=cell_sample.strategy,
            r=cell_sample.r,
            measured_l_ns=measured_l,
            status="missing_counterpart",
            reason=missing_reason,
            l_hat_ns=None,
            diff_ns=None,
            ratio_measured_over_hat=None,
        )

    assert counterpart.setup_total_ns is not None
    assert counterpart.teardown_ns is not None
    s_ns = _finite_non_negative(counterpart.setup_total_ns, "setup_total_ns")
    f_ns = _finite_non_negative(counterpart.teardown_ns, "teardown_ns")
    t_ns = median(counterpart.valid_timed_ns, "counterpart valid_timed_ns")
    l_hat = _finite_positive(
        math.fsum((s_ns, float(cell_sample.r) * t_ns, f_ns)), "l_hat_ns"
    )
    diff = (
        _finite_number(measured_l - l_hat, "diff_ns")
        if measured_l is not None
        else None
    )
    ratio = (
        _ratio(measured_l, l_hat, "measured/l_hat")
        if measured_l is not None
        else None
    )

    return CounterpartEstimateResult(
        cell_id=cell_id,
        dtype=cell_sample.dtype,
        strategy=cell_sample.strategy,
        r=cell_sample.r,
        measured_l_ns=measured_l,
        status="paired",
        reason=None,
        l_hat_ns=l_hat,
        diff_ns=diff,
        ratio_measured_over_hat=ratio,
    )


@dataclass(frozen=True)
class CounterpartPairingSummary:
    """Per-cell paired and unpaired counts plus measured E2a medians."""

    cell_id: str
    total_blocks: int
    paired_count: int
    missing_counterpart_count: int
    mismatched_identity_count: int
    measured_medians_ns: tuple[float, ...]


def summarize_e2a_counterpart_pairing(
    estimates: Iterable[CounterpartEstimateResult],
) -> dict[str, CounterpartPairingSummary]:
    """Summarize paired/missing/mismatched counts per E2a cell."""
    grouped: dict[str, list[CounterpartEstimateResult]] = {}
    for est in estimates:
        grouped.setdefault(est.cell_id, []).append(est)

    summary: dict[str, CounterpartPairingSummary] = {}
    for cell_id, items in grouped.items():
        paired = sum(1 for it in items if it.status == "paired")
        missing = sum(1 for it in items if it.status == "missing_counterpart")
        mismatched = sum(1 for it in items if it.status == "mismatched_identity")
        measured = tuple(
            it.measured_l_ns for it in items if it.measured_l_ns is not None
        )
        summary[cell_id] = CounterpartPairingSummary(
            cell_id=cell_id,
            total_blocks=len(items),
            paired_count=paired,
            missing_counterpart_count=missing,
            mismatched_identity_count=mismatched,
            measured_medians_ns=measured,
        )
    return summary
