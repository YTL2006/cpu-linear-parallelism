"""RQ3 / E3 pipeline: validated session-level extraction.

BENCHMARK §7.1, §7.6, §7.7.
No call-level aggregation across sessions.
Standard library only.
"""

from dataclasses import asdict

from analysis.common.raw import (
    load_raw,
    load_manifest,
    check_single_identity,
    session_medians,
)
from analysis.common.stats import paired_ratio
from analysis.rq3.metrics import (
    DIRECT,
    expected_strategies,
    session_metrics,
)

SHAPES = (1, 8, 128)
DTYPES = ("fp32", "w8a8")

SCOPES = {
    "cp": "compute_prequantized_v1",
    "op": "operator_preallocated_v1",
}


def config_id(m, dtype, strategy, scope):
    return f"q-m{m}-{dtype}-{strategy}-{scope}"


def expected_configs():
    return {
        config_id(m, dtype, strategy, scope)
        for m in SHAPES
        for dtype in DTYPES
        for strategy in expected_strategies(m)
        for scope in SCOPES
    }


def _validate_treatment(row):
    """Reject config IDs inconsistent with actual treatment columns."""
    _, m, dtype, executor, partition, p, scope = (
        row["config_id"].split("-")
    )

    expected = {
        "family": "q",
        "m": m[1:],
        "k": "2048",
        "n": "2048",
        "dtype": dtype,
        "executor": executor,
        "partition": partition,
        "requested_p": p[1:],
        "scope": SCOPES[scope],
        "process_block_id": f"q-{m}",
    }

    for key, value in expected.items():
        if row[key] != value:
            raise ValueError(
                f"{row['config_id']}: inconsistent {key}: "
                f"{row[key]!r} != {value!r}"
            )


def _single(rows, key):
    values = {r[key] for r in rows}

    if len(values) != 1:
        raise ValueError(f"inconsistent session field: {key}")

    return next(iter(values))


def _manifest_value(value):
    return "" if value is None else str(value)


def _check_manifest(rows, manifest):
    """Check per-session identity beyond the common identity check."""
    checks = {
        "session_id": manifest["session_id"],
        "campaign_id": manifest["campaign_id"],
        "mode": manifest["mode"],
        "source_rev": manifest["build"]["source_rev"],
        "build_variant_id": manifest["build"]["build_variant_id"],
        "day_id": manifest["time"]["day_id"],
        "time_window_id": manifest["time"]["time_window_id"],
        "input_seed": manifest["seeds"]["input_seed"],
    }

    for key, value in checks.items():
        if _single(rows, key) != _manifest_value(value):
            raise ValueError(f"manifest mismatch: {key}")


def _input_identity(rows):
    """Compare original X/W identity across usable E3 samples."""
    valid = [
        r for r in rows
        if r["sample_kind"] == "timed"
        and r["status"] == "valid"
        and r["elapsed_ns"] != ""
        and int(r["elapsed_ns"]) > 0
    ]

    if not valid:
        return None

    identity = {}

    for key in ("input_seed", "x_hash", "w_hash"):
        value = _single(valid, key)

        if not value:
            raise ValueError(f"missing input identity: {key}")

        identity[key] = value

    w8 = [r for r in valid if r["dtype"] == "w8a8"]

    if w8:
        identity["wq_hash"] = _single(w8, "wq_hash")

        if not identity["wq_hash"]:
            raise ValueError("missing W8A8 weight hash")

    return identity


def _contrast(compute, operator, strategy):
    """Keep every locally available contrast, even on incomplete grids."""
    c1 = compute.get(DIRECT)
    cp = compute.get(strategy)

    o1 = operator.get(DIRECT)
    op = operator.get(strategy)

    result = {}

    if c1 is not None and cp is not None:
        result["compute_speedup"] = paired_ratio(c1, cp)
        result["bc_ns"] = c1 - cp

    if o1 is not None and op is not None:
        result["operator_speedup"] = paired_ratio(o1, op)
        result["bo_ns"] = o1 - op

    if cp is not None and op is not None:
        result["d_ns"] = op - cp

    if all(v is not None for v in (c1, cp, o1, op)):
        result["d_minus_d1_ns"] = (op - cp) - (o1 - c1)

    return result


def _extract_session(m, sid, medians):
    strategies = expected_strategies(m)

    grids = {}
    missing = []
    excluded = []
    fits = {}
    contrasts = {}

    for dtype in DTYPES:
        grid = {"cp": {}, "op": {}}

        for scope in SCOPES:
            for strategy in strategies:
                cid = config_id(m, dtype, strategy, scope)
                med = medians.get((sid, cid))

                if med is None:
                    missing.append({
                        "config_id": cid,
                        "reason": "config_absent",
                    })
                    continue

                excluded.extend(asdict(e) for e in med.excluded)

                if med.median_ns is None:
                    missing.append({
                        "config_id": cid,
                        "reason": "insufficient_valid_timed_samples",
                        "n_valid_timed": med.n_valid_timed,
                    })
                    continue

                grid[scope][strategy] = med.median_ns

        grids[dtype] = grid

        contrasts[dtype] = {
            p: _contrast(grid["cp"], grid["op"], p)
            for p in strategies
        }

        # The additive model requires every strategy in both scopes.
        complete = all(
            set(grid[scope]) == set(strategies)
            for scope in SCOPES
        )

        fits[dtype] = (
            session_metrics(m, grid["cp"], grid["op"])
            if complete else None
        )

    cross_dtype = {}

    for p in strategies:
        ratios = {}

        for scope in SCOPES:
            fp32 = grids["fp32"][scope].get(p)
            w8a8 = grids["w8a8"][scope].get(p)

            if fp32 is not None and w8a8 is not None:
                name = (
                    "operator_fp32_over_w8a8"
                    if scope == "op"
                    else "compute_fp32_over_w8a8_diagnostic"
                )
                ratios[name] = paired_ratio(fp32, w8a8)

        cross_dtype[p] = ratios

    return {
        "m": m,
        "session_id": sid,
        "grids": grids,
        "missing_configs": missing,
        "excluded_timed_rows": excluded,
        "fits": fits,
        "contrasts": contrasts,
        "cross_dtype": cross_dtype,
    }


def collect_sessions(rows, manifests):
    """Extract validated E3 session medians and paired contrasts.

    rows must have passed raw_v1 validation.
    A manifest is required for every supplied raw session.

    Missing configurations are reported, never imputed.
    """
    identity = check_single_identity(rows, manifests)
    by_manifest = {m["session_id"]: m for m in manifests}

    expected = expected_configs()
    by_session = {}
    e3_rows = []

    for row in rows:
        cid = row["config_id"]
        block = row["process_block_id"]

        if cid in expected:
            _validate_treatment(row)
            e3_rows.append(row)

        # Include observed q-like sessions even if no E3 config ran.
        if block in {f"q-m{m}" for m in SHAPES}:
            by_session.setdefault(row["session_id"], []).append(row)

    if not by_session:
        raise ValueError("no q-like sessions found")

    medians = session_medians(e3_rows)
    sessions = []
    seen = set()

    for sid, group in sorted(by_session.items()):
        _check_manifest(group, by_manifest[sid])

        m = int(_single(group, "process_block_id").split("m")[1])
        rep = _single(group, "replicate_id")
        day = _single(group, "day_id")
        window = _single(group, "time_window_id")

        if sid != f"{identity.values['campaign_id']}-{rep}-q-m{m}":
            raise ValueError(f"inconsistent session ID: {sid}")

        if (rep, m) in seen:
            raise ValueError(f"duplicate replicate/shape: {rep}, M={m}")

        seen.add((rep, m))

        selected = [
            r for r in group
            if r["config_id"] in expected
        ]

        inputs = _input_identity(selected)

        result = _extract_session(m, sid, medians)
        result.update({
            "replicate_id": rep,
            "day_id": day,
            "time_window_id": window,
            "input_identity": inputs,
        })

        sessions.append(result)

    missing_formal_sessions = []

    if identity.values["mode"] == "formal":
        missing_formal_sessions = [
            {"replicate_id": f"r{i}", "m": m}
            for i in range(1, 7)
            for m in SHAPES
            if (f"r{i}", m) not in seen
        ]

    return {
        "identity": asdict(identity),
        "sessions": sessions,
        "expected_configs_per_replicate": len(expected),
        "unobserved_shapes": [
            m for m in SHAPES
            if not any(s["m"] == m for s in sessions)
        ],
        "missing_formal_sessions": missing_formal_sessions,
    }


def collect_from_files(raw_paths, manifest_paths):
    """Public file-loading entry point."""
    rows = load_raw(raw_paths)
    manifests = [load_manifest(path) for path in manifest_paths]

    return collect_sessions(rows, manifests)