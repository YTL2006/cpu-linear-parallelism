#!/usr/bin/env python3
"""Campaign orchestration skeleton (04 §1.1, 07 §5, §5.2). Owner: A (WP-0 Starter). Stdlib only.

Launches one fresh cpulp_bench process per (replicate, block) session, writes campaign.json and
artifact_index.jsonl under <artifacts-root>/<mode-dir>/<campaign_id>/ (never in the checkout),
and records each session as complete (exit 0), not_run (exit 77: a stub was reached),
invalid (exit 1) or rejected (exit 2).

Plan per block (M1-R1 F03): block "e2a" runs with --e2a-plan, every other block with --plan.
campaign.json records the SHA-256 of both plans and every artifact_index.jsonl entry records the
plan actually used by its session.

Campaign identity (M1-R1 F03): campaign.json fixes mode, binary_sha256, build_variant_id,
source_rev, source_tree_sha256, both plan hashes, order hash, platform_id, input_seed,
e0_group_id and cpu_map. A later invocation with the same campaign_id may append sessions only
if every identity field is equal; otherwise it is rejected (exit 2) before any session starts.

Formal (M1-R2 L1/L4): this script is the formal authority. Per invocation it runs the full
formal_preflight.check() ONCE, before the campaign directory is created or resumed. On PASS it
writes authorizations/<id>.json (preflight result, E0 report hash, notes) and passes
--formal-authorization <id> to every cpulp_bench session of this invocation. Before each session
it only runs session_check(): bench, plan and order SHA-256 unchanged and `git status` clean (no
source-tree re-hash). Formal requires --order and --order-seed; the order must be exactly
make_order.py's output for that seed; it is copied to <campaign>/order.tsv and its hash and seed
are part of the campaign identity. import_results.py validates the authorization records.
There is no flag to skip a condition or to ignore a dirty tree (07 §5 rule 8). Pilot / diagnostic /
e0 may omit --order; the bench then uses its default plan order and its manifest says so.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import datetime  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import shutil  # noqa: E402
import subprocess  # noqa: E402
import uuid  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import check_source_clean  # noqa: E402
import formal_preflight  # noqa: E402

MODE_DIR = {"e0": "e0-runs", "pilot": "pilot", "diagnostic": "diagnostics", "formal": "campaigns"}
IDENTITY_KEYS = ("mode", "binary_sha256", "build_variant_id", "source_rev", "source_tree_sha256",
                 "plan_sha256", "e2a_plan_sha256", "order_sha256", "order_seed", "platform_id",
                 "input_seed", "e0_group_id", "cpu_map")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def plan_for_block(block, main_plan, e2a_plan):
    return e2a_plan if block == "e2a" else main_plan


def campaign_identity(mode, bench, build_info, main_plan, e2a_plan, order, platform_json, input_seed,
                      e0_group_id, cpu_map, order_seed=None):
    plat_id = None
    if platform_json:
        with open(platform_json) as f:
            plat_id = json.load(f).get("platform_id")
    return {"mode": mode, "binary_sha256": sha256_file(bench),
            "build_variant_id": build_info.get("build_variant_id"), "source_rev": build_info.get("source_rev"),
            "source_tree_sha256": build_info.get("source_tree_sha256"),
            "plan_sha256": sha256_file(main_plan), "e2a_plan_sha256": sha256_file(e2a_plan),
            "order_sha256": sha256_file(order) if order else None,
            "order_seed": str(order_seed) if order_seed not in (None, "") else None, "platform_id": plat_id,
            "input_seed": str(input_seed), "e0_group_id": e0_group_id or None, "cpu_map": cpu_map or ""}


def identity_mismatches(existing, ident):
    return ["%s: campaign.json has %r, this invocation %r" % (k, existing.get(k), ident.get(k))
            for k in IDENTITY_KEYS if existing.get(k) != ident.get(k)]


def formal_params(art, root, bench, a):
    return {"artifacts_root": art, "source_root": root, "bench": bench,
            "build_info": os.path.join(a.build_dir, "build_info.json"), "e0_report": a.e0_report,
            "e0_group_id": a.e0_group_id, "plans": [(a.plan, None), (a.e2a_plan, None)],
            "order": a.order, "order_seed": a.order_seed, "platform_json": a.platform_json, "cpu_map": a.cpu_map}


def session_check(root, bench, ident, plan, is_e2a, order, git_status=None):
    """M1-R2 L1/L3: light per-session consistency check (no source-tree re-hash, no E0 re-parse).
    `git_status` may be injected by tests; otherwise `git status --porcelain` of the checkout."""
    fails = []
    if sha256_file(bench) != ident["binary_sha256"]:
        fails.append("bench SHA-256 changed since the campaign preflight")
    want = ident["e2a_plan_sha256"] if is_e2a else ident["plan_sha256"]
    if sha256_file(plan) != want:
        fails.append("plan %s changed since the campaign preflight" % plan)
    if (sha256_file(order) if order else None) != ident["order_sha256"]:
        fails.append("order changed since the campaign preflight")
    if git_status is None:
        r = check_source_clean._git(root, "status", "--porcelain=v1", "--untracked-files=all")
        git_status = r.stdout if r.returncode == 0 else None
    if git_status is None:
        fails.append("git status failed: cleanliness cannot be confirmed")
    elif git_status.strip():
        fails.append("working tree became dirty since the campaign preflight")
    return fails



def main(argv=None):
    root = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--mode", required=True, choices=sorted(MODE_DIR))
    ap.add_argument("--artifacts-root", required=True)
    ap.add_argument("--campaign-id", required=True)
    ap.add_argument("--build-dir", required=True, help="build/<preset> containing bin/cpulp_bench")
    ap.add_argument("--plan", default=os.path.join(root, "configs", "generated", "main_matrix_v1.tsv"))
    ap.add_argument("--e2a-plan", default=os.path.join(root, "configs", "generated", "e2a_cells_v1.tsv"))
    ap.add_argument("--order", default=None, help="order TSV (make_order.py); required for --mode formal")
    ap.add_argument("--order-seed", default=None, help="seed the order was generated with; required for formal")
    ap.add_argument("--blocks", required=True, help="comma-separated process blocks, e.g. q-m8,up-m1,e2a")
    ap.add_argument("--replicate-id", default="r1")
    ap.add_argument("--input-seed", default="1")
    ap.add_argument("--cpu-map", default="")
    ap.add_argument("--e0-report", default=None)
    ap.add_argument("--e0-group-id", default="")
    ap.add_argument("--platform-json", default=None)
    a = ap.parse_args(argv)

    err = check_source_clean.check_artifacts_root(a.artifacts_root, root)
    if err:
        print("REJECT %s" % err)
        return 2
    art = os.path.realpath(a.artifacts_root)
    bench = os.path.join(os.path.realpath(a.build_dir), "bin", "cpulp_bench")
    out_dir = os.path.join(art, MODE_DIR[a.mode], a.campaign_id)
    blocks = [b for b in a.blocks.split(",") if b]
    formal = a.mode == "formal"
    info = []
    if formal:   # the one full preflight of this invocation (M1-R2 L1)
        fails = formal_preflight.check(formal_params(art, root, bench, a), info=info)
        for i in info:
            print("INFO %s" % i)
        if fails:
            for f in fails:
                print("REJECT formal: %s" % f)
            return 2
    try:
        with open(os.path.join(a.build_dir, "build_info.json")) as f:
            build_info = json.load(f)
        ident = campaign_identity(a.mode, bench, build_info, a.plan, a.e2a_plan, a.order, a.platform_json,
                                  a.input_seed, a.e0_group_id, a.cpu_map, a.order_seed)
    except (OSError, ValueError) as e:
        print("REJECT cannot establish campaign identity: %s" % e)
        return 2
    campaign_json = os.path.join(out_dir, "campaign.json")
    order_copy = os.path.join(out_dir, "order.tsv")
    if os.path.exists(campaign_json):
        with open(campaign_json) as f:
            existing = json.load(f)
        bad = identity_mismatches(existing, ident)
        if bad:
            for b in bad:
                print("REJECT campaign %s identity changed: %s" % (a.campaign_id, b))
            return 2
    else:
        os.makedirs(out_dir, exist_ok=True)
        if a.order:   # M1-R2 L4: the campaign keeps its own copy of the order
            shutil.copyfile(a.order, order_copy)
        rec = dict(ident, campaign_id=a.campaign_id, build_dir=os.path.realpath(a.build_dir),
                   plan=os.path.realpath(a.plan), e2a_plan=os.path.realpath(a.e2a_plan),
                   order=order_copy if a.order else None,
                   order_validation=("make_order.validate_order OK; equals make_order output for the seed"
                                     if formal else None),
                   created_utc=datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"))
        with open(campaign_json, "x") as f:
            json.dump(rec, f, indent=2, sort_keys=True)
            f.write("\n")
    order = order_copy if a.order else None
    auth_id = None
    if formal:
        auth_id = uuid.uuid4().hex
        os.makedirs(os.path.join(out_dir, "authorizations"), exist_ok=True)
        with open(os.path.join(out_dir, "authorizations", auth_id + ".json"), "x") as f:
            json.dump({"formal_authorization_id": auth_id, "preflight": "PASS", "campaign_id": a.campaign_id,
                       "binary_sha256": ident["binary_sha256"], "blocks": blocks, "replicate_id": a.replicate_id,
                       "e0_report": os.path.realpath(a.e0_report), "e0_report_sha256": sha256_file(a.e0_report),
                       "e0_group_id": a.e0_group_id, "notes": info,
                       "checked_utc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ")},
                      f, indent=2, sort_keys=True)
            f.write("\n")
    index_path = os.path.join(out_dir, "artifact_index.jsonl")
    results = []
    for block in blocks:
        plan = plan_for_block(block, a.plan, a.e2a_plan)
        if formal:   # light per-session check (M1-R2 L1)
            fails = session_check(root, bench, ident, plan, block == "e2a", order)
            if fails:
                for f in fails:
                    print("REJECT formal before session %s: %s" % (block, f))
                return 2
        plan_sha = sha256_file(plan)
        if plan_sha != (ident["e2a_plan_sha256"] if block == "e2a" else ident["plan_sha256"]):
            print("REJECT plan %s changed during the campaign run" % plan)
            return 2
        session = "%s-%s-%s" % (a.campaign_id, a.replicate_id, block)
        cmd = [bench, "--mode", a.mode, "--artifacts-root", art, "--output-dir", out_dir,
               "--plan", plan, "--block", block, "--session-id", session, "--campaign-id", a.campaign_id,
               "--replicate-id", a.replicate_id, "--input-seed", a.input_seed, "--cpu-map", a.cpu_map,
               "--binary-sha256", ident["binary_sha256"], "--build-info", os.path.join(a.build_dir, "build_info.json"),
               "--source-rev", str(build_info.get("source_rev")),
               "--build-variant-id", str(build_info.get("build_variant_id")),
               # day_id from the actual local start date (04 §5.2); time windows are not yet defined
               # (DF-09), so time_window_id stays empty and the manifest lists it as unknown.
               "--day-id", datetime.datetime.now().strftime("%Y-%m-%d")]
        if order:
            cmd += ["--order", order]
        if a.order_seed:
            cmd += ["--order-seed", str(a.order_seed)]
        if auth_id:
            cmd += ["--formal-authorization", auth_id]
        if a.e0_report:
            cmd += ["--e0-report", a.e0_report]
        if a.e0_group_id:
            cmd += ["--e0-group-id", a.e0_group_id]
        if a.platform_json:
            cmd += ["--platform-json", a.platform_json]
        rc = subprocess.call(cmd)
        status = {0: "complete", 77: "not_run", 1: "invalid", 2: "rejected"}.get(rc, "error_%d" % rc)
        produced = []
        for sub, ext in (("raw", ".csv"), ("manifests", ".json"), ("placement", ".jsonl")):
            path = os.path.join(out_dir, sub, session + ext)
            if os.path.isfile(path):
                produced.append({"session_id": session, "path": os.path.relpath(path, out_dir),
                                 "bytes": os.path.getsize(path), "sha256": sha256_file(path),
                                 "plan": os.path.realpath(plan), "plan_sha256": plan_sha,
                                 "exit_code": rc, "status": status,
                                 "written_utc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ")})
        with open(index_path, "a") as f:
            for rec in produced:
                f.write(json.dumps(rec, sort_keys=True) + "\n")
        results.append((session, rc, status))
        print("session %s exit=%d status=%s files=%d plan_sha256=%s" % (session, rc, status, len(produced), plan_sha[:16]))
    return 0 if all(r[1] == 0 for r in results) else (77 if all(r[1] == 77 for r in results) else 1)


if __name__ == "__main__":
    sys.exit(main())
