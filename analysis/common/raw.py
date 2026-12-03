"""BENCHMARK §5, §6, §7.1, §7.7: read and validate raw_v1 / manifest_v1, then build session-level
values (session medians and paired ratio points) for the statistics in stats.py.

Standard library only (D-19). Raw CSV validation reuses scripts/validate_raw.py (owner A), so
the column list and enum sets exist in exactly one place.

Rules enforced here:
  * Invalid and not_run rows are never dropped silently: every excluded timed row is listed with
    the rule that excluded it (§5.5 item 2). Slow valid samples are always kept (§5.5 item 3).
  * A config-session with fewer than 10 valid timed samples is not_run (§7.1 item 2).
  * One analysis never mixes campaigns, builds, binaries, CPU maps, platforms or placement
    policies (§7.7 item 3); check_single_identity raises instead.
"""

from __future__ import annotations

from dataclasses import dataclass
import csv
import importlib.util
import json
import os
from typing import Iterable, Mapping, Sequence

from analysis.common.stats import (
    MIN_VALID_TIMED_SAMPLES,
    RatioPoint,
    paired_ratio,
    ratio_of_ratios,
    session_median,
)

_REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))
_VALIDATE_RAW_PATH = os.path.join(_REPO_ROOT, "scripts", "validate_raw.py")

MANIFEST_SCHEMA = "manifest_v1"
RAW_SCHEMA = "raw_v1"

# Row columns that must hold exactly one value across one analysis (§7.7 item 3, §6 平台).
IDENTITY_COLUMNS = (
    "campaign_id",
    "mode",
    "matrix_version",
    "source_rev",
    "build_variant_id",
    "binary_sha256",
    "cpu_map_id",
)


class RawValidationError(ValueError):
    """scripts/validate_raw.py rejected the input; .errors holds its messages."""

    def __init__(self, errors: Sequence[str]) -> None:
        self.errors = tuple(errors)
        shown = "; ".join(self.errors[:5])
        more = f" (+{len(self.errors) - 5} more)" if len(self.errors) > 5 else ""
        super().__init__(f"raw_v1 validation failed: {shown}{more}")


def _load_validator():
    spec = importlib.util.spec_from_file_location("cpulp_validate_raw", _VALIDATE_RAW_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load {_VALIDATE_RAW_PATH}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# ---------------------------------------------------------------------------------------------
# Loading
# ---------------------------------------------------------------------------------------------


def load_raw(paths: Sequence[str]) -> list[dict[str, str]]:
    """Validate raw_v1 CSV files with scripts/validate_raw.py, then return every row as a dict.

    Raises RawValidationError if the validator reports any error (§5.5 item 1). All rows are
    returned, including invalid and not_run ones; session_medians decides what to exclude.
    """
    if len(paths) == 0:
        raise ValueError("no raw CSV files given")
    validator = _load_validator()
    errors, _summary = validator.validate(list(paths))
    if errors:
        raise RawValidationError(errors)
    rows: list[dict[str, str]] = []
    for path in paths:
        with open(path, newline="", encoding="utf-8") as f:
            rows.extend(dict(r) for r in csv.DictReader(f))
    return rows


def load_manifest(path: str) -> dict:
    """Read one manifest_v1 JSON (§5.3) and check the fields this analysis relies on."""
    with open(path, encoding="utf-8") as f:
        manifest = json.load(f)
    if not isinstance(manifest, dict):
        raise ValueError(f"{path}: manifest is not a JSON object")
    if manifest.get("schema_version") != MANIFEST_SCHEMA:
        raise ValueError(f"{path}: schema_version {manifest.get('schema_version')!r}")
    for key in ("session_id", "campaign_id", "mode", "build", "platform", "placement"):
        if key not in manifest:
            raise ValueError(f"{path}: manifest missing {key!r}")
    for section, key in (("platform", "platform_id"), ("placement", "cpu_map_id"),
                         ("placement", "policy"), ("build", "binary_sha256")):
        if not isinstance(manifest[section], dict) or key not in manifest[section]:
            raise ValueError(f"{path}: manifest missing {section}.{key}")
    return manifest


# ---------------------------------------------------------------------------------------------
# §7.7 item 3: never mix CPU, node, build or placement policy
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class AnalysisIdentity:
    """The single campaign / build / platform identity that one analysis covers."""

    values: Mapping[str, str]
    platform_id: str | None
    placement_policy: str | None


def check_single_identity(
    rows: Sequence[Mapping[str, str]],
    manifests: Sequence[Mapping] | None = None,
) -> AnalysisIdentity:
    """Raise ValueError if the rows (and manifests, when given) mix identities.

    With manifests: every session_id in the rows needs a manifest, and all manifests must agree
    on platform.platform_id, placement.policy, placement.cpu_map_id and build.binary_sha256,
    and match the rows.
    """
    if len(rows) == 0:
        raise ValueError("no rows")
    values: dict[str, str] = {}
    for col in IDENTITY_COLUMNS:
        seen = sorted({r[col] for r in rows})
        if len(seen) != 1:
            raise ValueError(f"mixed {col} in one analysis (§7.7 item 3): {seen}")
        values[col] = seen[0]

    platform_id = policy = None
    if manifests is not None:
        by_session = {}
        for m in manifests:
            sid = m["session_id"]
            if sid in by_session:
                raise ValueError(f"two manifests for session {sid!r}")
            by_session[sid] = m
        missing = sorted({r["session_id"] for r in rows} - set(by_session))
        if missing:
            raise ValueError(f"sessions without a manifest: {missing}")
        used = [by_session[s] for s in sorted({r["session_id"] for r in rows})]
        for label, get in (
            ("platform_id", lambda m: m["platform"]["platform_id"]),
            ("placement policy", lambda m: m["placement"]["policy"]),
            ("manifest cpu_map_id", lambda m: m["placement"]["cpu_map_id"]),
            ("manifest binary_sha256", lambda m: m["build"]["binary_sha256"]),
        ):
            seen = sorted({str(get(m)) for m in used})
            if len(seen) != 1:
                raise ValueError(f"mixed {label} in one analysis (§7.7 item 3): {seen}")
        first = used[0]
        if first["placement"]["cpu_map_id"] != values["cpu_map_id"]:
            raise ValueError("manifest cpu_map_id differs from the raw rows")
        if first["build"]["binary_sha256"] != values["binary_sha256"]:
            raise ValueError("manifest binary_sha256 differs from the raw rows")
        platform_id = str(first["platform"]["platform_id"])
        policy = str(first["placement"]["policy"])
    return AnalysisIdentity(values=values, platform_id=platform_id, placement_policy=policy)


# ---------------------------------------------------------------------------------------------
# §7.1 item 2: session medians
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class ExcludedRow:
    """A timed row left out of a session median, and the rule that left it out (§5.5 item 2)."""

    session_id: str
    config_id: str
    sample_index: str
    rule: str


@dataclass(frozen=True)
class SessionMedian:
    """m_{c,s}: median of the valid timed samples of config c in session s, or not_run."""

    session_id: str
    replicate_id: str
    day_id: str
    config_id: str
    n_valid_timed: int
    median_ns: float | None
    status: str  # "valid" | "not_run"
    excluded: tuple[ExcludedRow, ...]


def _exclusion_rule(row: Mapping[str, str]) -> str | None:
    if row["status"] != "valid":
        return f"status_{row['status']}"
    if row["elapsed_ns"] == "":
        return "missing_elapsed_ns"
    if int(row["elapsed_ns"]) <= 0:
        return "non_positive_elapsed_ns"
    return None


def session_medians(rows: Iterable[Mapping[str, str]]) -> dict[tuple[str, str], SessionMedian]:
    """One SessionMedian per (session_id, config_id) that appears in the rows.

    Only sample_kind == "timed" rows count. A timed row is used when status == "valid" and
    elapsed_ns > 0; every other timed row is listed in `excluded`. Fewer than 10 used samples
    (including 0, e.g. a config with no timed rows) gives status not_run and median None.
    """
    groups: dict[tuple[str, str], list[Mapping[str, str]]] = {}
    labels: dict[str, tuple[str, str]] = {}
    for r in rows:
        sid = r["session_id"]
        lab = (r["replicate_id"], r["day_id"])
        if labels.setdefault(sid, lab) != lab:
            raise ValueError(f"session {sid!r} has more than one replicate_id/day_id")
        groups.setdefault((sid, r["config_id"]), []).append(r)

    out: dict[tuple[str, str], SessionMedian] = {}
    for (sid, cid), group in sorted(groups.items()):
        used: list[float] = []
        excluded: list[ExcludedRow] = []
        for r in group:
            if r["sample_kind"] != "timed":
                continue
            rule = _exclusion_rule(r)
            if rule is None:
                used.append(float(int(r["elapsed_ns"])))
            else:
                excluded.append(ExcludedRow(sid, cid, r["sample_index"], rule))
        med = session_median(used)
        replicate_id, day_id = labels[sid]
        out[(sid, cid)] = SessionMedian(
            session_id=sid,
            replicate_id=replicate_id,
            day_id=day_id,
            config_id=cid,
            n_valid_timed=len(used),
            median_ns=med,
            status="valid" if med is not None else "not_run",
            excluded=tuple(excluded),
        )
    return out


# ---------------------------------------------------------------------------------------------
# §7.1 item 3: paired ratios
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class MissingPair:
    """A session (or replicate) that could not give a ratio, and why. Reported, never filled."""

    unit_id: str
    reason: str


@dataclass(frozen=True)
class PairedPoints:
    """Ratio points for one comparison plus the units that were skipped."""

    baseline: str
    strategy: str
    points: tuple[RatioPoint, ...]
    missing: tuple[MissingPair, ...]


def paired_points(
    medians: Mapping[tuple[str, str], SessionMedian],
    baseline_config: str,
    strategy_config: str,
) -> PairedPoints:
    """rho_s = m_{baseline,s} / m_{strategy,s} for every session that has both configs valid.

    Pairing is within one session (one process, §6). A session where either side is absent or
    not_run is listed in `missing` with the reason; no other session substitutes for it.
    """
    if baseline_config == strategy_config:
        raise ValueError("baseline and strategy must be different configs")
    sessions = sorted({sid for (sid, cid) in medians if cid in (baseline_config, strategy_config)})
    points: list[RatioPoint] = []
    missing: list[MissingPair] = []
    for sid in sessions:
        b = medians.get((sid, baseline_config))
        s = medians.get((sid, strategy_config))
        if b is None or s is None:
            missing.append(MissingPair(sid, "baseline_absent" if b is None else "strategy_absent"))
            continue
        if b.median_ns is None or s.median_ns is None:
            missing.append(MissingPair(sid, "baseline_not_run" if b.median_ns is None else "strategy_not_run"))
            continue
        points.append(
            RatioPoint(
                session_id=sid,
                replicate_id=b.replicate_id,
                day_id=b.day_id,
                ratio=paired_ratio(b.median_ns, s.median_ns),
            )
        )
    return PairedPoints(baseline_config, strategy_config, tuple(points), tuple(missing))


def ratio_of_ratios_by_replicate(
    numerator: Sequence[RatioPoint],
    denominator: Sequence[RatioPoint],
) -> tuple[tuple[RatioPoint, ...], tuple[MissingPair, ...]]:
    """§7.1 item 3: cross-shape comparison (e.g. Q_up / Q_down). Each side is a ratio from its
    own process; the two are paired by replicate_id and divided.

    The result point uses session_id "<replicate_id>:<num session>/<den session>". If the two
    processes ran on different days, day_id is "<num day>|<den day>" so the mismatch stays
    visible in day groups. A replicate present on one side only is listed as missing.
    """
    num = _one_point_per_replicate(numerator, "numerator")
    den = _one_point_per_replicate(denominator, "denominator")
    points: list[RatioPoint] = []
    missing: list[MissingPair] = []
    for rep in sorted(set(num) | set(den)):
        a, b = num.get(rep), den.get(rep)
        if a is None or b is None:
            missing.append(MissingPair(rep, "numerator_absent" if a is None else "denominator_absent"))
            continue
        day = a.day_id if a.day_id == b.day_id else f"{a.day_id}|{b.day_id}"
        points.append(
            RatioPoint(
                session_id=f"{rep}:{a.session_id}/{b.session_id}",
                replicate_id=rep,
                day_id=day,
                ratio=ratio_of_ratios(a.ratio, b.ratio),
            )
        )
    return tuple(points), tuple(missing)


def _one_point_per_replicate(points: Sequence[RatioPoint], side: str) -> dict[str, RatioPoint]:
    out: dict[str, RatioPoint] = {}
    for p in points:
        if p.replicate_id in out:
            raise ValueError(f"{side}: two points for replicate {p.replicate_id!r}")
        out[p.replicate_id] = p
    return out


__all__ = [
    "IDENTITY_COLUMNS",
    "MIN_VALID_TIMED_SAMPLES",
    "AnalysisIdentity",
    "ExcludedRow",
    "MissingPair",
    "PairedPoints",
    "RawValidationError",
    "SessionMedian",
    "check_single_identity",
    "load_manifest",
    "load_raw",
    "paired_points",
    "ratio_of_ratios_by_replicate",
    "session_medians",
]
