#!/usr/bin/env python3
"""Infrastructure negative / positive tests of M1-R1 (F01-F06, N01) and M1-R2 (L1, L3, L4).
Owner: A (WP-0 Starter).
Stdlib only. NOT E0 cases: IDs are SUPPORT-*, label `support`, no case result record is written
and e0_gate.py never sees them, so the 119-ID E0 registry is unchanged.

  infra_cases.py --case SUPPORT-... --variant <preset> --build-dir <build>

Uses the py_cases.py driver (PASS 0 / FAIL 1 / NOT_RUN 77, 0 checks = FAIL). Every negative test
has a positive control on the same input. Positive formal-authorization results that rely on a
synthetic completed E0 group are FIXTURE PASS only: they prove the checker accepts complete
evidence, never that any genuine E0 group passed.
"""
import sys

sys.dont_write_bytecode = True

import csv  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import shutil  # noqa: E402
import subprocess  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import py_cases as pc  # noqa: E402
from py_cases import SRC, Synth, case, clean_source, py, sha256_file  # noqa: E402

import capture_platform  # noqa: E402  (scripts/ is on sys.path via py_cases)
import formal_preflight  # noqa: E402
import make_order  # noqa: E402

MAIN = os.path.join(SRC, "configs", "generated", "main_matrix_v1.tsv")
E2A = os.path.join(SRC, "configs", "generated", "e2a_cells_v1.tsv")


def bench_path(c):
    return os.path.join(c.build_dir, "bin", "cpulp_bench")


def run(cmd):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    return r.returncode, r.stdout


def bench(c, *args):
    return run([bench_path(c)] + list(args))


def files_under(path):
    n = 0
    for _, _, files in os.walk(path):
        n += len(files)
    return n


def write_order(c, art):
    out = os.path.join(art, "order_test.tsv")
    with open(out, "w", newline="") as f:
        f.write("replicate\tblock\tposition\tconfig_id\n")
        for rep, block, pos, cid in make_order.build_order(MAIN, E2A, 12345):
            f.write("%s\t%s\t%d\t%s\n" % (rep, block, pos, cid))
    return out


def order_lines(path):
    with open(path) as f:
        return f.read().split("\n")[:-1]


def write_lines(path, lines):
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    return path


def plan_rows(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def default_cpu_map():
    allowed = sorted(os.sched_getaffinity(0))
    return ",".join(str(cpu) for cpu in allowed[:64])


def session_args(art, out, plan, block, session, replicate):
    return ["--artifacts-root", art, "--output-dir", out,
            "--plan", plan, "--block", block,
            "--session-id", session, "--replicate-id", replicate,
            "--cpu-map", default_cpu_map()]


def build_info(c):
    with open(os.path.join(c.build_dir, "build_info.json")) as f:
        return json.load(f)

def check_complete_session(c, out_dir, session_id):
    manifest_path = os.path.join(
        out_dir, "manifests", session_id + ".json"
    )

    raw_path = os.path.join(
        out_dir, "raw", session_id + ".csv"
    )

    exists = (
        os.path.isfile(manifest_path)
        and os.path.isfile(raw_path)
    )

    c.check(
        exists,
        "%s: manifest and raw CSV exist" % session_id
    )

    if not exists:
        return []

    with open(manifest_path) as f:
        man = json.load(f)

    c.check(
        man.get("session_id") == session_id
        and man.get("mode") == "pilot"
        and man.get("session_status") == "complete"
        and man.get("exit_code") == 0,
        "%s: complete pilot manifest" % session_id
    )

    c.check(
        man.get("formal_authorization_id", "missing") is None,
        "%s: pilot has no formal authorization" % session_id
    )

    with open(raw_path, newline="") as f:
        rows = list(csv.DictReader(f))

    c.check(
        bool(rows) and all(
            r["session_id"] == session_id
            and r["mode"] == "pilot"
            and r["status"] == "valid"
            and r["error_code"] == "ok"
            for r in rows
        ),
        "%s: non-empty, valid pilot rows" % session_id
    )

    rc, out = py("validate_raw.py", raw_path)

    c.check(
        rc == 0,
        "%s: raw_v1 validation passed: %s"
        % (session_id, out[-200:])
    )

    return rows


# ------------------------------------------------------------------ F01 formal entry
@case("SUPPORT-FORMAL-01")
def formal01(c):
    """M1-R2 L1: cpulp_bench runs no Python preflight and certifies nothing. A direct --mode formal
    without a campaign authorization is unsupported (exit 2, no artifact); a forged E0 report is
    rejected by the campaign entry before any campaign directory exists."""
    art = c.tmp("art")
    order = write_order(c, art)
    out = os.path.join(art, "campaigns", "f01")
    common = session_args(art, out, MAIN, "q-m8", "f01-r1-q-m8", "r1") + ["--order", order, "--campaign-id", "f01"]
    rc, text = bench(c, "--mode", "formal", *common)
    print(text)
    c.check(rc == 2 and "direct --mode formal is unsupported" in text, "direct formal without authorization: exit 2 (got %d)" % rc)
    c.check("FORMAL PREFLIGHT" not in text, "cpulp_bench started no Python preflight")
    c.check(not os.path.exists(out), "direct formal: no session artifact")
    with open(bench_path(c), "rb") as f:
        blob = f.read()
    c.check(b"formal_preflight.py" not in blob and b"preflight_hashes" not in blob,
            "cpulp_bench binary carries no preflight script path or pinned script hashes")
    # Forged minimal E0 report through the campaign entry (the formal authority).
    self_sha = bench(c, "--print-self-sha256")[1].strip()
    gid = "e0-minimal-20000101-1"
    os.makedirs(os.path.join(art, "e0", gid))
    report = os.path.join(art, "e0", gid, "e0_report.json")
    with open(report, "w") as f:
        json.dump({"gate": "PASS", "e0_group_id": gid, "candidate": {"binary_sha256": self_sha}}, f)
    plat = os.path.join(art, "platform.json")
    with open(plat, "w") as f:
        json.dump(dict(capture_platform.capture(), frozen=True), f)
    rc, text = py("run_campaign.py", "--mode", "formal", "--artifacts-root", art, "--campaign-id", "forged",
                  "--build-dir", c.build_dir, "--blocks", "q-m8", "--order", order, "--order-seed", "12345",
                  "--cpu-map", "0,1,2,3,4,5,6,7", "--platform-json", plat, "--e0-report", report, "--e0-group-id", gid)
    c.check(rc == 2 and "E0 evidence incomplete" in text and "case_records" in text,
            "run_campaign.py formal with a forged minimal report: exit 2, evidence named (got %d)" % rc)
    c.check(not os.path.exists(os.path.join(art, "campaigns", "forged")), "forged report: no campaign directory")
    # Positive control: the same session arguments in pilot mode create the session files.
    pout = os.path.join(art, "pilot", "f01")
    rc, text = bench(c, "--mode", "pilot", *session_args(art, pout, MAIN, "q-m8", "f01p-r1-q-m8", "r1"), "--order", order)
    c.check(
        rc == 0,
        "positive control: pilot session completes "
        "(exit 0, got %d)" % rc
    )

    check_complete_session(
        c,
        pout,
        "f01p-r1-q-m8"
    )


@case("SUPPORT-FORMAL-02")
def formal02(c):
    """formal_preflight.check(): FIXTURE PASS for a complete synthetic group; incomplete or
    tampered evidence rejected."""
    s = Synth(c.tmp("ok"), clean_source())
    fails = s.preflight()
    c.check(fails == [], "FIXTURE PASS (not a genuine E0 PASS): complete synthetic group authorized (%s)" % fails[:3])
    # Minimal report at the right place.
    s = Synth(c.tmp("min"), clean_source())
    gid = "e0-%s-20000101-1" % s.state["source_rev"][:12]
    rdir = os.path.join(s.art, "e0", gid)
    os.makedirs(rdir)
    rp = os.path.join(rdir, "e0_report.json")
    with open(rp, "w") as f:
        json.dump({"gate": "PASS", "e0_group_id": gid, "candidate": {"binary_sha256": sha256_file(s.bench())}}, f)
    p, frozen = s.preflight_params(report_path=rp, group_id=gid)
    fails = s.preflight(p, frozen)
    c.check(any("E0 evidence incomplete" in f for f in fails), "minimal report: evidence incomplete")
    c.check(any("case_records" in f for f in fails), "minimal report: no case_records digest map")
    c.check(any("schema_version" in f for f in fails), "minimal report: wrong schema")
    # Tampered case record after the group was written.
    s = Synth(c.tmp("tamper"), clean_source())
    p, frozen = s.preflight_params()
    rec = os.path.join(os.path.dirname(p["e0_report"]), "cases", "dev-debug", "E0-U-SYN-01.dev-debug.json")
    with open(rec) as f:
        data = json.load(f)
    data["checks_executed"] = 4
    with open(rec, "w") as f:
        json.dump(data, f)
    fails = s.preflight(p, frozen)
    c.check(any("SHA-256 != report.case_records" in f for f in fails), "edited case record rejected")
    # Report copied outside <art>/e0/<gid>/.
    s = Synth(c.tmp("moved"), clean_source())
    p, frozen = s.preflight_params()
    moved = os.path.join(s.art, "moved_report.json")
    shutil.copy(p["e0_report"], moved)
    p["e0_report"] = moved
    fails = s.preflight(p, frozen)
    c.check(any("is not <artifacts-root>/e0/<e0_group_id>/e0_report.json" in f for f in fails), "report location enforced")
    # A FAIL group (missing record) cannot authorize even if someone flips the gate field.
    s = Synth(c.tmp("flip"), clean_source())
    os.remove(s.record_path("E0-U-SYN-02", "release-portable"))
    report, records = s.evaluate()
    c.check(report["gate"] == "FAIL", "control: group with a missing record is FAIL")
    report["gate"] = "PASS"
    rp, _ = s.write_group(report, records)
    p, frozen = s.preflight_params(report_path=rp, group_id=report["e0_group_id"])
    fails = s.preflight(p, frozen)
    c.check(any("failures is not an empty list" in f for f in fails), "flipped gate with failures rejected")
    c.check(any("E0 evidence incomplete" in f for f in fails), "flipped gate: missing PASS entry rejected")
    # Wrong group id argument.
    s = Synth(c.tmp("gid"), clean_source())
    p, frozen = s.preflight_params()
    p["e0_group_id"] = "e0-other"
    c.check(any("--e0-group-id" in f for f in s.preflight(p, frozen)), "--e0-group-id mismatch rejected")
    # M1-R2 L3: a docs-only commit (new source_rev, same source_tree_sha256) does not invalidate E0.
    s = Synth(c.tmp("docsrev"), clean_source())
    p, frozen = s.preflight_params()
    info = []
    fails = s.preflight(p, frozen, state=dict(s.state, source_rev="c" * 40), info=info)
    c.check(fails == [], "FIXTURE PASS: new source_rev with the same source_tree_sha256 accepted (%s)" % fails[:2])
    c.check(any("provenance only" in i for i in info), "the source_rev difference is recorded as informational")
    fails = s.preflight(p, frozen, state=dict(s.state, source_rev="c" * 40, source_tree_sha256="e" * 64))
    c.check(any("source_tree_sha256" in f for f in fails), "implementation digest change rejected")
    # Missing E0, wrong candidate binary, wrong plan, wrong order seed.
    c.check(any("E0 report not provided" in f for f in s.preflight(dict(p, e0_report=None), frozen)), "missing E0 rejected")
    other = write_lines(os.path.join(s.base, "other_plan.tsv"), order_lines(p["plans"][0][0])[:-1])
    c.check(any("!= frozen main / E2a matrix value" in f for f in s.preflight(dict(p, plans=[(other, None)]), frozen)),
            "plan not equal to the frozen matrix rejected")
    c.check(any("is not make_order.py's output for seed 8" in f for f in s.preflight(dict(p, order_seed=8), frozen)),
            "order that does not match its seed rejected")
    c.check(any("order seed not provided" in f for f in s.preflight(dict(p, order_seed=None), frozen)),
            "order without seed rejected")
    with open(s.bench(), "a") as f:
        f.write("rebuilt\n")
    fails = s.preflight(p, frozen)
    c.check(any("candidate.binary_sha256 != sha256" in f for f in fails), "wrong candidate binary rejected")


@case("SUPPORT-FORMAL-03")
def formal03(c):
    """M1-R2 L1/L4 run_campaign.py flow (FIXTURE group; bench calls replaced by a recorder): one full
    preflight per invocation, a light check per session, one authorization id for all sessions,
    the order copied into the campaign, resume with another order refused."""
    import run_campaign
    s = Synth(c.tmp("rc"), clean_source())
    p, frozen = s.preflight_params()
    main_tsv, e2a_tsv = p["main_tsv"], p["e2a_tsv"]
    bdir = s.builds["release-portable"][0]
    counts = {"check": 0, "session": 0}
    cmds = []
    orig_check, orig_sc, orig_call = run_campaign.formal_preflight.check, run_campaign.session_check, run_campaign.subprocess.call

    def fake_check(params, info=None, **kw):       # the real check, on the FIXTURE group
        counts["check"] += 1
        return orig_check(p, source_state=s.state, frozen=frozen, current_platform=s.platform, info=info)

    def fake_session(root, bench_, ident, plan, is_e2a, order, git_status=None):
        counts["session"] += 1
        return orig_sc(root, bench_, ident, plan, is_e2a, order, git_status="")   # FIXTURE: clean tree

    def fake_call(cmd):
        cmds.append(cmd)
        return 77

    def argv(cid, seed="7", order=p["order"]):
        return ["--mode", "formal", "--artifacts-root", s.art, "--campaign-id", cid, "--build-dir", bdir,
                "--plan", main_tsv, "--e2a-plan", e2a_tsv, "--order", order, "--order-seed", seed,
                "--blocks", "q-m8,up-m1,e2a", "--cpu-map", "0,1,2,3,4,5,6,7", "--platform-json", p["platform_json"],
                "--e0-report", p["e0_report"], "--e0-group-id", p["e0_group_id"]]
    run_campaign.formal_preflight.check, run_campaign.session_check, run_campaign.subprocess.call = fake_check, fake_session, fake_call
    try:
        rc = run_campaign.main(argv("c3"))
        c.check(rc == 77, "3 sessions launched (recorder returns 77; got %d)" % rc)
        c.check(counts == {"check": 1, "session": 3}, "1 full preflight + 3 light session checks (%s)" % counts)
        cdir = os.path.join(s.art, "campaigns", "c3")
        ids = {cmd[cmd.index("--formal-authorization") + 1] for cmd in cmds}
        c.check(len(cmds) == 3 and len(ids) == 1, "one authorization id passed to all 3 sessions")
        routed = {
            cmd[cmd.index("--block") + 1]:
                cmd[cmd.index("--replicate-id") + 1]
            for cmd in cmds
        }

        c.check(
            routed == {
                "q-m8": "r1",
                "up-m1": "r1",
                "e2a": "b1",
            },
            "formal routing uses r1 for main and b1 for E2a"
        )

        launched_sessions = {
            cmd[cmd.index("--session-id") + 1]
            for cmd in cmds
        }

        c.check(
            launched_sessions == {
                "c3-r1-q-m8",
                "c3-r1-up-m1",
                "c3-b1-e2a",
            },
            "formal session IDs match routed replicate IDs"
        )

        aid = ids.pop()
        with open(os.path.join(cdir, "authorizations", aid + ".json")) as f:
            auth = json.load(f)
        c.check(auth["preflight"] == "PASS" and auth["binary_sha256"] == sha256_file(s.bench()), "authorization record PASS")
        c.check(
            set(auth.get("session_ids", []))
                == launched_sessions,
            "authorization covers exactly the launched sessions"
        )

        c.check(
            auth.get("replicate_by_block") == routed,
            "authorization records actual replicate routing"
        )

        copy = os.path.join(cdir, "order.tsv")
        c.check(all(cmd[cmd.index("--order") + 1] == copy for cmd in cmds) and sha256_file(copy) == sha256_file(p["order"]),
                "sessions use the campaign's own order copy")
        with open(os.path.join(cdir, "campaign.json")) as f:
            cj = json.load(f)
        c.check(cj["order_seed"] == "7" and cj["order_sha256"] == sha256_file(p["order"]) and cj["order_validation"],
                "campaign.json records order seed, hash and validation result")
        # Resume with another order: rejected by identity, no new session.
        other = os.path.join(s.base, "order_other.tsv")
        with open(other, "w") as f:
            f.write(make_order.render_order(main_tsv, e2a_tsv, 8))
        n = len(cmds)
        rc = run_campaign.main(argv("c3", seed="8", order=other))
        c.check(rc == 2 and len(cmds) == n, "resume with a different order / seed: exit 2, no session")
        # A failing preflight creates nothing.
        run_campaign.formal_preflight.check = lambda params, info=None, **kw: ["FIXTURE failure"]
        rc = run_campaign.main(argv("c4"))
        c.check(rc == 2 and not os.path.exists(os.path.join(s.art, "campaigns", "c4")), "failed preflight: no campaign directory")
    finally:
        run_campaign.formal_preflight.check, run_campaign.session_check, run_campaign.subprocess.call = orig_check, orig_sc, orig_call
    # session_check negatives (no re-hash of the source tree, no E0 re-parse).
    ident = cj
    base = (SRC, s.bench(), ident, main_tsv, False, copy)
    c.check(orig_sc(*base, git_status="") == [], "session_check: unchanged identity, clean tree -> OK")
    c.check(any("dirty" in f for f in orig_sc(*base, git_status="?? new_file\n")), "session_check: dirty tree rejected")
    with open(copy, "a") as f:
        f.write("r1\tq-m8\t99\tsyn-a\n")
    c.check(any("order changed" in f for f in orig_sc(*base, git_status="")), "session_check: changed order rejected")
    with open(s.bench(), "a") as f:
        f.write("x")
    c.check(any("bench SHA-256 changed" in f for f in orig_sc(*base, git_status="")), "session_check: changed bench rejected")


@case("SUPPORT-IMPORT-01")
def import01(c):
    """import_results.py is where formal status is validated (M1-R2 L1) and where a formal
    import must contain complete, valid sessions (M1-R2 P1). Formal campaign directories here
    are FIXTURES: an accepted one is a FIXTURE PASS of the importer, never a genuine formal result."""
    art = c.tmp("art")
    bsha, psha, esha, osha = "b" * 64, sha256_file(MAIN), sha256_file(E2A), "0" * 64

    def make(name, mode="formal", man_mode="formal", auth=None, aid="A1", bin_sha=bsha, sessions=("s1",),
             man_status="complete", exit_code=0, rows=None, index_files=("raw", "manifests", "placement")):
        """One complete, valid formal session per entry of `sessions` unless a parameter breaks it."""
        d = os.path.join(art, "campaigns", name)
        os.makedirs(os.path.join(d, "manifests"))
        os.makedirs(os.path.join(d, "raw"))
        os.makedirs(os.path.join(d, "placement"))
        with open(os.path.join(d, "campaign.json"), "w") as f:
            json.dump({"campaign_id": name, "mode": mode, "binary_sha256": bsha, "plan_sha256": psha,
                       "e2a_plan_sha256": esha, "order_sha256": osha}, f)
        if auth is not None:
            os.makedirs(os.path.join(d, "authorizations"))
            with open(os.path.join(d, "authorizations", aid + ".json"), "w") as f:
                json.dump(dict({
                    "preflight": "PASS",
                    "campaign_id": name,
                    "binary_sha256": bsha,
                    "formal_authorization_id": aid,
                    "session_ids": list(sessions),
                }, **auth), f)
        status = {0: "complete", 77: "not_run", 1: "invalid"}[exit_code]
        index = []
        for sid in sessions:
            with open(os.path.join(d, "manifests", sid + ".json"), "w") as f:
                json.dump({"mode": man_mode, "session_id": sid, "campaign_id": name, "session_status": man_status,
                           "exit_code": exit_code, "formal_authorization_id": aid, "build": {"binary_sha256": bin_sha},
                           "contracts": {"matrix_sha256": psha, "order_sha256": osha}}, f)
            base = dict(mode=man_mode, campaign_id=name, session_id=sid, binary_sha256=bin_sha)
            data = rows(base) if rows else [pc.raw_row(**base), pc.raw_row(sample_index="1", **base)]
            pc.write_csv(os.path.join(d, "raw", sid + ".csv"), data)
            # Synthetic importer fixture, not actual placement evidence.
            with open(os.path.join(d, "placement", sid + ".jsonl"), "w") as f:
                f.write("{}\\n")

            for sub, ext in (
                ("raw", ".csv"),
                ("manifests", ".json"),
                ("placement", ".jsonl"),
            ):
                if sub in index_files:
                    rel = "%s/%s%s" % (sub, sid, ext)
                    index.append({"session_id": sid, "path": rel, "sha256": sha256_file(os.path.join(d, rel)),
                                  "exit_code": exit_code, "status": status})
        with open(os.path.join(d, "artifact_index.jsonl"), "w") as f:
            for rec in index:
                f.write(json.dumps(rec) + "\n")
        return d

    def imp(d):
        return py("import_results.py", "--from", d, "--to", os.path.join(art, "imported", os.path.basename(d)))
    # Positive: complete synthetic formal session(s).
    rc, out = imp(make("ok", auth={}))
    c.check(rc == 0 and os.path.isfile(os.path.join(art, "imported", "ok", "authorizations", "A1.json")),
            "FIXTURE PASS (importer only, not a genuine formal result): complete formal session imports (%s)" % out.strip()[-160:])
    rc, out = imp(make("ok2", auth={}, sessions=("s1", "s2")))
    c.check(rc == 0, "FIXTURE PASS: two complete formal sessions import (%s)" % out.strip()[-160:])
    # P1 negatives: every one is the positive fixture with exactly one defect.
    rc, out = imp(make("empty", auth={}, sessions=()))
    c.check(rc == 1 and "no indexed session" in out, "formal campaign with an empty index: refused")
    c.check(not os.path.exists(os.path.join(art, "imported", "empty")), "refused import copied nothing")
    rc, out = imp(make("dupraw", auth={}, rows=lambda b: [pc.raw_row(**b), pc.raw_row(**b)]))
    c.check(rc == 1 and "validate_raw" in out and "duplicate key" in out, "raw with a duplicate key: refused")
    rc, out = imp(make("badenum", auth={}, rows=lambda b: [pc.raw_row(status="skipped", **b)]))
    c.check(rc == 1 and "unknown status value 'skipped'" in out, "raw with an unknown enum: refused")
    rc, out = imp(make("norows", auth={}, rows=lambda b: []))
    c.check(rc == 1 and "no data rows" in out, "raw with a header only: refused")
    rc, out = imp(make("otherses", auth={}, rows=lambda b: [pc.raw_row(**dict(b, session_id="zz"))]))
    c.check(rc == 1 and "do not match the session" in out, "raw rows of another session: refused")
    rc, out = imp(make("notrun", auth={}, man_status="not_run", exit_code=77))
    c.check(rc == 1 and "session_status='not_run'" in out and "exit_code=77" in out, "formal not_run session (exit 77): refused")
    rc, out = imp(make("noman", auth={}, index_files=("raw",)))
    c.check(rc == 1 and "needs exactly one" in out, "raw without its manifest in the index: refused")
    rc, out = imp(make(
        "noplacement", auth={},
        index_files=("raw", "manifests")
    ))

    c.check(
        rc == 1 and "needs exactly one" in out,
        "formal session without indexed placement artifact: refused"
    )

    # L1 negatives (authorization), each on an otherwise complete session.
    rc, out = imp(make("noauth"))
    c.check(rc == 1 and "without a campaign authorization record" in out, "formal session without authorization: refused")
    rc, out = imp(make("failauth", auth={"preflight": "FAIL"}))
    c.check(rc == 1 and "is not a PASS record" in out, "authorization not PASS: refused")
    rc, out = imp(make(
        "wrongscope",
        auth={"session_ids": ["another-session"]}
    ))

    c.check(
        rc == 1 and "session not covered by authorization" in out,
        "authorization for another session is refused"
    )

    rc, out = imp(make(
        "wrongaid",
        auth={"formal_authorization_id": "another-auth"}
    ))

    c.check(
        rc == 1 and "authorization ID does not match" in out,
        "authorization record ID mismatch is refused"
    )

    rc, out = imp(make("wrongbin", auth={}, bin_sha="c" * 64))
    c.check(rc == 1 and "binary_sha256 differs" in out, "manifest binary != campaign binary: refused")
    rc, out = imp(make("mixed", mode="pilot"))
    c.check(rc == 1 and "manifest mode 'formal' in a campaign of mode 'pilot'" in out, "formal manifest in a pilot campaign: refused")
    # A real, complete pilot campaign must import.
    rc, out = campaign(c, art, "imp")

    c.check(
        rc == 0,
        "real pilot campaign completes (%d)" % rc
    )

    pilot_dir = os.path.join(art, "pilot", "imp")
    imported_dir = os.path.join(art, "imported", "imp")

    check_complete_session(
        c,
        pilot_dir,
        "imp-r1-q-m8"
    )

    rc, out = py(
        "import_results.py",
        "--from", pilot_dir,
        "--to", imported_dir
    )

    c.check(
        rc == 0 and os.path.isfile(
            os.path.join(imported_dir, "IMPORT_MANIFEST.json")
        ),
        "complete real pilot imports (%s)" % out.strip()[-120:]
    )

    source_raw = os.path.join(
        pilot_dir, "raw", "imp-r1-q-m8.csv"
    )

    imported_raw = os.path.join(
        imported_dir, "raw", "imp-r1-q-m8.csv"
    )

    c.check(
        os.path.isfile(imported_raw)
        and sha256_file(source_raw) == sha256_file(imported_raw),
        "pilot import preserves the original raw CSV bytes"
    )

    # Preserve the original policy test independently of
    # production stubs: pilot NOT_RUN data must not be dropped.
    fixture = make(
        "pilot-notrun",
        mode="pilot",
        man_mode="pilot",
        aid=None,
        man_status="not_run",
        exit_code=77,
        rows=lambda b: [
            pc.raw_row(
                **dict(
                    b,
                    status="not_run",
                    error_code="not_implemented",
                    elapsed_ns="",
                    correctness="not_checked"
                )
            )
        ]
    )

    rc, out = imp(fixture)

    dest = os.path.join(
        art, "imported", "pilot-notrun", "raw", "s1.csv"
    )

    c.check(
        rc == 0 and os.path.isfile(dest),
        "FIXTURE PASS: pilot NOT_RUN session imports"
    )

    if os.path.isfile(dest):
        with open(dest, newline="") as f:
            imported = list(csv.DictReader(f))

        c.check(
            len(imported) == 1
            and imported[0]["status"] == "not_run"
            and imported[0]["error_code"] == "not_implemented",
            "pilot import preserves NOT_RUN rows"
        )


# ------------------------------------------------------------------ F02 platform binding
@case("SUPPORT-PLATFORM-01")
def platform01(c):
    s = Synth(c.tmp("ok"), clean_source())
    r = s.gate()
    c.check(r["gate"] == "PASS" and r["candidate"]["platform_id"] == s.platform["platform_id"],
            "FIXTURE PASS: gate binds candidate.platform_id to the captured candidate platform")
    c.check(s.preflight() == [], "FIXTURE PASS: same platform for E0 group, frozen manifest and this machine")
    r = s.gate(candidate_platform=None)
    c.check(r["gate"] == "FAIL" and r["candidate"]["platform_id"] is None and pc.has(r, "platform binding missing"),
            "gate without --candidate-platform: FAIL, platform_id null")
    other = pc.synthetic_platform(cpu_model="FIXTURE OTHER CPU")
    r = s.gate(current_platform=other)
    c.check(r["gate"] == "FAIL" and pc.has(r, "gate runs on"), "gate run on another machine than the candidate platform: FAIL")
    edited = dict(s.platform, cores="32")
    r = s.gate(candidate_platform=edited)
    c.check(r["gate"] == "FAIL" and pc.has(r, "recomputed"), "edited platform manifest (stale platform_id): FAIL")
    fails = s.preflight(current_platform=other)
    c.check(any("is not the frozen platform" in f for f in fails), "formal on another machine: rejected")
    # E0 group bound to platform A, formal frozen manifest and machine B.
    s = Synth(c.tmp("ab"), clean_source())
    p, frozen = s.preflight_params()           # group written with platform A
    plat_b = pc.synthetic_platform(cpu_model="FIXTURE CPU B")
    with open(p["platform_json"], "w") as f:
        json.dump(plat_b, f)
    fails = s.preflight(p, frozen, current_platform=plat_b)
    c.check(any("E0 ran on another platform" in f for f in fails), "E0 platform != formal platform: rejected")
    c.check(not any("is not the frozen platform" in f for f in fails), "(machine B matches frozen B; only the E0 binding fails)")
    p2, frozen2 = s.preflight_params()
    small = dict(s.platform, allowed_cpus="0-3")
    with open(p2["platform_json"], "w") as f:
        json.dump(small, f)
    fails = s.preflight(p2, frozen2, current_platform=small)
    c.check(any("not inside allowed_cpus" in f for f in fails), "CPU map outside allowed_cpus: rejected")
    bi = build_info(c)
    c.check("platform_id" not in bi, "real build_info.json carries no platform_id (pure compile identity)")
    a, b = capture_platform.capture(), capture_platform.capture()
    c.check(capture_platform.platform_id_of(a) == capture_platform.platform_id_of(b) == a["platform_id"],
            "this machine's platform_id is stable across two captures")


# ------------------------------------------------------------------ F03 campaign identity
def campaign(c, art, cid, *extra, blocks="q-m8", seed="1", cpu_map=None):
    if cpu_map is None:
        cpu_map = default_cpu_map()

    return py("run_campaign.py", "--mode", "pilot",
              "--artifacts-root", art, "--campaign-id", cid,
              "--build-dir", c.build_dir, "--blocks", blocks,
              "--input-seed", seed, "--cpu-map", cpu_map, *extra)


def index_entries(art, cid):
    path = os.path.join(art, "pilot", cid, "artifact_index.jsonl")
    with open(path) as f:
        return [json.loads(l) for l in f if l.strip()]


@case("SUPPORT-CAMPAIGN-01")
def campaign01(c):
    art = c.tmp("art")

    rc, out = campaign(c, art, "c1")

    c.check(
        rc == 0,
        "first pilot session completes (%d)" % rc
    )

    c1_dir = os.path.join(art, "pilot", "c1")

    with open(os.path.join(c1_dir, "campaign.json")) as f:
        seed_manifest = json.load(f)

    c.check(
        seed_manifest.get("bootstrap_seed") == 42,
        "campaign records bootstrap seed"
    )

    c.check(
        seed_manifest.get("input_seed_scheme") == "cpulp-input-v2",
        "campaign records input seed derivation scheme"
    )


    check_complete_session(
        c, c1_dir, "c1-r1-q-m8"
    )

    rc, out = campaign(c, art, "c1", blocks="up-m1")

    c.check(
        rc == 0,
        "consistent append with the same identity accepted "
        "(%d: %s)" % (rc, out[-200:])
    )

    check_complete_session(
        c, c1_dir, "c1-r1-up-m1"
    )

    # F10: a real pilot now carries platform and CPU-map identity.
    import run_campaign

    with open(os.path.join(c1_dir, "campaign.json")) as f:
        campaign_manifest = json.load(f)

    sid = "c1-r1-q-m8"

    with open(os.path.join(c1_dir, "manifests", sid + ".json")) as f:
        session_manifest = json.load(f)

    platform = session_manifest.get("platform") or {}

    c.check(
        bool(platform.get("platform_id"))
        and platform["platform_id"] ==
            campaign_manifest.get("platform_id"),
        "pilot platform identity is recorded and consistent"
    )

    c.check(
        platform.get("platform_id") ==
            capture_platform.platform_id_of(platform),
        "pilot platform identity can be recomputed"
    )

    map_id = run_campaign.cpu_map_identity(default_cpu_map())

    c.check(
        session_manifest["placement"]["cpu_map_id"] == map_id,
        "manifest contains deterministic CPU map ID"
    )

    with open(os.path.join(c1_dir, "raw", sid + ".csv"), newline="") as f:
        raw = list(csv.DictReader(f))

    c.check(
        bool(raw) and all(r["cpu_map_id"] == map_id for r in raw),
        "raw rows and manifest share CPU map ID"
    )

    c.check(
        run_campaign.cpu_map_identity("0,1") !=
            run_campaign.cpu_map_identity("1,0"),
        "CPU map ID preserves participant order"
    )

    # F07: existing targets cannot be launched or re-indexed.
    idx_path = os.path.join(c1_dir, "artifact_index.jsonl")

    with open(idx_path, "rb") as f:
        index_before = f.read()

    for blocks in (
        "q-m8",
        "up-m8,q-m8",
        "up-m8,up-m8",
    ):
        rc, out = campaign(c, art, "c1", blocks=blocks)

        c.check(
            rc == 2,
            "duplicate/existing target rejected: " + blocks
        )

    with open(idx_path, "rb") as f:
        c.check(
            f.read() == index_before,
            "rejected launches leave artifact index unchanged"
        )

    c.check(
        not os.path.exists(
            os.path.join(c1_dir, "raw", "c1-r1-up-m8.csv")
        ),
        "mixed new/existing invocation launches no earlier new session"
    )

    # An unindexed partial artifact also blocks resume.
    orphan = os.path.join(c1_dir, "raw", "c1-r1-up-m8.csv")

    with open(orphan, "x") as f:
        f.write("partial artifact")

    rc, out = campaign(c, art, "c1", blocks="up-m8")

    c.check(
        rc == 2 and "already exists" in out,
        "unindexed partial session is rejected"
    )

    # Remove only the test's own intentionally created fixture.
    os.unlink(orphan)

    # Another invocation owns the lock.
    import fcntl

    lock_path = os.path.join(
        art, ".campaign-locks", "pilot-c1.lock"
    )

    with open(lock_path, "a") as lock:
        fcntl.flock(lock.fileno(), fcntl.LOCK_EX)

        rc, out = campaign(c, art, "c1", blocks="up-m8")

        c.check(
            rc == 2 and "already running" in out,
            "concurrent campaign invocation is rejected"
        )

    entries = index_entries(art, "c1")

    sessions = {e["session_id"] for e in entries}

    c.check(
        sessions == {"c1-r1-q-m8", "c1-r1-up-m1"},
        "both sessions indexed (%s)" % sorted(sessions)
    )

    c.check(
        all(
            e["status"] == "complete"
            and e["exit_code"] == 0
            for e in entries
        ),
        "both indexed sessions completed successfully"
    )
    n_before = files_under(os.path.join(art, "pilot", "c1"))
    rc, out = campaign(c, art, "c1", blocks="up-m8", seed="2")
    c.check(rc == 2 and "identity changed: input_seed" in out, "changed input seed rejected")

    rc, out = campaign(
        c, art, "c1", "--bootstrap-seed", "43",
        blocks="up-m8"
    )

    c.check(
        rc == 2 and "identity changed: bootstrap_seed" in out,
        "changed bootstrap seed rejected"
    )

    for bad_seed in ("-1", "abc", "1.5", "18446744073709551616"):
        rc, out = campaign(
            c, art, "c1", blocks="up-m8", seed=bad_seed
        )

        c.check(rc == 2, "invalid uint64 input seed rejected: " + bad_seed)

    changed_map = ",".join(default_cpu_map().split(",")[:-1])
    rc, out = campaign(c, art, "c1", blocks="up-m8", cpu_map=changed_map)
    c.check(rc == 2 and "identity changed: cpu_map" in out, "changed CPU map rejected")
    plan2 = write_lines(os.path.join(art, "main_copy.tsv"), order_lines(MAIN)[:-1])   # one row fewer
    rc, out = campaign(c, art, "c1", "--plan", plan2, blocks="up-m8")
    c.check(rc == 2 and "identity changed: plan_sha256" in out, "different main plan rejected")
    cj = os.path.join(art, "pilot", "c1", "campaign.json")
    with open(cj) as f:
        data = json.load(f)
    saved = dict(data)
    data["binary_sha256"] = "0" * 64
    with open(cj, "w") as f:
        json.dump(data, f)
    rc, out = campaign(c, art, "c1", blocks="up-m8")
    c.check(rc == 2 and "identity changed: binary_sha256" in out, "campaign recorded with another binary rejected")
    with open(cj, "w") as f:
        json.dump(saved, f)
    c.check(files_under(os.path.join(art, "pilot", "c1")) == n_before, "rejected invocations created no session files")
    # E2a: recorded plan hash == the E2a TSV actually used.
    e2a_sha = sha256_file(E2A)
    rc, out = campaign(c, art, "e2", "--replicate-id", "b1", blocks="e2a")
    c.check(
        rc == 0,
        "E2a session completes (%d)" % rc
    )

    check_complete_session(
        c,
        os.path.join(art, "pilot", "e2"),
        "e2-b1-e2a"
    )
    with open(os.path.join(art, "pilot", "e2", "campaign.json")) as f:
        cjson = json.load(f)
    c.check(cjson["e2a_plan_sha256"] == e2a_sha and cjson["plan_sha256"] == sha256_file(MAIN),
            "campaign.json records both plan hashes")
    ents = index_entries(art, "e2")
    c.check(ents and all(e["plan_sha256"] == e2a_sha for e in ents), "index: E2a session used the E2a TSV")
    with open(os.path.join(art, "pilot", "e2", "manifests", "e2-b1-e2a.json")) as f:
        man = json.load(f)
    c.check(man["contracts"]["matrix_sha256"] == e2a_sha, "manifest matrix_sha256 == E2a TSV hash")
    # Real ordered pilot: main r1 and E2a b1.
    mixed_order = write_order(c, art)

    rc, out = campaign(
        c, art, "mix",
        "--order", mixed_order,
        "--order-seed", "12345",
        blocks="q-m1,e2a"
    )

    c.check(
        rc == 0,
        "real ordered main/E2a campaign completes (%d: %s)"
        % (rc, out[-300:])
    )

    mix_dir = os.path.join(art, "pilot", "mix")

    main_sid = "mix-r1-q-m1"
    e2a_sid = "mix-b1-e2a"

    check_complete_session(c, mix_dir, main_sid)
    check_complete_session(c, mix_dir, e2a_sid)

    ents = {
        e["session_id"]: e["plan_sha256"]
        for e in index_entries(art, "mix")
    }

    c.check(
        ents.get(main_sid) == sha256_file(MAIN)
        and ents.get(e2a_sid) == e2a_sha,
        "mixed blocks use the correct plan and replicate"
    )

    def measured_rows(sid, kind):
        path = os.path.join(
            mix_dir, "raw", sid + ".csv"
        )

        with open(path, newline="") as f:
            return [
                r for r in csv.DictReader(f)
                if r["sample_kind"] == kind
                and r["status"] == "valid"
            ]

    main_rows = measured_rows(main_sid, "timed")
    seq_rows = measured_rows(e2a_sid, "sequence")

    c.check(
        bool(main_rows) and bool(seq_rows),
        "matched input test contains real measured rows"
    )

    for field in ("input_seed", "x_hash", "w_hash"):
        main_values = {r[field] for r in main_rows}
        seq_values = {r[field] for r in seq_rows}

        c.check(
            len(main_values) == 1
            and "" not in main_values
            and main_values == seq_values,
            "main/E2a matched input identity: " + field
        )

    main_wq = {
        r["wq_hash"] for r in main_rows
        if r["dtype"] == "w8a8"
    }

    seq_wq = {
        r["wq_hash"] for r in seq_rows
        if r["dtype"] == "w8a8"
    }

    c.check(
        len(main_wq) == 1
        and "" not in main_wq
        and main_wq == seq_wq,
        "main/E2a quantized weight hash matches"
    )

    # F06: actual end-to-end E2a placement evidence.
    placement_path = os.path.join(
        mix_dir, "placement", e2a_sid + ".jsonl"
    )

    with open(placement_path, encoding="utf-8") as f:
        placement_rows = [
            json.loads(line)
            for line in f
            if line.strip()
        ]

    expected_sequences = sum(
        int(r["timed"]) for r in plan_rows(E2A)
    )

    c.check(
        expected_sequences == 54,
        "E2a plan contains 54 measured sequences"
    )

    c.check(
        len(placement_rows) == expected_sequences,
        "one placement record per E2a sequence"
    )

    sequence_by_key = {
        (r["config_id"], int(r["execution_order"])): r
        for r in seq_rows
    }

    placement_keys = [
        (r["config_id"], r["execution_order"])
        for r in placement_rows
    ]

    c.check(
        len(sequence_by_key) == expected_sequences
        and len(set(placement_keys)) == len(placement_keys)
        and set(placement_keys) == set(sequence_by_key),
        "E2a placement and raw sequence identities match exactly"
    )

    cpus = [
        int(cpu)
        for cpu in default_cpu_map().split(",")
    ]

    def status_ok(st):
        return (
            isinstance(st, dict)
            and st.get("error_code") == "ok"
        )

    for record in placement_rows:
        key = (
            record["config_id"],
            record["execution_order"]
        )

        row = sequence_by_key.get(key)

        c.check(
            row is not None,
            "placement matches a measured sequence"
        )

        if row is None:
            continue

        cid = row["config_id"]
        executor = row["executor"]
        requested_p = int(row["requested_p"])
        active_p = int(row["active_p"])
        sequence_r = int(row["sequence_r"])

        c.check(
            record["schema_version"] == "placement_v1"
            and record["session_id"] == e2a_sid
            and record["scope"] == "sequence_total_v1"
            and record["executor"] == executor
            and record["requested_p"] == requested_p,
            cid + ": placement metadata matches raw row"
        )

        caller = record["caller"]

        c.check(
            caller["requested_cpu"] == cpus[0]
            and caller["observed_cpu"] == cpus[0]
            and cpus[0] in (caller["original_allowed"] or [])
            and status_ok(caller["acquire_status"])
            and status_ok(caller["release_status"]),
            cid + ": caller affinity acquired and restored"
        )

        c.check(
            status_ok(record["executor_start_status"]),
            cid + ": executor started successfully"
        )

        def verify_report(report, workers, label):
            c.check(
                isinstance(report, dict),
                label + ": report exists"
            )

            if not isinstance(report, dict):
                return

            entries = report["entries"]

            c.check(
                report["workers"] == workers
                and len(entries) == workers,
                label + ": correct worker count"
            )

            for worker, entry in enumerate(entries, 1):
                c.check(
                    worker < len(cpus)
                    and entry["participant"] == worker
                    and entry["requested_cpu"] == cpus[worker]
                    and entry["observed_cpu"] == cpus[worker],
                    label + ": worker CPU placement verified"
                )

        snapshots = record["spawn_calls"]

        if executor == "pool":
            verify_report(
                record["start_report"],
                requested_p - 1,
                cid + " pool start"
            )

            c.check(
                not snapshots,
                cid + ": no unnecessary Spawn reports"
            )

        elif executor == "spawn":
            verify_report(
                record["start_report"],
                0,
                cid + " spawn start"
            )

            c.check(
                len(snapshots) == sequence_r + 1,
                cid + ": R timed Spawn reports plus replay"
            )

            for j, snapshot in enumerate(snapshots):
                replay = j == sequence_r

                c.check(
                    snapshot["sample_kind"] == (
                        "sequence_replay"
                        if replay else "sequence"
                    )
                    and snapshot["sample_index"] == (
                        0 if replay else j
                    )
                    and snapshot["active_p"] == active_p
                    and status_ok(snapshot["status"]),
                    cid + ": Spawn call identity and status"
                )

                verify_report(
                    snapshot["report"],
                    active_p - 1,
                    cid + " spawn call " + str(j)
                )

        elif executor == "direct":
            verify_report(
                record["start_report"],
                0,
                cid + " direct start"
            )

            c.check(
                not snapshots,
                cid + ": Direct has no Spawn reports"
            )

    # F12: numerical replay of a real measured q-m1 session.
    import math
    import struct

    with open(os.path.join(mix_dir, "campaign.json")) as f:
        replay_campaign = json.load(f)

    replay_dir = os.path.join(
        art, "numerical-replay-mix-r1-q-m1"
    )

    replay_args = [
        "--mode", "diagnostic",
        "--numerical-replay", "1",
        "--campaign-id", replay_campaign["campaign_id"],
        "--input-seed", str(replay_campaign["input_seed"]),
        "--source-rev", replay_campaign["source_rev"],
        "--build-variant-id", replay_campaign["build_variant_id"],
        "--binary-sha256", replay_campaign["binary_sha256"],
        "--cpu-map-id", main_rows[0]["cpu_map_id"],
    ] + session_args(
        art, replay_dir, MAIN,
        "q-m1", main_sid, "r1"
    )

    # Numerical replay is never accepted in a measurement mode.
    invalid_args = list(replay_args)
    invalid_args[1] = "pilot"

    rc, out = bench(c, *invalid_args)

    c.check(
        rc == 2 and not os.path.exists(replay_dir),
        "pilot numerical replay rejected before writing files"
    )

    rc, out = bench(c, *replay_args)

    c.check(
        rc == 0 and "NUMERICAL_REPLAY_PASS" in out,
        "real numerical replay succeeds: " + out[-300:]
    )

    evidence_path = os.path.join(
        replay_dir, "numerical_evidence.json"
    )

    if rc == 0:
        with open(evidence_path) as f:
            evidence = json.load(f)

        c.check(
            evidence["schema_version"]
                == "rq3_numerical_evidence_v1"
            and evidence["mode"] == "diagnostic"
            and evidence["validation"] == "pass"
            and evidence["method"]
                == "untimed_direct1_replay",
            "numerical evidence metadata"
        )

        c.check(
            evidence["source_session_id"] == main_sid
            and evidence["campaign_id"]
                == replay_campaign["campaign_id"]
            and evidence["replicate_id"] == "r1"
            and evidence["binary_sha256"]
                == replay_campaign["binary_sha256"]
            and evidence["plan_sha256"]
                == replay_campaign["plan_sha256"],
            "numerical replay campaign/build identity"
        )

        target = "q-m1-w8a8-direct-none-p1-op"

        raw_path = os.path.join(
            mix_dir, "raw", main_sid + ".csv"
        )

        with open(raw_path, newline="") as f:
            validations = [
                row for row in csv.DictReader(f)
                if row["config_id"] == target
                and row["sample_kind"] in (
                    "validation_pre", "validation_post"
                )
                and row["status"] == "valid"
                and row["correctness"] == "pass"
            ]

        c.check(
            len(validations) == 2,
            "source operator has successful pre/post validation"
        )

        for row in validations:
            for field in (
                "input_seed",
                "x_hash",
                "w_hash",
                "wq_hash",
                "scale_x",
                "scale_w",
            ):
                c.check(
                    evidence[field] == row[field],
                    "replay matches measurement: " + field
                )

            c.check(
                evidence["output_checksum"] == row["checksum"],
                "replay output matches measured validation checksum"
            )

        y = [
            float.fromhex(v)
            for v in evidence["y_w8a8"]
        ]

        r = [
            float.fromhex(v)
            for v in evidence["r_fp64"]
        ]

        c.check(
            len(y) == len(r) == evidence["count"] == 2048,
            "only logical M*N output elements exported"
        )

        c.check(
            all(math.isfinite(v) for v in y + r),
            "numerical output and FP64 reference are finite"
        )

        def fnv1a(data):
            h = 0xcbf29ce484222325

            for byte in data:
                h ^= byte
                h = (h * 0x100000001b3) & ((1 << 64) - 1)

            return f"{h:016x}"

        output_bytes = b"".join(
            struct.pack("<f", v) for v in y
        )

        reference_bytes = b"".join(
            struct.pack("<d", v) for v in r
        )

        c.check(
            fnv1a(output_bytes) == evidence["output_checksum"],
            "Python independently verifies actual output checksum"
        )

        c.check(
            fnv1a(reference_bytes) == evidence["reference_hash"],
            "Python independently verifies FP64 reference hash"
        )

        c.check(
            set(os.listdir(replay_dir))
                == {"numerical_evidence.json"},
            "diagnostic replay creates no timing artifacts"
        )

        before = sha256_file(evidence_path)

        retry_rc, _ = bench(c, *replay_args)

        c.check(
            retry_rc != 0
            and sha256_file(evidence_path) == before,
            "existing numerical evidence is never overwritten"
        )

    # Reject corrupted retained order on resume.
    retained_order = os.path.join(mix_dir, "order.tsv")

    with open(retained_order, "rb") as f:
        saved_order = f.read()

    try:
        with open(retained_order, "ab") as f:
            f.write(b"corruption")

        rc, out = campaign(
            c, art, "mix",
            "--order", mixed_order,
            "--order-seed", "12345",
            blocks="q-m8"
        )

        c.check(
            rc == 2 and "order copy" in out,
            "changed retained order rejected before launch"
        )
    finally:
        with open(retained_order, "wb") as f:
            f.write(saved_order)


# ------------------------------------------------------------------ F04 order
def dry(c, art, plan, block, replicate, order=None):
    args = ["--mode", "pilot", "--dry-run-plan"] + session_args(art, os.path.join(art, "dry"), plan, block,
                                                                  "dry-" + replicate + "-" + block, replicate)
    if order:
        args += ["--order", order]
    rc, out = bench(c, *args)
    calls = [l.split("\t") for l in out.splitlines() if l.startswith("call\t")]
    return rc, out, calls


@case("SUPPORT-ORDER-01")
def order01(c):
    art = c.tmp("art")
    order = write_order(c, art)
    rc, out = py("make_order.py", "--check", order)
    c.check(rc == 0 and "RESULT: OK" in out, "generated order passes make_order.py --check")
    cells = [r["config_id"] for r in plan_rows(E2A)]
    c.check(len(cells) == 18 and all(int(r["timed"]) == 3 for r in plan_rows(E2A)), "E2a plan: 18 cells, timed = 3")
    for b in range(1, 7):
        rep = "b%d" % b
        rc, out, calls = dry(c, art, E2A, "e2a", rep, order)
        c.check(rc == 0 and "calls\t54" in out and len(calls) == 54, "%s: exactly 54 calls (18 x 3), got %d" % (rep, len(calls)))
        c.check(all(x[2] == "run_sequence_cell" for x in calls), "%s: every call is one run_sequence_cell" % rep)
        per = {}
        for x in calls:
            per.setdefault(x[3], []).append(int(x[4]))
        c.check(sorted(per) == sorted(cells) and all(sorted(v) == [0, 1, 2] for v in per.values()),
                "%s: each cell exactly 3 sequences with sequence_index 0,1,2" % rep)
        c.check([int(x[1]) for x in calls] == list(range(54)), "%s: execution_order = positions 0..53" % rep)
    rc, out, calls = dry(c, art, E2A, "e2a", "b1")
    c.check(rc == 0 and len(calls) == 54 and "order_source\tdefault_plan_order" in out,
            "no --order (pilot): default order, 54 calls, labelled default_plan_order")
    q = [r["config_id"] for r in plan_rows(MAIN) if r["process_block"] == "q-m8"]
    rc, out, calls = dry(c, art, MAIN, "q-m8", "r3", order)
    c.check(rc == 0 and sorted(x[3] for x in calls) == sorted(q) and all(x[2] == "run_config" for x in calls),
            "main block q-m8: each configuration exactly once via run_config (%d calls)" % len(calls))
    c.check(not os.path.exists(os.path.join(art, "dry")), "dry runs created no output directory")
    # Real E2a pilot: one timed sequence and one untimed
    # replay per planned call.
    out_dir = os.path.join(art, "pilot", "e2a-run")
    sid = "o1-b1-e2a"

    rc, out = bench(
        c,
        "--mode", "pilot",
        "--order", order,
        *session_args(
            art, out_dir, E2A, "e2a", sid, "b1"
        )
    )

    c.check(
        rc == 0,
        "E2a pilot completes (%d)" % rc
    )

    rows = check_complete_session(c, out_dir, sid)

    seq = [
        r for r in rows
        if r["sample_kind"] == "sequence"
    ]

    replay = [
        r for r in rows
        if r["sample_kind"] == "sequence_replay"
    ]

    c.check(
        len(rows) == 108
        and len(seq) == 54
        and len(replay) == 54,
        "54 sequence rows and 54 replay rows"
    )

    # Independently reconstruct the expected execution order
    # from the supplied order file.
    per_cell = {}
    expected = {}

    with open(order, newline="") as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["replicate"] != "b1" or r["block"] != "e2a":
                continue

            cid = r["config_id"]
            sample_index = per_cell.get(cid, 0)

            expected[(cid, str(sample_index))] = r["position"]

            per_cell[cid] = sample_index + 1

    c.check(
        len(expected) == 54
        and set(per_cell) == set(cells)
        and all(n == 3 for n in per_cell.values()),
        "expected order contains three calls per E2a cell"
    )

    seq_by_key = {
        (r["config_id"], r["sample_index"]): r
        for r in seq
    }

    replay_by_key = {
        (r["config_id"], r["sample_index"]): r
        for r in replay
    }

    c.check(
        set(seq_by_key) == set(expected)
        and set(replay_by_key) == set(expected),
        "every planned call has a sequence/replay pair"
    )

    expected_r = {
        r["config_id"]: r["sequence_r"]
        for r in plan_rows(E2A)
    }

    for key, position in expected.items():
        s = seq_by_key.get(key)
        t = replay_by_key.get(key)

        c.check(
            s is not None and t is not None,
            "%s: pair exists" % (key,)
        )

        if s is None or t is None:
            continue

        sequence_id = key[0] + "-seq" + key[1]

        c.check(
            s["sequence_id"] == sequence_id
            and t["sequence_id"] == sequence_id
            and s["execution_order"] == position
            and t["execution_order"] == position
            and s["sequence_r"] == expected_r[key[0]]
            and t["sequence_r"] == expected_r[key[0]],
            "%s: sequence identity and order match" % (key,)
        )

        c.check(
            s["correctness"] == "pass"
            and t["correctness"] == "pass"
            and bool(s["checksum"])
            and s["checksum"] == t["checksum"],
            "%s: replay validates the timed output" % (key,)
        )

        c.check(
            bool(s["elapsed_ns"])
            and int(s["elapsed_ns"]) > 0
            and t["elapsed_ns"] == "",
            "%s: only sequence carries elapsed time" % (key,)
        )


def bad_order_case(c, art, name, lines, rep, block, plan, expect):
    path = write_lines(os.path.join(art, "order_%s.tsv" % name), lines)
    out_dir = os.path.join(art, "pilot", name)
    rc, text = bench(c, "--mode", "pilot", "--order", path, *session_args(art, out_dir, plan, block,
                                                                         "%s-%s-%s" % (name, rep, block), rep))
    c.check(rc == 2 and expect in text, "%s: cpulp_bench exit 2 with '%s' (got %d: %s)" % (name, expect, rc, text.strip()[-160:]))
    c.check(not os.path.exists(out_dir), "%s: no session artifact created" % name)
    prc, pout = py("make_order.py", "--check", path)
    c.check(prc == 1, "%s: make_order.py --check rejects it too" % name)


@case("SUPPORT-ORDER-02")
def order02(c):
    art = c.tmp("art")
    order = write_order(c, art)
    lines = order_lines(order)
    hdr, body = lines[0], lines[1:]
    e2a_b1 = [i for i, l in enumerate(body) if l.startswith("b1\te2a\t")]
    q_r1 = [i for i, l in enumerate(body) if l.startswith("r1\tq-m8\t")]
    # Positive control.
    rc, out, calls = dry(c, art, E2A, "e2a", "b1", order)
    c.check(rc == 0 and len(calls) == 54, "positive control: valid order accepted")
    # duplicate (same position twice)
    b = list(body)
    b.insert(e2a_b1[0], body[e2a_b1[0]])
    bad_order_case(c, art, "dup", [hdr] + b, "b1", "e2a", E2A, "duplicate position")
    # one cell 4 times, another 2 times (positions intact)
    b = list(body)
    first = b[e2a_b1[0]].split("\t")
    other = next(body[i].split("\t")[3] for i in e2a_b1 if body[i].split("\t")[3] != first[3])
    b[e2a_b1[0]] = "\t".join(first[:3] + [other])
    bad_order_case(c, art, "multiset", [hdr] + b, "b1", "e2a", E2A, "expected 3")
    # missing entry (last position removed)
    b = [l for i, l in enumerate(body) if i != e2a_b1[-1]]
    bad_order_case(c, art, "missing", [hdr] + b, "b1", "e2a", E2A, "expected 3")
    # gap in positions
    b = list(body)
    f = b[e2a_b1[5]].split("\t")
    b[e2a_b1[5]] = "\t".join(f[:2] + ["999", f[3]])
    bad_order_case(c, art, "gap", [hdr] + b, "b1", "e2a", E2A, "not contiguous")
    # cross-block ID (an up-m1 configuration inside the q-m8 slice)
    up = next(r["config_id"] for r in plan_rows(MAIN) if r["process_block"] == "up-m1")
    b = list(body)
    f = b[q_r1[0]].split("\t")
    b[q_r1[0]] = "\t".join(f[:3] + [up])
    bad_order_case(c, art, "crossblock", [hdr] + b, "r1", "q-m8", MAIN, "belongs to block up-m1")
    # unknown ID
    b = list(body)
    f = b[q_r1[1]].split("\t")
    b[q_r1[1]] = "\t".join(f[:3] + ["no-such-config"])
    bad_order_case(c, art, "unknown", [hdr] + b, "r1", "q-m8", MAIN, "is not in the plan")
    # header
    bad_order_case(c, art, "header", ["rep\tblock\tpos\tid"] + body, "r1", "q-m8", MAIN, "unexpected header")
    # formal without --order (C++ entry)
    out_dir = os.path.join(art, "campaigns", "noorder")
    rc, text = bench(c, "--mode", "formal", *session_args(art, out_dir, MAIN, "q-m8", "no-r1-q-m8", "r1"))
    c.check(rc == 2 and "--order is required in formal mode" in text, "formal without --order: exit 2")
    c.check(not os.path.exists(out_dir), "formal without --order: no artifact")
    rc, out = py("run_campaign.py", "--mode", "formal", "--artifacts-root", art, "--campaign-id", "noorder",
                 "--build-dir", c.build_dir, "--blocks", "q-m8")
    c.check(rc == 2 and "order not provided" in out, "run_campaign.py formal without --order: rejected")
    # Per-campaign order (M1-R2 L4, FIXTURE): a structurally valid order that is not the seed's output is rejected.
    s = Synth(c.tmp("syn"), clean_source())
    p, frozen = s.preflight_params()
    c.check(s.preflight(p, frozen) == [], "FIXTURE PASS: order generated from its seed accepted")
    ol = [l.split("\t") for l in order_lines(p["order"])]
    i, j = next((i, j) for i in range(1, len(ol)) for j in range(i + 1, len(ol))
                if ol[i][:2] == ol[j][:2] and ol[i][3] != ol[j][3])
    ol[i][3], ol[j][3] = ol[j][3], ol[i][3]          # same slice, positions kept: still valid
    write_lines(p["order"], ["\t".join(l) for l in ol])
    fails = s.preflight(p, frozen)
    c.check(any("is not make_order.py's output for seed 7" in f for f in fails), "order differing from its seed's output: rejected")
    c.check(not any("not a complete block-balanced order" in f for f in fails), "(the swapped order is still structurally valid)")
    p2 = dict(p, order=None)
    c.check(any("order not provided" in f for f in s.preflight(p2, frozen)), "preflight without order: rejected")


# ------------------------------------------------------------------ F05 on-disk test binaries
@case("SUPPORT-GATEBIN-01")
def gatebin01(c):
    s = Synth(c.tmp("ok"), clean_source())
    c.check(s.gate()["gate"] == "PASS", "positive control: FIXTURE group PASS")
    exe = os.path.join(s.builds["dev-debug"][0], "bin", "tests", "fake_test")
    with open(exe, "w") as f:
        f.write("replaced after the test ran\n")
    r = s.gate()
    c.check(r["gate"] == "FAIL" and pc.has(r, "dev-debug: on-disk sha256 of bin/tests/fake_test"),
            "test binary replaced after its run: FAIL")
    s = Synth(c.tmp("missing"), clean_source())
    os.remove(os.path.join(s.builds["release-portable"][0], "bin", "tests", "fake_test"))
    r = s.gate()
    c.check(r["gate"] == "FAIL" and pc.has(r, "missing on disk"), "test binary deleted: FAIL")


# ------------------------------------------------------------------ F06 build_variant_id scope
@case("SUPPORT-BVID-01")
def bvid01(c):
    bi = build_info(c)
    vi = bi.get("variant_inputs", {})
    link = vi.get("link", {})
    for k in ("exe_linker_flags", "exe_linker_flags_build_type", "static_linker_flags", "driver_ld", "ld_version",
              "cmake_linker", "cmake_ar", "cmake_ranlib", "cpulp_bench_target"):
        c.check(k in link, "variant_inputs.link.%s recorded" % k)
    tgt = link.get("cpulp_bench_target", {})
    c.check("--whole-archive" in tgt.get("LINK_LIBRARIES", ""), "cpulp_bench target link libraries (whole-archive) recorded")
    scope = bi.get("build_variant_id_scope", {})
    c.check(scope.get("not_covered") and "binary_sha256" in scope.get("exact_identity", ""),
            "build_info states what build_variant_id does not cover and names binary_sha256 as exact identity")
    sys.path.insert(0, os.path.join(SRC, "scripts"))
    import build_info as bimod
    c.check(bimod.build_variant_id(vi) == bi["build_variant_id"], "build_variant_id recomputes from variant_inputs")
    vi2 = json.loads(json.dumps(vi))
    vi2["link"]["exe_linker_flags"] = (vi2["link"]["exe_linker_flags"] + " -Wl,--build-id=none").strip()
    c.check(bimod.build_variant_id(vi2) != bi["build_variant_id"], "a different linker flag changes build_variant_id")


# ------------------------------------------------------------------ N01 .gitignore vs source tree
def unanchored_hits(patterns, relpaths):
    """Patterns without an inner '/' match any path component (gitignore rule); returns
    [(pattern, relpath)] where such a pattern matches a component of a source path."""
    import fnmatch
    hits = []
    for pat in patterns:
        pat = pat.strip()
        if not pat or pat.startswith("#") or pat.startswith("!") or "/" in pat.rstrip("/"):
            continue
        name = pat.rstrip("/")
        for rel in relpaths:
            parts = rel.split("/")
            comps = parts[:-1] if pat.endswith("/") else parts
            if any(fnmatch.fnmatchcase(comp, name) for comp in comps):
                hits.append((pat, rel))
                break
    return hits


@case("SUPPORT-GITIGNORE-01")
def gitignore01(c):
    import check_source_clean
    files, _ = check_source_clean.source_files(SRC, use_git=False)
    with open(os.path.join(SRC, ".gitignore")) as f:
        patterns = f.read().splitlines()
    c.check(len(files) > 100, "source files enumerated (%d)" % len(files))
    hits = unanchored_hits(patterns, files)
    c.check(hits == [], "no unanchored .gitignore pattern matches a source path (hits: %s)" % hits[:3])
    c.check(unanchored_hits(["core", "core.*"], ["src/core/matrix.cpp"]) == [("core", "src/core/matrix.cpp")],
            "negative control: the M1 pattern 'core' is detected on src/core/matrix.cpp")
    c.check(unanchored_hits(["/core", "/core.[0-9]*", "*.pyc"], ["src/core/matrix.cpp"]) == [],
            "positive control: anchored patterns do not match src/core/")

@case("SUPPORT-RUNNER-W1-01")
def runner_w101(c):
    art = c.tmp("art")

    # Use FP32 to avoid depending on the WP-B4 W8A8 oracle.
    # kNone with requested_p=2 is intentionally invalid.
    # This reaches teardown through a Status-returning planner error,
    # without depending on any unfinished kernel or job factory.
    header = order_lines(MAIN)[0]

    plan = write_lines(
        os.path.join(art, "w1_plan.tsv"),
        [
            header,
            "\t".join([
                "w1-first", "E1", "q",
                "4", "4", "4",
                "fp32", "direct", "none", "2",
                "op", "0", "1", "0", "w1"
            ]),
            "\t".join([
                "w1-second", "E1", "q",
                "4", "4", "4",
                "fp32", "direct", "none", "2",
                "cp", "0", "1", "0", "w1"
            ]),
        ]
    )

    def args(session, mode="e0"):
        out = os.path.join(art, session)

        return [
            "--mode", mode,
            *session_args(
                art, out, plan, "w1", session, "r1"
            )
        ]

    def read_raw(session):
        path = os.path.join(
            art, session, "raw", session + ".csv"
        )

        with open(path, newline="") as f:
            return list(csv.DictReader(f))

    def read_placement(session):
        path = os.path.join(
            art, session, "placement",
            session + ".jsonl"
        )

        with open(path) as f:
            return [
                json.loads(line)
                for line in f
            ]

    # Injection must be rejected outside E0 mode.
    rc, out = bench(
        c, *args("reject-pilot", mode="pilot"),
        "--e0-inject-affinity-restore", "1"
    )

    c.check(rc == 2, "pilot injection rejected")
    c.check(
        "requires mode e0, value 1, and a real run" in out,
        "pilot rejected for the intended reason"
    )
    c.check(
        not os.path.exists(os.path.join(art, "reject-pilot")),
        "rejected pilot creates no output"
    )

    # Non-fault-injection builds must reject the option too.
    if not build_info(c).get("fault_injection", False):
        rc, out = bench(
            c, *args("reject-release"),
            "--e0-inject-affinity-restore", "1"
        )

        c.check(rc == 2, "non-fault build rejects injection")
        c.check(
            "requires CPULP_FAULT_INJECTION=ON" in out,
            "non-fault build rejected for the intended reason"
        )
        c.check(
            not os.path.exists(os.path.join(art, "reject-release")),
            "rejected injection creates no output"
        )
        return
    if len(os.sched_getaffinity(0)) < 2:
        raise pc.NotRun("requires at least two allowed CPUs")
    # Positive control without injection.
    rc, out = bench(c, *args("baseline"))

    c.check(
        rc in (1, 77),
        "baseline reaches planner error or stub (%d: %s)"
        % (rc, out)
    )

    if rc not in (1, 77):
        return

    baseline = read_raw("baseline")

    if rc == 1:
        placement = read_placement("baseline")

        c.check(
            len(placement) == 2,
            "both attempted configurations have placement records"
        )

        c.check(
            [p["config_id"] for p in placement]
            == ["w1-first", "w1-second"],
            "placement records preserve execution order"
        )

        allowed = sorted(os.sched_getaffinity(0))

        for p in placement:
            caller = p["caller"]

            c.check(
                p["schema_version"] == "placement_v1",
                "placement schema version"
            )

            c.check(
                p["session_id"] == "baseline",
                "placement session identity"
            )

            c.check(
                caller["original_allowed"] == allowed,
                "caller original affinity mask recorded"
            )

            c.check(
                caller["requested_cpu"]
                == caller["observed_cpu"]
                == allowed[0],
                "caller affinity readback matches CPU map"
            )

            c.check(
                caller["acquire_status"]["error_code"] == "ok",
                "successful acquire recorded"
            )

            c.check(
                caller["release_status"]["error_code"] == "ok",
                "successful restore recorded"
            )

            c.check(
                p["executor_start_status"] is None,
                "planner failure prevents executor start"
            )

            c.check(
                p["start_report"] is None,
                "no fabricated worker report"
            )

            c.check(
                p["spawn_calls"] == [],
                "no fabricated Spawn calls"
            )

    first_baseline = [
        r for r in baseline
        if r["config_id"] == "w1-first"
    ]

    second_baseline = [
        r for r in baseline
        if r["config_id"] == "w1-second"
    ]

    expected_plan_error = (
        "not_implemented" if rc == 77
        else "invalid_argument"
    )

    c.check(
        any(
            r["sample_kind"] == "setup_component"
            and r["component"] == "plan"
            and r["error_code"] == expected_plan_error
            for r in first_baseline
        ),
        "first baseline configuration reaches expected planner error"
    )

    c.check(
        all(
            r["error_code"] != "affinity_restore_failed"
            for r in baseline
        ),
        "baseline has no restore failure"
    )

    c.check(
        any(
            r["sample_kind"] == "teardown"
            for r in first_baseline
        ),
        "first baseline configuration reaches teardown"
    )

    # With WP-B2 implemented, an ordinary configuration error
    # must not abort the entire session.
    if rc == 1:
        c.check(
            any(
                r["sample_kind"] == "setup_component"
                and r["component"] == "plan"
                and r["error_code"] == "invalid_argument"
                for r in second_baseline
            ),
            "ordinary planner failure does not abort second configuration"
        )

        c.check(
            any(
                r["sample_kind"] == "teardown"
                for r in second_baseline
            ),
            "second baseline configuration reaches teardown"
        )

    # Inject one caller affinity restoration failure.
    rc, out = bench(
        c, *args("injected"),
        "--e0-inject-affinity-restore", "1"
    )

    c.check(
        rc == 1,
        "restore failure invalidates session (%d: %s)"
        % (rc, out)
    )

    if rc != 1:
        return

    rows = read_raw("injected")
    placement = read_placement("injected")

    c.check(
        len(placement) == 1,
        "only the attempted configuration has placement evidence"
    )

    if len(placement) == 1:
        p = placement[0]
        caller = p["caller"]

        c.check(
            p["config_id"] == "w1-first",
            "placement belongs to first configuration"
        )

        c.check(
            caller["acquire_status"]["error_code"] == "ok",
            "caller acquisition succeeded"
        )

        c.check(
            caller["release_status"]["error_code"]
            == "affinity_restore_failed",
            "placement records actual restore failure"
        )

        c.check(
            p["executor_start_status"] is None,
            "executor was not started"
        )

        c.check(
            p["spawn_calls"] == [],
            "no Spawn calls were executed"
        )

    first = [
        r for r in rows
        if r["config_id"] == "w1-first"
    ]

    second = [
        r for r in rows
        if r["config_id"] == "w1-second"
    ]

    # The first configuration must have entered setup.
    c.check(
        any(
            r["sample_kind"] == "setup_component"
            and r["component"] == "caller_affinity"
            for r in first
        ),
        "first configuration entered setup"
    )

    c.check(
        bool(first)
        and all(r["status"] == "invalid" for r in first),
        "all first configuration records are invalid"
    )

    c.check(
        any(
            r["sample_kind"] == "setup_component"
            and r["component"] == "plan"
            and r["error_code"] == expected_plan_error
            for r in first
        ),
        "original planner error is preserved"
    )

    c.check(
        all(
            r["sample_kind"] not in (
                "validation_pre",
                "validation_post",
                "warmup",
                "timed"
            )
            for r in first
        ),
        "planner failure prevents operator execution"
    )

    c.check(
        not any(
            r["sample_kind"] == "setup_component"
            and r["component"] == "executor_start"
            for r in first
        ),
        "planner failure prevents executor startup"
    )

    teardown = [
        r for r in first
        if r["sample_kind"] == "teardown"
    ]

    c.check(
        len(teardown) == 1,
        "exactly one teardown record"
    )

    if teardown:
        c.check(
            teardown[0]["error_code"]
            == "affinity_restore_failed",
            "teardown records restore failure"
        )

    # The second configuration must never enter setup.
    c.check(
        len(second) == 1,
        "exactly one skipped record for second configuration"
    )

    if second:
        r = second[0]

        c.check(
            r["status"] == "not_run",
            "second configuration is not_run"
        )

        c.check(
            r["sample_kind"] == "validation_pre",
            "second configuration has no setup or timed samples"
        )

        c.check(
            r["error_code"] == "affinity_restore_failed",
            "second configuration records abort reason"
        )

        c.check(
            r["error_site"]
            == "session.aborted_after_affinity_restore_failure",
            "second configuration records session abort site"
        )

    # Verify the session manifest.
    manifest_path = os.path.join(
        art, "injected", "manifests", "injected.json"
    )

    with open(manifest_path) as f:
        manifest = json.load(f)

    c.check(
        manifest["session_status"] == "invalid",
        "manifest session_status is invalid"
    )

    c.check(
        manifest["exit_code"] == 1,
        "manifest exit_code is 1"
    )

    # Ensure the generated raw CSV still satisfies raw_v1.
    raw_path = os.path.join(
        art, "injected", "raw", "injected.csv"
    )

    rc, out = py("validate_raw.py", raw_path)

    c.check(
        rc == 0,
        "raw_v1 validation passed: %s" % out[-200:]
    )

@case("SUPPORT-WATCHDOG-01")
def watchdog01(c):
    """Timeout must fail closed, preserve its structured
    record, and report no sanitizer errors.
    """
    art = c.tmp("watchdog")

    results_dir = os.path.join(art, "case-results")
    os.makedirs(results_dir)

    exe = os.path.join(
        c.build_dir,
        "bin",
        "tests",
        "support_selftest"
    )

    bi = build_info(c)
    variant = bi["preset"]

    c.check(
        os.path.isfile(exe),
        "support_selftest executable exists"
    )

    if not os.path.isfile(exe):
        return

    # Isolate fixture evidence from real E0 case records.
    env = os.environ.copy()

    env["CPULP_TEST_TIMEOUT_S"] = "1"
    env["CPULP_E0_RESULTS_DIR"] = results_dir
    env["CPULP_E0_VARIANT"] = variant

    env["CPULP_BUILD_INFO"] = os.path.join(
        c.build_dir, "build_info.json"
    )

    # Make a TSan finding distinguishable from the
    # expected watchdog exit code (1).
    if variant == "dev-tsan":
        tsan = env.get("TSAN_OPTIONS", "")

        env["TSAN_OPTIONS"] = (
            (tsan + ":" if tsan else "")
            + "halt_on_error=1:exitcode=66"
        )

    # Positive control: the watchdog must not break a
    # test that completes normally.
    normal = subprocess.run(
        [
            exe,
            "--case", "FIXTURE-PASS",
            "--variant", variant
        ],
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        universal_newlines=True,
        timeout=30
    )

    c.check(
        normal.returncode == 0
        and "[PASS]" in normal.stdout,
        "normal fixture completes without timeout: %s"
        % normal.stdout[-500:]
    )

    # Negative fixture: continuously increments the
    # test counter until the watchdog terminates it.
    fixture_id = "E0-FIXTURE-WATCHDOG"

    result = subprocess.run(
        [
            exe,
            "--case", fixture_id,
            "--variant", variant
        ],
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        universal_newlines=True,
        timeout=30
    )

    c.check(
        result.returncode == 1,
        "timeout exits 1, got %d: %s"
        % (result.returncode, result.stdout[-1000:])
    )

    c.check(
        "[FAIL] E0-FIXTURE-WATCHDOG: watchdog timeout"
        in result.stdout,
        "watchdog emits the timeout failure message"
    )

    sanitizer_markers = (
        "ThreadSanitizer",
        "AddressSanitizer",
        "UndefinedBehaviorSanitizer",
        "runtime error:"
    )

    c.check(
        not any(
            marker in result.stdout
            for marker in sanitizer_markers
        ),
        "timeout path has no sanitizer diagnostics: %s"
        % result.stdout[-1000:]
    )

    record_path = os.path.join(
        results_dir,
        "%s.%s.json" % (fixture_id, variant)
    )

    c.check(
        os.path.isfile(record_path),
        "watchdog writes a structured case record"
    )

    if not os.path.isfile(record_path):
        return

    with open(record_path) as f:
        record = json.load(f)

    c.check(
        record.get("schema_version")
        == "e0_case_result_v1",
        "case result schema is preserved"
    )

    c.check(
        record.get("id") == fixture_id
        and record.get("variant") == variant,
        "fixture identity is preserved"
    )

    c.check(
        record.get("result") == "FAIL",
        "timeout record is FAIL, not PASS or NOT_RUN"
    )

    c.check(
        record.get("reason")
        == "watchdog timeout (deadlock or hang)",
        "timeout replaces the provisional failure reason"
    )

    checks = record.get("checks_executed")

    c.check(
        type(checks) is int and checks > 0,
        "timeout record contains a positive check count"
    )

    c.check(
        record.get("build_variant_id")
        == bi["build_variant_id"]
        and record.get("source_rev")
        == bi["source_rev"]
        and record.get("source_tree_sha256")
        == bi["source_tree_sha256"],
        "timeout record preserves build/source identity"
    )

    c.check(
        record.get("executable")
        == "tests/support_selftest",
        "timeout record identifies the test executable"
    )

    c.check(
        record.get("binary_sha256")
        == sha256_file(exe)
        == bi["binaries"]["tests/support_selftest"],
        "timeout record preserves the executable SHA-256"
    )

    c.check(
        bool(record.get("started_utc"))
        and bool(record.get("finished_utc")),
        "timeout record includes both timestamps"
    )

    c.check(
        os.listdir(results_dir)
        == [os.path.basename(record_path)],
        "isolated fixture leaves only one final case record"
    )

    print(
        "Watchdog timeout fixture: checks_executed=%s"
        % checks
    )


@case("SUPPORT-RAW-IO-01")
def raw_io01(c):
    """Real OS file-size failures, not synthetic success records."""
    import resource
    import signal

    art = c.tmp("raw-io")
    target = "q-m1-fp32-direct-none-p1-op"

    lines = order_lines(MAIN)
    selected = [
        line for line in lines[1:]
        if target in line.split("\t")
    ]

    c.check(
        len(selected) == 1,
        "single real benchmark configuration selected"
    )

    if len(selected) != 1:
        return

    plan = write_lines(
        os.path.join(art, "small_plan.tsv"),
        [lines[0]] + selected
    )

    def run_with_limit(name, limit=None):
        out = os.path.join(art, name)
        sid = name + "-r1-q-m1"

        cmd = [
            bench_path(c),
            "--mode", "pilot",
            "--campaign-id", name,
        ] + session_args(
            art, out, plan, "q-m1", sid, "r1"
        )

        def limit_files():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(
                resource.RLIMIT_FSIZE,
                (limit, limit)
            )

        proc = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            preexec_fn=limit_files if limit is not None else None,
        )

        return proc, out, sid

    # Positive control: the exact same workload normally succeeds.
    good, out, sid = run_with_limit("normal")

    c.check(
        good.returncode == 0,
        "positive control succeeds: " + good.stdout[-300:]
    )

    check_complete_session(c, out, sid)

    # Header write/flush failure.
    bad_header, _, _ = run_with_limit("header-fail", 1)

    c.check(
        bad_header.returncode != 0
        and "raw_writer.header" in bad_header.stdout,
        "real CSV header I/O failure propagates"
    )

    # Header fits, but the full CSV does not.
    bad_rows, out, sid = run_with_limit("rows-fail", 4096)

    c.check(
        bad_rows.returncode == 1,
        "real CSV row I/O failure returns invalid exit status"
    )

    c.check(
        "raw_writer.write" in bad_rows.stdout
        or "raw_writer.flush" in bad_rows.stdout,
        "failure occurred in raw row output"
    )

    manifest_path = os.path.join(
        out, "manifests", sid + ".json"
    )

    c.check(
        os.path.isfile(manifest_path),
        "failed session retains diagnostic manifest"
    )

    if os.path.isfile(manifest_path):
        with open(manifest_path) as f:
            manifest = json.load(f)

        c.check(
            manifest.get("session_status") == "invalid"
            and manifest.get("exit_code") == 1,
            "I/O failure cannot be recorded as complete"
        )


if __name__ == "__main__":
    pc.SELF_REL = "tests/support/infra_cases.py"
    sys.exit(pc.main())
