"""RQ3 Phase 2C: machine-readable and human-readable reporting."""

import csv
import json
from pathlib import Path


def iter_summaries(result):
    for m, shape in result["shapes"].items():
        for dtype, data in shape["dtypes"].items():

            for metric, summary in data["fit"].items():
                yield (
                    m, dtype, "all",
                    "fit", metric, summary
                )

            for strategy, values in data["strategies"].items():

                for cohort in (
                    "contrasts",
                    "complete_fit_metrics",
                ):
                    for metric, summary in values[cohort].items():
                        yield (
                            m, dtype, strategy,
                            cohort, metric, summary
                        )

                transfer = values["benefit_transfer"]

                for metric in (
                    "compute_speedup",
                    "bc_ns",
                    "bo_ns",
                ):
                    yield (
                        m, dtype, strategy,
                        "transfer_cohort",
                        metric,
                        transfer[metric],
                    )

        for strategy, values in shape["cross_dtype"].items():
            for metric, summary in values.items():
                yield (
                    m, "fp32/w8a8", strategy,
                    "cross_dtype", metric, summary
                )


def iter_transfers(result):
    for m, shape in result["shapes"].items():
        for dtype, data in shape["dtypes"].items():
            for strategy, values in data["strategies"].items():
                yield (
                    m,
                    dtype,
                    strategy,
                    values["benefit_transfer"],
                )


def write_csv(path, columns, rows):
    with open(path, "x", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(
            f, fieldnames=columns
        )

        writer.writeheader()
        writer.writerows(rows)


def fmt(value):
    if value is None:
        return "-"

    return f"{value:.6g}"


def format_interval(interval):
    if interval is None:
        return "-"

    return (
        f"[{fmt(interval['lower'])}, "
        f"{fmt(interval['upper'])}]"
    )


def markdown_report(payload):
    campaign = payload["campaign"]
    result = payload["statistics"]

    lines = [
        "# RQ3 / E3 Analysis",
        "",
        f"- Campaign: `{campaign['campaign_id']}`",
        f"- Mode: `{campaign['mode']}`",
        f"- Bootstrap seed: {result['bootstrap_seed']}",
        f"- Bootstrap replicates: {result['bootstrap_replicates']}",
        "- Independent unit: session / replicate",
        "- Interval: descriptive percentile bootstrap, 95%",
        "",
        "**Pilot results must not support formal conclusions.**",
        "",
        "Signed latency differences are in ns.",
        "Scope difference is not pure quantization cost.",
        "Predicted speedup is descriptive, not empirical evidence.",
        "Cross-dtype comparisons require numerical error evidence.",
        "",
        "## Coverage",
        "",
        "| M | Observed sessions |",
        "|---:|---:|",
    ]

    for m, shape in result["shapes"].items():
        lines.append(
            f"| {m} | {shape['n_observed_sessions']} |"
        )

    lines.extend([
        "",
        f"Unobserved shapes: {result['unobserved_shapes']}",
        f"Missing formal sessions: {result['missing_formal_sessions']}",
        "",
        "## Statistical summaries",
        "",
        "| M | dtype | strategy | cohort | metric | n | estimate | 95% interval | status / class |",
        "|---:|---|---|---|---|---:|---:|---|---|",
    ])

    for m, dtype, strategy, cohort, metric, s in iter_summaries(result):

        classification = (
            s["classification"]
            if metric != "predicted_operator_speedup"
            else None
        )

        status = classification or s["status"]

        lines.append(
            f"| {m} | {dtype} | {strategy} | "
            f"{cohort} | {metric} | "
            f"{s['n_sessions']} | "
            f"{fmt(s['estimate'])} | "
            f"{format_interval(s['interval'])} | "
            f"{status} |"
        )

    lines.extend([
        "",
        "## Benefit transfer",
        "",
        "Estimator: mean BO / mean BC on the same matched cohort.",
        "The compute interval must lie wholly outside the 5% band.",
        "",
        "| M | dtype | strategy | n | transfer | status | reason |",
        "|---:|---|---|---:|---:|---|---|",
    ])

    for m, dtype, strategy, s in iter_transfers(result):
        lines.append(
            f"| {m} | {dtype} | {strategy} | "
            f"{s['n_sessions']} | {fmt(s['value'])} | "
            f"{s['status']} | {s['reason'] or '-'} |"
        )

    lines.extend([
        "",
        "## Detailed evidence",
        "",
        "- `summary.json`: collection, missing data, statistics and provenance.",
        "- `metrics.csv`: statistical estimates and intervals.",
        "- `session_points.csv`: all individual session-level points.",
        "- `sensitivity.csv`: day/window groups and leave-one-day-out.",
        "- `transfer.csv`: matched benefit-transfer estimates.",
        "",
        "No model validation or causal attribution is implied.",
        "Numerical evidence status: "
        + payload["numerical_evidence_status"],
        "",
    ])

    numerical = payload.get("numerical")

    if numerical is not None:
        lines.extend([
            "",
            "## Numerical evidence",
            "",
            "Actual W8A8 operator output versus original-input FP64 reference.",
            "All replayed outputs passed independent correctness checks.",
            "One numerical observation per input session.",
            "",
            f"Verified sessions: {numerical['n_sessions']}",
            f"Status: {numerical['status']}",
            "Formal numerical coverage complete: "
            + str(numerical["formal_numerical_coverage_complete"]),
            "",
            "| M | Replicate | MAE | RMSE | Max abs | Relative L2 | Cosine |",
            "|---:|---|---:|---:|---:|---:|---:|",
        ])

        for point in numerical["points"]:
            e = point["metrics"]

            lines.append(
                f"| {point['m']} | {point['replicate_id']} | "
                f"{fmt(e['mae'])} | "
                f"{fmt(e['rmse'])} | "
                f"{fmt(e['max_abs'])} | "
                f"{fmt(e['relative_l2'])} | "
                f"{fmt(e['cosine'])} |"
            )

        lines.extend([
            "",
            "## Shape-level descriptive means",
            "",
            "| M | Sessions | Mean MAE | Mean RMSE | Mean Max abs | Mean Relative L2 | Mean Cosine |",
            "|---:|---:|---:|---:|---:|---:|---:|",
        ])

        for m, shape in numerical["shape_summary"].items():
            metrics = shape["metrics"]

            values = [
                fmt(metrics[key]["mean"])
                for key in (
                    "mae", "rmse", "max_abs",
                    "relative_l2", "cosine",
                )
            ]

            lines.append(
                f"| {m} | {shape['n_sessions']} | "
                + " | ".join(values)
                + " |"
            )

        lines.extend([
            "",
            "Means above summarize session-level metrics.",
            "They are not errors of pooled output tensors.",
            "",
            "See summary.json for missing sessions, missing configurations,",
            "and the number of defined observations per metric.",
            "",
            "See numerical_tradeoffs.csv for matched latency/error pairs.",
            "Repeated strategy rows are not independent numerical samples.",
            "",
            "These synthetic-input errors are not LLM quality evidence.",
            "",
        ])

    return "\n".join(lines)


def write_report(payload, out_dir):
    out = Path(out_dir)

    # Exclusive output directory; never overwrite previous reports.
    out.mkdir(parents=True, exist_ok=False)

    result = payload["statistics"]

    metric_rows = []
    point_rows = []
    sensitivity_rows = []
    transfer_rows = []

    labels = [
        "m", "dtype", "strategy", "cohort", "metric"
    ]

    for m, dtype, strategy, cohort, metric, s in iter_summaries(result):
        base = dict(zip(
            labels,
            (m, dtype, strategy, cohort, metric)
        ))

        ci = s["interval"] or {}

        metric_rows.append({
            **base,
            "method": s["method"],
            "n_sessions": s["n_sessions"],
            "estimate": s["estimate"],
            "lower": ci.get("lower"),
            "upper": ci.get("upper"),
            "classification": s["classification"],
            "status": s["status"],
            "missing_count": len(
                s.get("missing_sessions", [])
            ),
        })

        for point in s["points"]:
            point_rows.append({
                **base,
                **point,
            })

        for group_type, groups in (
            ("day", s["day_groups"]),
            ("day_time_window", s["day_time_window_groups"]),
            ("leave_one_day_out", s["leave_one_day_out"]),
        ):
            for group in groups:
                sensitivity_rows.append({
                    **base,
                    "group_type": group_type,
                    "day_id": group.get("day_id"),
                    "time_window_id": group.get("time_window_id"),
                    "removed_day_id": group.get("removed_day_id"),
                    "n_sessions": group["n_sessions"],
                    "estimate": group["estimate"],
                })

    for m, dtype, strategy, s in iter_transfers(result):
        transfer_rows.append({
            "m": m,
            "dtype": dtype,
            "strategy": strategy,
            "estimator": s["estimator"],
            "n_sessions": s["n_sessions"],
            "value": s["value"],
            "status": s["status"],
            "reason": s["reason"],
            "missing_count": len(s["missing_sessions"]),
        })

    with open(out / "summary.json", "x", encoding="utf-8") as f:
        json.dump(
            payload, f,
            indent=2,
            sort_keys=True,
            allow_nan=False,
        )

        f.write("\n")

    write_csv(
        out / "metrics.csv",
        labels + [
            "method", "n_sessions", "estimate",
            "lower", "upper", "classification",
            "status", "missing_count",
        ],
        metric_rows,
    )

    write_csv(
        out / "session_points.csv",
        labels + [
            "session_id", "replicate_id",
            "day_id", "time_window_id", "value",
        ],
        point_rows,
    )

    write_csv(
        out / "sensitivity.csv",
        labels + [
            "group_type", "day_id", "time_window_id",
            "removed_day_id", "n_sessions", "estimate",
        ],
        sensitivity_rows,
    )

    write_csv(
        out / "transfer.csv",
        [
            "m", "dtype", "strategy", "estimator",
            "n_sessions", "value", "status",
            "reason", "missing_count",
        ],
        transfer_rows,
    )

    numerical = payload.get("numerical")

    if numerical is not None:
        error_fields = [
            "count", "mae", "rmse", "max_abs",
            "relative_l2", "relative_l2_status", "cosine",
        ]

        numerical_rows = []

        for point in numerical["points"]:
            numerical_rows.append({
                "session_id": point["session_id"],
                "replicate_id": point["replicate_id"],
                "day_id": point["day_id"],
                "time_window_id": point["time_window_id"],
                "m": point["m"],
                "matched_configs": len(point["matched_configs"]),
                "missing_configs": len(point["missing_configs"]),
                **point["metrics"],
            })

        write_csv(
            out / "numerical.csv",
            [
                "session_id", "replicate_id",
                "day_id", "time_window_id", "m",
                "matched_configs", "missing_configs",
            ] + error_fields,
            numerical_rows,
        )

        write_csv(
            out / "numerical_tradeoffs.csv",
            [
                "session_id", "replicate_id",
                "m", "strategy",
                "operator_fp32_over_w8a8",
            ] + error_fields,
            numerical["tradeoffs"],
        )

    with open(out / "report.md", "x", encoding="utf-8") as f:
        f.write(markdown_report(payload))
