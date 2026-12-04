"""BENCHMARK §5, §6, §7.1-§7.5: end-to-end RQ2 (E2 and E2a) analysis pipeline.

Integrates analysis.common (WP-B5) with analysis.rq2.metrics (WP-C5):
  * validates raw_v1 CSVs via scripts/validate_raw.py (load_raw)
  * enforces single campaign/build/platform/placement identity within each dataset
  * lists every excluded invalid/not_run row with its exclusion rule
  * aggregates E2 same-session paired comparisons with B = 10,000 session-block bootstrap,
    5% threshold classification, day clustering, and leave-one-day-out sensitivity
  * aggregates E2a block sequence medians L_{cell,b}, same-block L_spawn/L_pool and
    L_direct/L_pool contrasts, and optional main-matrix counterpart L_hat(R) = S + R*t + F
    pairing (marking missing_counterpart and mismatched_identity without substitution or
    break-even R extrapolation).

Standard library only (D-19).
"""

from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import json
import re
import sys
from typing import Iterable, Mapping, Sequence

from analysis.common import (
    BOOTSTRAP_REPLICATES,
    AnalysisIdentity,
    ExcludedRow,
    MissingPair,
    RatioPoint,
    RatioSummary,
    check_single_identity,
    geometric_mean,
    load_manifest,
    load_raw,
    paired_points,
    session_medians,
    summarize_ratios,
)
from analysis.common.stats import paired_ratio
from analysis.rq2.metrics import (
    DTYPES,
    E2_M_VALUES,
    E2_PARTITIONS,
    E2_P_VALUES,
    E2A_R_VALUES,
    E2A_STRATEGIES,
    MIN_VALID_E2A_SEQUENCES,
    CounterpartEstimateResult,
    CounterpartPairingSummary,
    E2aCellSample,
    MainMatrixCounterpart,
    RunIdentity,
    counterpart_config_id,
    evaluate_e2a_counterpart_estimate,
    median,
    summarize_e2a_counterpart_pairing,
)

_E2A_CONFIG_RE = re.compile(
    r"^q-m1-(fp32|w8a8)-(direct-none-p1|spawn-n-p4|pool-n-p4)-seq-r(1|16|256)$"
)
_ORDINAL_RE = re.compile(r"^(?:[a-zA-Z_-]+)?(\d+)$")


def _resolve_dataset(
    raw_paths: Sequence[str] | None,
    rows: Sequence[Mapping[str, str]] | None,
    manifest_paths: Sequence[str] | None,
    manifests: Sequence[Mapping] | None,
    dataset_name: str,
) -> tuple[list[dict[str, str]], list[dict] | None, AnalysisIdentity]:
    if (raw_paths is None) == (rows is None):
        raise ValueError(f"{dataset_name}: specify exactly one of raw_paths or rows")
    if manifest_paths is not None and manifests is not None:
        raise ValueError(f"{dataset_name}: specify at most one of manifest_paths or manifests")
    loaded_rows = load_raw(raw_paths) if raw_paths is not None else [dict(r) for r in rows]  # type: ignore[arg-type]
    loaded_manifests: list[dict] | None = None
    if manifest_paths is not None:
        loaded_manifests = [load_manifest(p) for p in manifest_paths]
    elif manifests is not None:
        loaded_manifests = [dict(m) for m in manifests]
    identity = check_single_identity(loaded_rows, loaded_manifests)
    return loaded_rows, loaded_manifests, identity


def _replicate_ordinal(replicate_id: str) -> int:
    match = _ORDINAL_RE.match(replicate_id.strip())
    if match is None:
        raise ValueError(f"cannot extract replicate ordinal from {replicate_id!r}")
    return int(match.group(1))


def _row_exclusion_rule(row: Mapping[str, str], *, allow_zero_ns: bool = False) -> str | None:
    if row["status"] != "valid":
        return f"status_{row['status']}"
    if row["elapsed_ns"] == "":
        return "missing_elapsed_ns"
    ns = int(row["elapsed_ns"])
    if allow_zero_ns:
        if ns < 0:
            return "negative_elapsed_ns"
    elif ns <= 0:
        return "non_positive_elapsed_ns"
    return None


def _run_identity_from_analysis(ident: AnalysisIdentity) -> RunIdentity:
    return RunIdentity(
        campaign_id=ident.values["campaign_id"],
        binary_sha256=ident.values["binary_sha256"],
        platform_id=ident.platform_id or "<no_manifest>",
    )


# ---------------------------------------------------------------------------------------------
# E2: steady-state paired lifecycle comparison across M, dtype, partition, P
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class E2CellContrast:
    """Bootstrap summary of one E2 paired contrast (Spawn/Pool, Direct/Pool, Direct/Spawn)."""

    m: int
    dtype: str
    partition: str
    p: int
    comparison: str
    baseline_config: str
    strategy_config: str
    same_p: bool
    primary: bool
    points: tuple[RatioPoint, ...]
    geometric_mean_ratio: float | None
    summary: RatioSummary | None
    missing: tuple[MissingPair, ...]


@dataclass(frozen=True)
class E2AnalysisReport:
    """Complete RQ2 E2 report over one verified single-identity dataset."""

    identity: AnalysisIdentity
    contrasts: tuple[E2CellContrast, ...]
    excluded_rows: tuple[ExcludedRow, ...]


def run_e2_analysis(
    *,
    raw_paths: Sequence[str] | None = None,
    rows: Sequence[Mapping[str, str]] | None = None,
    manifest_paths: Sequence[str] | None = None,
    manifests: Sequence[Mapping] | None = None,
    seed: int,
    replicates: int = BOOTSTRAP_REPLICATES,
    require_complete_grid: bool = False,
) -> E2AnalysisReport:
    """Run RQ2 E2 same-session lifecycle comparisons from raw_v1 inputs."""
    loaded_rows, _, identity = _resolve_dataset(
        raw_paths, rows, manifest_paths, manifests, "E2"
    )
    meds = session_medians(loaded_rows)

    e2_configs: set[str] = set()
    contrasts: list[E2CellContrast] = []
    for m in E2_M_VALUES:
        for dtype in DTYPES:
            direct_id = f"q-m{m}-{dtype}-direct-none-p1-op"
            for partition in E2_PARTITIONS:
                if m == 1 and partition == "m":
                    continue
                for p in E2_P_VALUES:
                    spawn_id = f"q-m{m}-{dtype}-spawn-{partition}-p{p}-op"
                    pool_id = f"q-m{m}-{dtype}-pool-{partition}-p{p}-op"
                    present = any(
                        cid in (spawn_id, pool_id) for (_, cid) in meds
                    )
                    if not present:
                        if require_complete_grid:
                            raise ValueError(
                                f"incomplete E2 grid: missing configs for m={m}, dtype={dtype}, "
                                f"partition={partition}, p={p}"
                            )
                        continue

                    e2_configs.update((spawn_id, pool_id, direct_id))
                    is_primary = m == 1 and partition == "n" and p == 4
                    specs = (
                        ("T_spawn/T_pool", spawn_id, pool_id, True),
                        ("T_direct/T_pool", direct_id, pool_id, False),
                        ("T_direct/T_spawn", direct_id, spawn_id, False),
                    )
                    for label, base_id, strat_id, same_p in specs:
                        paired = paired_points(meds, base_id, strat_id)
                        gm = (
                            geometric_mean([pt.ratio for pt in paired.points])
                            if paired.points
                            else None
                        )
                        summary = (
                            summarize_ratios(
                                f"q-m{m}-{dtype}-{partition}-p{p}:{label}",
                                paired.points,
                                seed=seed,
                                replicates=replicates,
                            )
                            if len(paired.points) >= 2
                            else None
                        )
                        contrasts.append(
                            E2CellContrast(
                                m=m,
                                dtype=dtype,
                                partition=partition,
                                p=p,
                                comparison=label,
                                baseline_config=base_id,
                                strategy_config=strat_id,
                                same_p=same_p,
                                primary=is_primary,
                                points=paired.points,
                                geometric_mean_ratio=gm,
                                summary=summary,
                                missing=paired.missing,
                            )
                        )

    excluded = tuple(
        ex
        for (_, cid), sm in sorted(meds.items())
        if cid in e2_configs
        for ex in sm.excluded
    )
    return E2AnalysisReport(
        identity=identity,
        contrasts=tuple(contrasts),
        excluded_rows=excluded,
    )


# ---------------------------------------------------------------------------------------------
# E2a: sequence_total_v1 amortization & main-matrix counterpart estimation
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class E2aBlockCellRecord:
    """One E2a cell measurement within one matched process block."""

    session_id: str
    replicate_id: str
    day_id: str
    cell_id: str
    dtype: str
    strategy: str
    r: int
    n_valid_sequences: int
    l_ns: float | None
    status: str  # "valid" | "not_run"
    sample: E2aCellSample


@dataclass(frozen=True)
class E2aContrastSummary:
    """Block-level E2a paired ratio summary for one (dtype, R)."""

    dtype: str
    r: int
    comparison: str
    same_p: bool
    points: tuple[RatioPoint, ...]
    geometric_mean_ratio: float | None
    summary: RatioSummary | None
    missing: tuple[MissingPair, ...]


@dataclass(frozen=True)
class E2aBlockCounterpartMatch:
    """One (E2a block, cell) matched against its corresponding r_k counterpart."""

    session_id: str
    replicate_id: str
    day_id: str
    estimate: CounterpartEstimateResult


@dataclass(frozen=True)
class E2aAnalysisReport:
    """Complete RQ2 E2a amortization and counterpart-estimation report."""

    identity: AnalysisIdentity
    block_cells: tuple[E2aBlockCellRecord, ...]
    contrasts: tuple[E2aContrastSummary, ...]
    excluded_rows: tuple[ExcludedRow, ...]
    main_identity: AnalysisIdentity | None
    main_excluded_rows: tuple[ExcludedRow, ...]
    counterpart_matches: tuple[E2aBlockCounterpartMatch, ...]
    counterpart_summaries: Mapping[str, CounterpartPairingSummary]


def _extract_e2a_blocks(
    rows: Sequence[Mapping[str, str]],
) -> tuple[list[E2aBlockCellRecord], list[ExcludedRow]]:
    groups: dict[tuple[str, str], list[Mapping[str, str]]] = {}
    session_labels: dict[str, tuple[str, str]] = {}
    for r in rows:
        sid = r["session_id"]
        lab = (r["replicate_id"], r["day_id"])
        if session_labels.setdefault(sid, lab) != lab:
            raise ValueError(f"session {sid!r} has inconsistent replicate_id/day_id")
        match = _E2A_CONFIG_RE.match(r["config_id"])
        if match is None:
            continue
        groups.setdefault((sid, r["config_id"]), []).append(r)

    records: list[E2aBlockCellRecord] = []
    all_excluded: list[ExcludedRow] = []
    for (sid, cid), grp in sorted(groups.items()):
        match = _E2A_CONFIG_RE.match(cid)
        assert match is not None
        dtype, strategy, r_str = match.group(1), match.group(2), match.group(3)
        r_val = int(r_str)
        rep_id, day_id = session_labels[sid]

        used: list[float] = []
        seq_rows = [row for row in grp if row["sample_kind"] == "sequence"]
        for row in seq_rows:
            rule = _row_exclusion_rule(row, allow_zero_ns=False)
            if rule is None:
                used.append(float(int(row["elapsed_ns"])))
            else:
                all_excluded.append(ExcludedRow(sid, cid, row["sample_index"], rule))

        sample_status = "valid" if len(used) >= MIN_VALID_E2A_SEQUENCES else "not_run"
        cell_sample = E2aCellSample(
            dtype=dtype,
            strategy=strategy,
            r=r_val,
            valid_sequence_ns=tuple(used),
            status=sample_status,
        )
        med = cell_sample.block_median()
        records.append(
            E2aBlockCellRecord(
                session_id=sid,
                replicate_id=rep_id,
                day_id=day_id,
                cell_id=cid,
                dtype=dtype,
                strategy=strategy,
                r=r_val,
                n_valid_sequences=len(used),
                l_ns=med,
                status="valid" if med is not None else "not_run",
                sample=cell_sample,
            )
        )
    return records, all_excluded


def _extract_main_counterparts(
    main_rows: Sequence[Mapping[str, str]],
    main_run_identity: RunIdentity,
) -> tuple[dict[tuple[int, str], MainMatrixCounterpart], list[ExcludedRow]]:
    groups: dict[tuple[str, str], list[Mapping[str, str]]] = {}
    rep_by_session: dict[str, str] = {}
    for r in main_rows:
        sid = r["session_id"]
        rep = r["replicate_id"]
        if rep_by_session.setdefault(sid, rep) != rep:
            raise ValueError(f"main session {sid!r} has inconsistent replicate_id")
        groups.setdefault((sid, r["config_id"]), []).append(r)

    target_configs = {
        counterpart_config_id(dtype, strategy)
        for dtype in DTYPES
        for strategy in E2A_STRATEGIES
    }

    out: dict[tuple[int, str], MainMatrixCounterpart] = {}
    excluded: list[ExcludedRow] = []
    for (sid, cid), grp in sorted(groups.items()):
        if cid not in target_configs:
            continue
        rep_k = _replicate_ordinal(rep_by_session[sid])

        timed_used: list[float] = []
        setup_rows: list[Mapping[str, str]] = []
        teardown_rows: list[Mapping[str, str]] = []
        for row in grp:
            kind = row["sample_kind"]
            if kind == "timed":
                rule = _row_exclusion_rule(row, allow_zero_ns=False)
                if rule is None:
                    timed_used.append(float(int(row["elapsed_ns"])))
                else:
                    excluded.append(ExcludedRow(sid, cid, row["sample_index"], rule))
            elif kind == "setup_total":
                setup_rows.append(row)
            elif kind == "teardown":
                teardown_rows.append(row)

        setup_ns: float | None = None
        setup_valid = False
        if len(setup_rows) == 1:
            rule = _row_exclusion_rule(setup_rows[0], allow_zero_ns=True)
            if rule is None:
                setup_ns = float(int(setup_rows[0]["elapsed_ns"]))
                setup_valid = True
            else:
                excluded.append(
                    ExcludedRow(sid, cid, setup_rows[0]["sample_index"], f"setup_total_{rule}")
                )

        td_ns: float | None = None
        td_valid = False
        if len(teardown_rows) == 1:
            rule = _row_exclusion_rule(teardown_rows[0], allow_zero_ns=True)
            if rule is None:
                td_ns = float(int(teardown_rows[0]["elapsed_ns"]))
                td_valid = True
            else:
                excluded.append(
                    ExcludedRow(sid, cid, teardown_rows[0]["sample_index"], f"teardown_{rule}")
                )

        statuses = {row["status"] for row in grp}
        if statuses == {"not_run"}:
            cp_status = "not_run"
        elif "valid" in statuses:
            cp_status = "valid"
        else:
            cp_status = "invalid"

        key = (rep_k, cid)
        if key in out:
            raise ValueError(f"duplicate counterpart for replicate ordinal {rep_k} config {cid}")
        out[key] = MainMatrixCounterpart(
            config_id=cid,
            identity=main_run_identity,
            status=cp_status,
            valid_timed_ns=tuple(timed_used),
            setup_total_ns=setup_ns,
            setup_total_valid=setup_valid,
            teardown_ns=td_ns,
            teardown_valid=td_valid,
        )
    return out, excluded


def run_e2a_analysis(
    *,
    e2a_raw_paths: Sequence[str] | None = None,
    e2a_rows: Sequence[Mapping[str, str]] | None = None,
    e2a_manifest_paths: Sequence[str] | None = None,
    e2a_manifests: Sequence[Mapping] | None = None,
    main_raw_paths: Sequence[str] | None = None,
    main_rows: Sequence[Mapping[str, str]] | None = None,
    main_manifest_paths: Sequence[str] | None = None,
    main_manifests: Sequence[Mapping] | None = None,
    seed: int,
    replicates: int = BOOTSTRAP_REPLICATES,
) -> E2aAnalysisReport:
    """Run RQ2 E2a block amortization and optional main-matrix counterpart analysis."""
    loaded_e2a, _, e2a_identity = _resolve_dataset(
        e2a_raw_paths, e2a_rows, e2a_manifest_paths, e2a_manifests, "E2a"
    )
    block_records, e2a_excluded = _extract_e2a_blocks(loaded_e2a)

    by_session_cell: dict[tuple[str, str, str, int], E2aBlockCellRecord] = {}
    session_meta: dict[str, tuple[str, str]] = {}
    for rec in block_records:
        by_session_cell[(rec.session_id, rec.dtype, rec.strategy, rec.r)] = rec
        session_meta[rec.session_id] = (rec.replicate_id, rec.day_id)

    contrasts: list[E2aContrastSummary] = []
    for dtype in DTYPES:
        for r_val in E2A_R_VALUES:
            for label, base_strat, same_p in (
                ("L_spawn/L_pool", "spawn-n-p4", True),
                ("L_direct/L_pool", "direct-none-p1", False),
            ):
                points: list[RatioPoint] = []
                missing: list[MissingPair] = []
                for sid in sorted(session_meta):
                    rep_id, day_id = session_meta[sid]
                    b = by_session_cell.get((sid, dtype, base_strat, r_val))
                    s = by_session_cell.get((sid, dtype, "pool-n-p4", r_val))
                    if b is None and s is None:
                        continue
                    if b is None or s is None:
                        missing.append(
                            MissingPair(sid, "baseline_absent" if b is None else "strategy_absent")
                        )
                        continue
                    if b.l_ns is None or s.l_ns is None:
                        missing.append(
                            MissingPair(sid, "baseline_not_run" if b.l_ns is None else "strategy_not_run")
                        )
                        continue
                    points.append(
                        RatioPoint(
                            session_id=sid,
                            replicate_id=rep_id,
                            day_id=day_id,
                            ratio=paired_ratio(b.l_ns, s.l_ns),
                        )
                    )
                if not points and not missing:
                    continue
                gm = geometric_mean([pt.ratio for pt in points]) if points else None
                summary = (
                    summarize_ratios(
                        f"e2a-{dtype}-r{r_val}:{label}",
                        points,
                        seed=seed,
                        replicates=replicates,
                    )
                    if len(points) >= 2
                    else None
                )
                contrasts.append(
                    E2aContrastSummary(
                        dtype=dtype,
                        r=r_val,
                        comparison=label,
                        same_p=same_p,
                        points=tuple(points),
                        geometric_mean_ratio=gm,
                        summary=summary,
                        missing=tuple(missing),
                    )
                )

    main_identity: AnalysisIdentity | None = None
    main_excluded: list[ExcludedRow] = []
    matches: list[E2aBlockCounterpartMatch] = []
    if main_raw_paths is not None or main_rows is not None:
        loaded_main, _, main_identity = _resolve_dataset(
            main_raw_paths, main_rows, main_manifest_paths, main_manifests, "MainMatrix"
        )
        e2a_run_id = _run_identity_from_analysis(e2a_identity)
        main_run_id = _run_identity_from_analysis(main_identity)
        cp_map, main_excluded = _extract_main_counterparts(loaded_main, main_run_id)
        for rec in block_records:
            rep_k = _replicate_ordinal(rec.replicate_id)
            cp = cp_map.get((rep_k, counterpart_config_id(rec.dtype, rec.strategy)))
            est = evaluate_e2a_counterpart_estimate(e2a_run_id, rec.sample, cp)
            matches.append(
                E2aBlockCounterpartMatch(
                    session_id=rec.session_id,
                    replicate_id=rec.replicate_id,
                    day_id=rec.day_id,
                    estimate=est,
                )
            )

    cp_summary = summarize_e2a_counterpart_pairing(m.estimate for m in matches)
    return E2aAnalysisReport(
        identity=e2a_identity,
        block_cells=tuple(block_records),
        contrasts=tuple(contrasts),
        excluded_rows=tuple(e2a_excluded),
        main_identity=main_identity,
        main_excluded_rows=tuple(main_excluded),
        counterpart_matches=tuple(matches),
        counterpart_summaries=cp_summary,
    )


# ---------------------------------------------------------------------------------------------
# Serialization, Markdown reporting, and CLI
# ---------------------------------------------------------------------------------------------


def _serialize_summary(summary: RatioSummary | None) -> dict | None:
    if summary is None:
        return None
    return asdict(summary)


def report_to_dict(
    e2_report: E2AnalysisReport | None = None,
    e2a_report: E2aAnalysisReport | None = None,
) -> dict:
    """Convert E2 / E2a report objects to a JSON-serializable dict."""
    out: dict = {}
    if e2_report is not None:
        out["e2"] = {
            "identity": asdict(e2_report.identity),
            "excluded_rows": [asdict(r) for r in e2_report.excluded_rows],
            "contrasts": [
                {
                    "m": c.m,
                    "dtype": c.dtype,
                    "partition": c.partition,
                    "p": c.p,
                    "comparison": c.comparison,
                    "baseline_config": c.baseline_config,
                    "strategy_config": c.strategy_config,
                    "same_p": c.same_p,
                    "primary": c.primary,
                    "points": [asdict(p) for p in c.points],
                    "geometric_mean_ratio": c.geometric_mean_ratio,
                    "summary": _serialize_summary(c.summary),
                    "missing": [asdict(m) for m in c.missing],
                }
                for c in e2_report.contrasts
            ],
        }
    if e2a_report is not None:
        out["e2a"] = {
            "identity": asdict(e2a_report.identity),
            "excluded_rows": [asdict(r) for r in e2a_report.excluded_rows],
            "block_cells": [
                {
                    "session_id": b.session_id,
                    "replicate_id": b.replicate_id,
                    "day_id": b.day_id,
                    "cell_id": b.cell_id,
                    "dtype": b.dtype,
                    "strategy": b.strategy,
                    "r": b.r,
                    "n_valid_sequences": b.n_valid_sequences,
                    "l_ns": b.l_ns,
                    "status": b.status,
                }
                for b in e2a_report.block_cells
            ],
            "contrasts": [
                {
                    "dtype": c.dtype,
                    "r": c.r,
                    "comparison": c.comparison,
                    "same_p": c.same_p,
                    "points": [asdict(p) for p in c.points],
                    "geometric_mean_ratio": c.geometric_mean_ratio,
                    "summary": _serialize_summary(c.summary),
                    "missing": [asdict(m) for m in c.missing],
                }
                for c in e2a_report.contrasts
            ],
            "main_identity": (
                asdict(e2a_report.main_identity) if e2a_report.main_identity is not None else None
            ),
            "main_excluded_rows": [asdict(r) for r in e2a_report.main_excluded_rows],
            "counterpart_matches": [
                {
                    "session_id": m.session_id,
                    "replicate_id": m.replicate_id,
                    "day_id": m.day_id,
                    **asdict(m.estimate),
                }
                for m in e2a_report.counterpart_matches
            ],
            "counterpart_summaries": {
                k: asdict(v) for k, v in sorted(e2a_report.counterpart_summaries.items())
            },
        }
    return out


def format_markdown_report(
    e2_report: E2AnalysisReport | None = None,
    e2a_report: E2aAnalysisReport | None = None,
) -> str:
    """Format E2 / E2a summaries as Markdown tables (C_SPEC §10 & BENCHMARK §7)."""
    lines: list[str] = ["# RQ2 Analysis Summary"]
    if e2_report is not None:
        lines.extend(
            [
                "",
                "## E2 Same-Session Lifecycle Contrasts",
                "",
                "| Cell | Contrast | Same P | Primary | GM | 95% CI | Class | Missing |",
                "|---|---|---:|---:|---:|---|---|---:|",
            ]
        )
        for c in e2_report.contrasts:
            cell = f"q-m{c.m}-{c.dtype}-{c.partition}-p{c.p}"
            if c.summary is not None:
                gm_s = f"{c.summary.geometric_mean:.4f}"
                ci_s = f"[{c.summary.interval.lower:.4f}, {c.summary.interval.upper:.4f}]"
                cls_s = c.summary.classification
            elif c.geometric_mean_ratio is not None:
                gm_s = f"{c.geometric_mean_ratio:.4f}"
                ci_s = "-"
                cls_s = "insufficient_sessions"
            else:
                gm_s, ci_s, cls_s = "-", "-", "not_run"
            lines.append(
                f"| {cell} | {c.comparison} | {c.same_p} | {c.primary} | {gm_s} | {ci_s} | {cls_s} | {len(c.missing)} |"
            )
        lines.append(f"\nExcluded E2 timed rows: {len(e2_report.excluded_rows)}")

    if e2a_report is not None:
        lines.extend(
            [
                "",
                "## E2a Finite-Call Amortization Contrasts",
                "",
                "Note: Direct1 comparisons (`same_p=False`) mix parallelism and lifecycle costs; no break-even R is extrapolated (C-08).",
                "",
                "| dtype | R | Contrast | Same P | GM | 95% CI | Class | Missing |",
                "|---|---:|---|---:|---:|---|---|---:|",
            ]
        )
        for c in e2a_report.contrasts:
            if c.summary is not None:
                gm_s = f"{c.summary.geometric_mean:.4f}"
                ci_s = f"[{c.summary.interval.lower:.4f}, {c.summary.interval.upper:.4f}]"
                cls_s = c.summary.classification
            elif c.geometric_mean_ratio is not None:
                gm_s = f"{c.geometric_mean_ratio:.4f}"
                ci_s = "-"
                cls_s = "insufficient_sessions"
            else:
                gm_s, ci_s, cls_s = "-", "-", "not_run"
            lines.append(
                f"| {c.dtype} | {c.r} | {c.comparison} | {c.same_p} | {gm_s} | {ci_s} | {cls_s} | {len(c.missing)} |"
            )
        if e2a_report.counterpart_summaries:
            lines.extend(
                [
                    "",
                    "### E2a Counterpart Estimate Pairing",
                    "",
                    "| E2a Cell | Paired | Missing Counterpart | Mismatched Identity | Measured Block Medians (ns) |",
                    "|---|---:|---:|---:|---|",
                ]
            )
            for cell_id, sm in sorted(e2a_report.counterpart_summaries.items()):
                meds_str = ", ".join(f"{v:.1f}" for v in sm.measured_medians_ns) or "-"
                lines.append(
                    f"| {cell_id} | {sm.paired_count} | {sm.missing_counterpart_count} | "
                    f"{sm.mismatched_identity_count} | {meds_str} |"
                )
        lines.append(f"\nExcluded E2a sequence rows: {len(e2a_report.excluded_rows)}")

    return "\n".join(lines) + "\n"


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Run RQ2 E2/E2a analysis over raw_v1 CSVs.")
    ap.add_argument("--e2-raw", nargs="*", default=None, help="E2 / main-matrix raw_v1 CSV files")
    ap.add_argument("--e2-manifests", nargs="*", default=None, help="E2 manifest JSON files")
    ap.add_argument("--e2a-raw", nargs="*", default=None, help="E2a sequence raw_v1 CSV files")
    ap.add_argument("--e2a-manifests", nargs="*", default=None, help="E2a manifest JSON files")
    ap.add_argument("--main-raw", nargs="*", default=None, help="Main-matrix counterpart CSVs (defaults to --e2-raw if omitted)")
    ap.add_argument("--main-manifests", nargs="*", default=None, help="Main-matrix manifest JSON files")
    ap.add_argument("--seed", type=int, required=True, help="Bootstrap PRNG seed")
    ap.add_argument("--replicates", type=int, default=BOOTSTRAP_REPLICATES)
    ap.add_argument("--json-out", default=None, help="Optional JSON output path")
    ap.add_argument("--md-out", default=None, help="Optional Markdown summary output path")
    args = ap.parse_args(list(argv) if argv is not None else None)

    if not args.e2_raw and not args.e2a_raw:
        ap.error("provide at least one of --e2-raw or --e2a-raw")

    e2_report = (
        run_e2_analysis(
            raw_paths=args.e2_raw,
            manifest_paths=args.e2_manifests,
            seed=args.seed,
            replicates=args.replicates,
        )
        if args.e2_raw
        else None
    )

    main_raw = args.main_raw if args.main_raw else args.e2_raw
    main_manifests = args.main_manifests if args.main_manifests is not None else args.e2_manifests
    e2a_report = (
        run_e2a_analysis(
            e2a_raw_paths=args.e2a_raw,
            e2a_manifest_paths=args.e2a_manifests,
            main_raw_paths=main_raw,
            main_manifest_paths=main_manifests,
            seed=args.seed,
            replicates=args.replicates,
        )
        if args.e2a_raw
        else None
    )

    payload = report_to_dict(e2_report, e2a_report)
    md_text = format_markdown_report(e2_report, e2a_report)

    if args.json_out:
        with open(args.json_out, "w", encoding="utf-8") as f:
            json.dump(payload, f, indent=2, sort_keys=True)
    if args.md_out:
        with open(args.md_out, "w", encoding="utf-8") as f:
            f.write(md_text)
    if not args.json_out and not args.md_out:
        sys.stdout.write(md_text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
