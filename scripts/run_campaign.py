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
import fcntl  # noqa: E402
import re  # noqa: E402
import tempfile  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import check_source_clean  # noqa: E402
import formal_preflight  # noqa: E402
import capture_platform  # noqa: E402

MODE_DIR = {"e0": "e0-runs", "pilot": "pilot", "diagnostic": "diagnostics", "formal": "campaigns"}
IDENTITY_KEYS = ("mode", "binary_sha256", "build_variant_id", "source_rev", "source_tree_sha256",
                 "plan_sha256", "e2a_plan_sha256", "order_sha256", "order_seed", "platform_id",
                 "input_seed", "input_seed_scheme", "bootstrap_seed",
                 "e0_group_id", "cpu_map")


DEFAULT_BOOTSTRAP_SEED = 42
INPUT_SEED_SCHEME = "cpulp-input-v2"


def parse_u64(value):
    if not value or not value.isascii() or not value.isdecimal():
        raise argparse.ArgumentTypeError(
            "seed must be an unsigned decimal integer"
        )

    number = int(value)

    if not 0 <= number <= (1 << 64) - 1:
        raise argparse.ArgumentTypeError(
            "seed is outside uint64 range"
        )

    return number


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


SESSION_ARTIFACTS = (
    ("raw", ".csv"),
    ("manifests", ".json"),
    ("placement", ".jsonl"),
)


def safe_id(value):
    return re.fullmatch(
        r"[A-Za-z0-9][A-Za-z0-9_.-]*", value
    ) is not None


def cpu_map_identity(cpu_map):
    tokens = cpu_map.split(",")

    if not all(
        t.isascii() and t.isdecimal()
        for t in tokens
    ):
        raise ValueError("invalid CPU map syntax")

    cpus = [int(t) for t in tokens]

    if len(cpus) > 64 or len(set(cpus)) != len(cpus):
        raise ValueError("invalid CPU map size or duplicate CPU")

    # Preserve participant order: cpu[0] is the caller.
    canonical = ",".join(str(cpu) for cpu in cpus)

    digest = hashlib.sha256(
        canonical.encode("ascii")
    ).hexdigest()

    return "cpumap-" + digest[:16]


def check_session_targets(out_dir, sessions):
    """Reject existing artifacts and indexed sessions before launching."""
    errors = []
    target = set(sessions)

    if len(target) != len(sessions):
        errors.append("duplicate session targets")

    for sid in sessions:
        for sub, ext in SESSION_ARTIFACTS:
            path = os.path.join(out_dir, sub, sid + ext)

            if os.path.lexists(path):
                errors.append("session artifact already exists: " + path)

    index_path = os.path.join(out_dir, "artifact_index.jsonl")

    if os.path.isfile(index_path):
        with open(index_path, encoding="utf-8") as f:
            for line_number, line in enumerate(f, 1):
                if not line.strip():
                    continue

                rec = json.loads(line)

                if not isinstance(rec, dict):
                    raise ValueError(
                        f"invalid artifact index line {line_number}"
                    )

                if rec.get("session_id") in target:
                    errors.append(
                        "session already indexed: " + rec["session_id"]
                    )

    return errors


def replicate_for_block(replicate, block, strict=False):
    matched = re.fullmatch(r"[rb]([1-6])", replicate)

    if matched is None:
        if strict:
            raise ValueError(
                "ordered sessions require r1..r6 or b1..b6"
            )

        return replicate

    prefix = "b" if block == "e2a" else "r"

    return prefix + matched.group(1)


def plan_for_block(block, main_plan, e2a_plan):
    return e2a_plan if block == "e2a" else main_plan


def campaign_identity(mode, bench, build_info, main_plan, e2a_plan, order, platform_json, input_seed,
                      e0_group_id, cpu_map, order_seed=None,
                      bootstrap_seed=DEFAULT_BOOTSTRAP_SEED):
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
            "input_seed": str(input_seed),
            "input_seed_scheme": INPUT_SEED_SCHEME,
            "bootstrap_seed": int(bootstrap_seed),
            "e0_group_id": e0_group_id or None,
            "cpu_map": cpu_map or ""}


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
    ap.add_argument("--input-seed", type=parse_u64, default=1)
    ap.add_argument(
        "--bootstrap-seed", type=parse_u64,
        default=DEFAULT_BOOTSTRAP_SEED,
        help="session-block bootstrap seed, frozen in campaign.json"
    )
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

    blocks = a.blocks.split(",")

    if (
        not safe_id(a.campaign_id)
        or not safe_id(a.replicate_id)
        or not all(safe_id(b) for b in blocks)
        or len(set(blocks)) != len(blocks)
    ):
        print("REJECT invalid IDs or duplicate/empty blocks")
        return 2

    lock_dir = os.path.join(art, ".campaign-locks")

    try:
        os.makedirs(lock_dir, exist_ok=True)

        lock_path = os.path.join(
            lock_dir, a.mode + "-" + a.campaign_id + ".lock"
        )

        with open(lock_path, "a") as lock:
            try:
                fcntl.flock(
                    lock.fileno(),
                    fcntl.LOCK_EX | fcntl.LOCK_NB
                )
            except BlockingIOError:
                print("REJECT campaign is already running")
                return 2

            # Formal retains the existing frozen-platform preflight.
            if a.mode == "formal":
                return run_locked(a, root, art)

            # Pilot/e0/diagnostic: use an actual platform snapshot.
            current = capture_platform.capture()

            if a.platform_json:
                with open(a.platform_json, encoding="utf-8") as f:
                    supplied = json.load(f)

                if (
                    supplied.get("platform_id")
                    != capture_platform.platform_id_of(supplied)
                    or supplied.get("platform_id")
                    != current["platform_id"]
                ):
                    print("REJECT supplied platform does not match current")
                    return 2

            with tempfile.TemporaryDirectory(
                prefix="cpulp-platform-", dir=art
            ) as tmp:
                a.platform_json = os.path.join(tmp, "platform.json")

                with open(a.platform_json, "x", encoding="utf-8") as f:
                    json.dump(current, f, indent=2, sort_keys=True)
                    f.write("\n")

                return run_locked(a, root, art)

    except (OSError, ValueError) as e:
        print("REJECT campaign infrastructure: %s" % e)
        return 2


def run_locked(a, root, art):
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
                                  a.input_seed, a.e0_group_id, a.cpu_map,
                                  a.order_seed, a.bootstrap_seed)
    except (OSError, ValueError) as e:
        print("REJECT cannot establish campaign identity: %s" % e)
        return 2
    replicates = {
        block: replicate_for_block(
            a.replicate_id,
            block,
            strict=formal or bool(a.order)
        )
        for block in blocks
    }

    sessions = [
        "%s-%s-%s" % (
            a.campaign_id, replicates[block], block
        )
        for block in blocks
    ]

    target_errors = check_session_targets(out_dir, sessions)

    if target_errors:
        for error in target_errors:
            print("REJECT " + error)
        return 2

    cpu_map_id = cpu_map_identity(a.cpu_map)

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

    if order is not None:
        if (
            not os.path.isfile(order)
            or sha256_file(order) != ident["order_sha256"]
        ):
            print("REJECT campaign order copy is missing or changed")
            return 2

    auth_id = None
    if formal:
        auth_id = uuid.uuid4().hex
        os.makedirs(os.path.join(out_dir, "authorizations"), exist_ok=True)
        with open(os.path.join(out_dir, "authorizations", auth_id + ".json"), "x") as f:
            json.dump({"formal_authorization_id": auth_id, "preflight": "PASS", "campaign_id": a.campaign_id,
                       "binary_sha256": ident["binary_sha256"],
                       "blocks": blocks,
                       "replicate_id": a.replicate_id,
                       "session_ids": sessions,
                       "replicate_by_block": replicates,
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
        replicate = replicates[block]
        session = "%s-%s-%s" % (
            a.campaign_id, replicate, block
        )
        # DF-09: classify the actual session launch time in UTC+8.
        launch = datetime.datetime.now(
            datetime.timezone(datetime.timedelta(hours=8))
        )
        window = ("night", "morning", "afternoon", "evening")[launch.hour // 6]

        cmd = [bench, "--mode", a.mode, "--artifacts-root", art, "--output-dir", out_dir,
               "--plan", plan, "--block", block, "--session-id", session, "--campaign-id", a.campaign_id,
               "--replicate-id", replicate, "--input-seed", str(a.input_seed), "--cpu-map", a.cpu_map,
               "--cpu-map-id", cpu_map_id,
               "--binary-sha256", ident["binary_sha256"], "--build-info", os.path.join(a.build_dir, "build_info.json"),
               "--source-rev", str(build_info.get("source_rev")),
               "--build-variant-id", str(build_info.get("build_variant_id")),
               "--day-id", launch.strftime("%Y-%m-%d"),
               "--time-window-id", window]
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

        if rc == 0:
            missing = [
                os.path.join(sub, session + ext)
                for sub, ext in SESSION_ARTIFACTS
                if not os.path.isfile(
                    os.path.join(out_dir, sub, session + ext)
                )
            ]

            if missing:
                print(
                    "ERROR successful process has missing artifacts: "
                    + ", ".join(missing)
                )
                rc = 1

        status = {0: "complete", 77: "not_run", 1: "invalid", 2: "rejected"}.get(rc, "error_%d" % rc)
        produced = []
        for sub, ext in SESSION_ARTIFACTS:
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
