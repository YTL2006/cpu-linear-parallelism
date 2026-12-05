"""RQ1 / E1 analysis for the imported six-replicate primary campaign.

Run from repository root: python3 -B -m analysis.rq1.pipeline
--campaign-dir ... --out-dir ...
Uses the frozen shared statistics and raw validation modules.
"""
import argparse
import csv
import hashlib
import json
from collections import Counter
from dataclasses import asdict
from pathlib import Path

from analysis.common.raw import (
    check_single_identity, load_raw, load_manifest, session_medians,
    paired_points, ratio_of_ratios_by_replicate,
)
from analysis.common.stats import (
    summarize_ratios, geometric_mean, classify_ratio_interval,
    bootstrap_gm_interval,
)

REPS = {f"r{i}" for i in range(1, 7)}
FAMILIES = ("q", "up", "down")
DTYPES = ("fp32", "w8a8")
MS = (1, 8, 128)


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_csv(path, rows):
    require(bool(rows), f"empty output: {path}")
    with path.open("x", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)


def run(root, out):
    root, out = Path(root).resolve(), Path(out).resolve()
    require(not out.exists(), "output directory already exists")
    require(not out.is_relative_to(root), "output inside source campaign")
    require(not out.is_relative_to(Path(__file__).resolve().parents[2]),
            "output inside source checkout")
    imported = json.loads((root / "IMPORT_MANIFEST.json").read_text())["files"]
    for rel, expected in imported.items():
        path = (root / rel).resolve()
        require(path.is_relative_to(root), f"unsafe path {rel}")
        require(sha(path) == expected, f"import hash mismatch {rel}")
    require("campaign.json" in imported and "artifact_index.jsonl" in imported,
            "missing campaign/index in import manifest")
    campaign = json.loads((root / "campaign.json").read_text())
    require(campaign["mode"] == "formal" and campaign["campaign_id"] == "pp-final-v1",
            "expected primary formal campaign")
    seed = campaign["bootstrap_seed"]
    index = [json.loads(x) for x in (root / "artifact_index.jsonl").read_text().splitlines() if x.strip()]
    for rec in index:
        require(imported.get(rec["path"]) == rec["sha256"], "index/import mismatch")
        require(rec["status"] == "complete" and rec["exit_code"] == 0, "incomplete session")
    sessions = {f"pp-final-v1-{r}-{f}-m{m}" for r in REPS for f in FAMILIES for m in MS}
    raw_paths = [root / "raw" / f"{sid}.csv" for sid in sorted(sessions)]
    man_paths = [root / "manifests" / f"{sid}.json" for sid in sorted(sessions)]
    for p in raw_paths + man_paths:
        require(str(p.relative_to(root)) in imported, f"unimported file {p}")
    raw = load_raw([str(p) for p in raw_paths])
    manifests = [load_manifest(str(p)) for p in man_paths]
    identity = check_single_identity(raw, manifests)
    require(identity.platform_id == campaign["platform_id"] and identity.placement_policy == "pin_and_verify",
            "platform/placement mismatch")
    for field in ("source_rev", "binary_sha256", "build_variant_id", "e0_group_id", "campaign_id"):
        require({r[field] for r in raw} == {campaign[field]}, f"campaign mismatch: {field}")
    rows = [r for r in raw if "E1" in r["experiments"].split(";")]
    require(all(r["scope"] == "operator_preallocated_v1" and r["mode"] == "formal"
                for r in rows), "E1 scope/mode mismatch")
    med = session_medians(rows)
    expected_configs = {}
    for f in FAMILIES:
        for m in MS:
            for d in DTYPES:
                base = f"{f}-m{m}-{d}"
                expected_configs[f"{base}-direct-none-p1-op"] = (f, m, d, "direct", "none", 1)
                for part in (("n",) if m == 1 else ("m", "n")):
                    for p in (2, 4, 8):
                        expected_configs[f"{base}-pool-{part}-p{p}-op"] = (f, m, d, "pool", part, p)
    expected_keys = {(f"pp-final-v1-{r}-{f}-m{m}", cid)
                     for cid, (f, m, *_rest) in expected_configs.items() for r in REPS}
    require(set(med) == expected_keys and len(expected_configs) == 108, "E1 coverage mismatch")
    require(all(v.n_valid_timed == 10 and v.median_ns is not None and not v.excluded
                for v in med.values()), "missing or excluded samples; stop instead of silently dropping")
    for row in rows:
        if row["sample_kind"] == "timed":
            f, m, d, ex, part, p = expected_configs[row["config_id"]]
            require((row["family"], int(row["m"]), row["dtype"], row["executor"],
                     row["partition"], int(row["requested_p"]), int(row["active_p"]))
                    == (f, m, d, ex, part, p, p), "timed metadata mismatch")
    summaries, points, primary, sensitivity, latency = [], [], [], [], []
    details = {}
    for (sid, cid), item in sorted(med.items()):
        f, m, d, ex, part, p = expected_configs[cid]
        latency.append(dict(session_id=sid, replicate_id=item.replicate_id, day_id=item.day_id,
                            config_id=cid, family=f, m=m, dtype=d, executor=ex, partition=part,
                            requested_p=p, active_p=p, median_ns=item.median_ns))

    def summarize(name, pts, missing, meta, table):
        require(not missing and {p.replicate_id for p in pts} == REPS and len(pts) == 6,
                f"incomplete pairing: {name}")
        s = summarize_ratios(name, pts, seed=seed)
        record = dict(comparison=name, **meta, n_sessions=len(pts),
                      gm=s.geometric_mean, ci_low=s.interval.lower,
                      ci_high=s.interval.upper, classification=s.classification)
        table.append(record)
        details[name] = asdict(s)
        for p in pts:
            points.append(dict(comparison=name, **asdict(p)))
        for p in pts:
            keep = [q.ratio for q in pts if q.replicate_id != p.replicate_id]
            ci = bootstrap_gm_interval(keep, seed=seed)
            sensitivity.append(dict(comparison=name, removed_replicate=p.replicate_id,
                                    n_sessions=5, gm=geometric_mean(keep),
                                    ci_low=ci.lower, ci_high=ci.upper,
                                    classification=classify_ratio_interval(ci.lower, ci.upper)))
        return record

    for cid, (f, m, d, ex, part, p) in sorted(expected_configs.items()):
        if ex == "direct":
            continue
        baseline = f"{f}-m{m}-{d}-direct-none-p1-op"
        pairs = paired_points(med, baseline, cid)
        item = summarize(cid, pairs.points, pairs.missing,
                         dict(family=f, m=m, dtype=d, executor=ex, partition=part,
                              requested_p=p, active_p=p), summaries)
        item.update(efficiency_active=item["gm"]/p, efficiency_requested=item["gm"]/p,
                    efficiency_ci_low=item["ci_low"]/p, efficiency_ci_high=item["ci_high"]/p)

    # BENCHMARK.md section 3.6: prespecified E1 primary contrasts.
    for d in DTYPES:
        q = {}
        for f in ("up", "down"):
            baseline = f"{f}-m8-{d}-pool-m-p4-op"
            strategy = f"{f}-m8-{d}-pool-n-p4-op"
            pairs = paired_points(med, baseline, strategy)
            q[f] = pairs.points
            summarize(f"{d}:Q_{f}=T_M/T_N", pairs.points, pairs.missing,
                      dict(dtype=d, contrast=f"Q_{f}", definition="T_M/T_N"), primary)
        pts, missing = ratio_of_ratios_by_replicate(q["up"], q["down"])
        summarize(f"{d}:Q_up/Q_down", pts, missing,
                  dict(dtype=d, contrast="Q_up/Q_down", definition="(T_M/T_N)_up/(T_M/T_N)_down"), primary)

    require(len(summaries) == 90 and len(primary) == 6, "summary coverage")
    out.mkdir(parents=True, exist_ok=False)
    for name, data in (
        ("session_medians.csv", latency), ("speedup.csv", summaries),
        ("primary_contrasts.csv", primary), ("paired_points.csv", points),
        ("leave_one_replicate_out.csv", sensitivity),
    ):
        write_csv(out / name, data)
    result = {
        "campaign_id": campaign["campaign_id"], "source_rev": campaign["source_rev"],
        "source_artifacts": imported, "analysis_source_sha256": sha(Path(__file__)),
        "bootstrap_seed": seed, "bootstrap_replicates": 10000,
        "configs": 108, "config_sessions": len(med), "timed_rows": 6480,
        "speedup_contrasts": 90, "primary_contrasts": 6,
        "classification_counts": dict(Counter(x["classification"] for x in summaries)),
        "days": sorted({v.day_id for v in med.values()}),
        "leave_one_day_out_status": "not_applicable" if len({v.day_id for v in med.values()}) == 1 else "available",
        "statistics": details,
        "note": "Primary contrasts pre-specified; speedup curves exploratory. Intervals descriptive; no cross-day claim.",
    }
    (out / "summary.json").write_text(json.dumps(result, indent=2, allow_nan=False) + "\n")
    print("RQ1_ANALYSIS_COMPLETE")
    print("E1 configs: 108; config-sessions: 648; timed rows: 6480")
    print("Speedup contrasts: 90; primary contrasts: 6")
    for x in primary:
        print(f"{x['comparison']}: {x['gm']:.6f} [{x['ci_low']:.6f}, {x['ci_high']:.6f}] {x['classification']}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--campaign-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()
    run(args.campaign_dir, args.out_dir)
