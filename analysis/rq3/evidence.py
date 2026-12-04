"""RQ3 numerical evidence validation and aggregation.

One numerical output/reference pair per measured input session.
Never treat different strategies of the same session as independent
numerical observations.
"""

import csv
import json
import math
import re
import struct
from pathlib import Path

from analysis.common.stats import MIN_VALID_TIMED_SAMPLES
from analysis.rq3.campaign import (
    check_file,
    cpu_map_id,
)
from analysis.rq3.metrics import DIRECT, expected_strategies
from analysis.rq3.numerical import error_metrics

from scripts import capture_platform


IDENTITY_FIELDS = (
    "input_seed",
    "x_hash",
    "w_hash",
    "wq_hash",
    "scale_x",
    "scale_w",
)


def fnv1a64(data):
    h = 0xcbf29ce484222325

    for byte in data:
        h ^= byte
        h = (h * 0x100000001b3) & ((1 << 64) - 1)

    return f"{h:016x}"


def array_hash(values, fmt):
    return fnv1a64(
        b"".join(
            struct.pack(fmt, v)
            for v in values
        )
    )


def hex_values(values, count, fp32=False):
    if not isinstance(values, list) or len(values) != count:
        raise ValueError("numerical element count mismatch")

    result = []

    for text in values:
        if (
            not isinstance(text, str)
            or re.fullmatch(
                r"[+-]?0x[0-9a-f]+(?:\.[0-9a-f]*)?p[+-]?\d+",
                text,
                flags=re.IGNORECASE,
            ) is None
        ):
            raise ValueError("invalid hexadecimal float")

        value = float.fromhex(text)

        if not math.isfinite(value):
            raise ValueError("non-finite numerical evidence")

        if fp32:
            rounded = struct.unpack(
                "<f", struct.pack("<f", value)
            )[0]

            if rounded != value:
                raise ValueError(
                    "output is not exactly representable as FP32"
                )

        result.append(value)

    return result


def target_from_rows(session, rows, campaign):
    """Build evidence requirements from actual measured E3 rows."""

    m = session["m"]
    sid = session["session_id"]

    strategies = expected_strategies(m)
    missing = []
    matched = {}
    baseline_identity = None

    for strategy in strategies:
        cid = f"q-m{m}-w8a8-{strategy}-op"

        group = [
            row for row in rows
            if row["config_id"] == cid
        ]

        timed = [
            row for row in group
            if row["sample_kind"] == "timed"
            and row["status"] == "valid"
            and row["elapsed_ns"]
            and int(row["elapsed_ns"]) > 0
        ]

        if len(timed) < MIN_VALID_TIMED_SAMPLES:
            missing.append(cid)
            continue

        # Do not use a latency median as correctness evidence.
        validations = []

        for kind in ("validation_pre", "validation_post"):
            records = [
                row for row in group
                if row["sample_kind"] == kind
            ]

            if (
                len(records) != 1
                or records[0]["status"] != "valid"
                or records[0]["correctness"] != "pass"
            ):
                raise ValueError(
                    f"{sid}/{cid}: invalid or missing {kind}"
                )

            validations.append(records[0])

        pre, post = validations

        checksum = pre["checksum"]

        if (
            re.fullmatch(r"[0-9a-f]{16}", checksum) is None
            or checksum != post["checksum"]
        ):
            raise ValueError(
                f"{sid}/{cid}: validation checksum mismatch"
            )

        identity = {
            field: pre[field]
            for field in IDENTITY_FIELDS
        }

        if not all(identity.values()):
            raise ValueError(
                f"{sid}/{cid}: missing input identity"
            )

        for row in [post] + timed:
            for field, expected in identity.items():
                if row[field] != expected:
                    raise ValueError(
                        f"{sid}/{cid}: inconsistent {field}"
                    )

        identity["output_checksum"] = checksum

        if baseline_identity is None:
            baseline_identity = identity

        elif baseline_identity != identity:
            raise ValueError(
                f"{sid}: W8A8 strategies disagree on output "
                "or quantization identity"
            )

        matched[strategy] = cid

    if DIRECT not in matched:
        return None, {
            "session_id": sid,
            "reason": "direct1_counterpart_missing",
            "missing_configs": missing,
        }

    expected = {
        "schema_version": "rq3_numerical_evidence_v1",
        "mode": "diagnostic",
        "method": "untimed_direct1_replay",
        "validation": "pass",
        "reference_kind": "original_fp32_fp64",
        "value_encoding": "hexfloat_row_major",
        "campaign_id": campaign["campaign_id"],
        "replicate_id": session["replicate_id"],
        "source_session_id": sid,
        "source_rev": campaign["source_rev"],
        "build_variant_id": campaign["build_variant_id"],
        "binary_sha256": campaign["binary_sha256"],
        "plan_sha256": campaign["plan_sha256"],
        "cpu_map_id": cpu_map_id(campaign["cpu_map"]),
        "input_seed_scheme": campaign["input_seed_scheme"],
        "family": "q",
        "m": m,
        "k": 2048,
        "n": 2048,
        "count": m * 2048,
        **baseline_identity,
    }

    return {
        "session_id": sid,
        "replicate_id": session["replicate_id"],
        "day_id": session["day_id"],
        "time_window_id": session.get("time_window_id"),
        "m": m,
        "expected": expected,
        "matched_configs": matched,
        "missing_configs": missing,
    }, None


def build_targets(root, evidence):
    """Recover replay requirements from verified campaign artifacts."""

    root = Path(root).resolve()
    campaign = evidence["campaign"]
    hashes = evidence["verified_artifacts"]

    targets = {}
    missing = []

    for session in evidence["collection"]["sessions"]:
        sid = session["session_id"]

        if re.fullmatch(
            r"[A-Za-z0-9][A-Za-z0-9_.-]*", sid
        ) is None:
            raise ValueError(f"invalid session ID: {sid}")

        raw = f"raw/{sid}.csv"
        manifest = f"manifests/{sid}.json"

        raw_path = check_file(root, raw, hashes[raw])

        manifest_path = check_file(
            root, manifest, hashes[manifest]
        )

        mf = json.loads(manifest_path.read_text())

        if (
            mf["session_status"] != "complete"
            or mf["exit_code"] != 0
        ):
            missing.append({
                "session_id": sid,
                "reason": "source_session_not_complete",
            })

            continue

        with open(raw_path, newline="", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))

        target, problem = target_from_rows(
            session, rows, campaign
        )

        if problem is not None:
            missing.append(problem)
            continue

        targets[sid] = target

    return targets, missing


def validate_evidence(data, target):
    """Validate actual replay output and calculate numerical metrics."""

    for field, expected in target["expected"].items():
        if data.get(field) != expected:
            raise ValueError(
                f"{target['session_id']}: numerical {field} mismatch"
            )

    count = target["expected"]["count"]

    y = hex_values(
        data["y_w8a8"], count, fp32=True
    )

    r = hex_values(
        data["r_fp64"], count
    )

    if array_hash(y, "<f") != data["output_checksum"]:
        raise ValueError("numerical output checksum mismatch")

    if array_hash(r, "<d") != data["reference_hash"]:
        raise ValueError("FP64 reference hash mismatch")

    metrics = error_metrics(y, r)

    return {
        "session_id": target["session_id"],
        "replicate_id": target["replicate_id"],
        "day_id": target["day_id"],
        "time_window_id": target["time_window_id"],
        "m": target["m"],
        "matched_configs": target["matched_configs"],
        "missing_configs": target["missing_configs"],
        "x_hash": data["x_hash"],
        "w_hash": data["w_hash"],
        "wq_hash": data["wq_hash"],
        "output_checksum": data["output_checksum"],
        "reference_hash": data["reference_hash"],
        "metrics": metrics,
    }


def verify_platform(platform, campaign):
    actual_id = capture_platform.platform_id_of(platform)

    if (
        actual_id != platform.get("platform_id")
        or actual_id != campaign["platform_id"]
    ):
        raise ValueError("numerical replay platform mismatch")

    allowed = capture_platform.parse_cpu_list(
        platform.get("allowed_cpus")
    )

    required = {
        int(cpu)
        for cpu in campaign["cpu_map"].split(",")
    }

    if allowed is None or not required <= allowed:
        raise ValueError(
            "replay CPU map is outside the allowed CPU set"
        )


def read_bundle(campaign_dir, numerical_dir, evidence):
    """Consume a complete, provenance-bound replay bundle."""

    root = Path(numerical_dir).resolve()

    index = json.loads(
        (root / "numerical_index.json").read_text()
    )

    if index["schema_version"] != "rq3_numerical_index_v1":
        raise ValueError("unsupported numerical index schema")

    if index["source_artifacts"] != evidence["verified_artifacts"]:
        raise ValueError(
            "numerical bundle belongs to different source artifacts"
        )

    campaign = evidence["campaign"]

    if index["campaign_id"] != campaign["campaign_id"]:
        raise ValueError("numerical campaign mismatch")

    verify_platform(index["platform"], campaign)

    targets, missing = build_targets(
        campaign_dir, evidence
    )

    if index["missing_sessions"] != missing:
        raise ValueError("numerical missing-session records changed")

    if set(index["files"]) != set(targets):
        raise ValueError(
            "numerical bundle session coverage mismatch"
        )

    points = []

    for sid, target in sorted(targets.items()):
        relative = f"{sid}/numerical_evidence.json"

        path = check_file(
            root,
            relative,
            index["files"][sid],
        )

        data = json.loads(path.read_text())

        point = validate_evidence(data, target)
        points.append(point)

    sessions = {
        s["session_id"]: s
        for s in evidence["collection"]["sessions"]
    }

    # Pair latency ratios only with strategies whose W8A8
    # numerical identity was independently verified.
    tradeoffs = []

    for point in points:
        session = sessions[point["session_id"]]

        for strategy in point["matched_configs"]:
            ratio = (
                session["cross_dtype"]
                .get(strategy, {})
                .get("operator_fp32_over_w8a8")
            )

            if ratio is None:
                continue

            tradeoffs.append({
                "session_id": point["session_id"],
                "replicate_id": point["replicate_id"],
                "m": point["m"],
                "strategy": strategy,
                "operator_fp32_over_w8a8": ratio,
                **point["metrics"],
            })

    # Descriptive shape-level means, not new independent samples.
    shape_summary = {}

    for m in (1, 8, 128):
        selected = [
            p for p in points if p["m"] == m
        ]

        metrics = {}

        for key in (
            "mae", "rmse", "max_abs",
            "relative_l2", "cosine"
        ):
            values = [
                p["metrics"][key]
                for p in selected
                if p["metrics"][key] is not None
            ]

            metrics[key] = {
                "n_defined": len(values),
                "mean": (
                    math.fsum(values) / len(values)
                    if values else None
                ),
            }

        shape_summary[str(m)] = {
            "n_sessions": len(selected),
            "metrics": metrics,
        }

    complete_observed = (
        bool(points)
        and not missing
        and all(not p["missing_configs"] for p in points)
    )

    collection = evidence["collection"]

    formal_complete = (
        campaign["mode"] == "formal"
        and complete_observed
        and len(points) == 18
        and not collection["missing_formal_sessions"]
        and not collection["unobserved_shapes"]
    )

    return {
        "status": (
            "complete_for_observed_sessions"
            if complete_observed else "partial"
        ),
        "formal_numerical_coverage_complete": formal_complete,
        "n_sessions": len(points),
        "points": points,
        "missing_sessions": missing,
        "shape_summary": shape_summary,
        "tradeoffs": tradeoffs,
        "platform": index["platform"],
        "evidence_hashes": index["files"],
    }
