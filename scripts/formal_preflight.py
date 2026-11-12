#!/usr/bin/env python3
"""Formal campaign preflight (04 §1.1 rules 0-7; M1-R1 F01-F04, simplified in M1-R2 L1/L3/L4).
Owner: A (WP-0 Starter). Stdlib only.

Trust boundary (M1-R2 L1): the formal authority is the Python campaign pipeline.
run_campaign.py --mode formal calls check() ONCE per invocation, before it creates or resumes the
campaign directory, and records a PASS authorization in the campaign directory; before each
further session it only re-checks binary / plan / order identity and `git status`
(run_campaign.session_check). cpulp_bench starts no subprocess and certifies nothing;
import_results.py accepts formal sessions only with a PASS authorization record.

check() returns every failed condition (empty list = authorized). Informational provenance notes
(not failures) are appended to the optional `info` list.
  0  artifacts root outside the checkout; Git checkout clean, no ignored source files,
     recomputed source_tree_sha256 == candidate build_info (check_source_clean.py)
  1-3 complete E0 evidence (validate_e0_evidence): report at
     <artifacts-root>/e0/<e0_group_id>/e0_report.json; e0_report_v2, gate PASS /
     PASS_WITH_WAIVERS, empty failure list; source_tree_sha256 == checkout, dirty false, 40-hex
     source_rev; candidate release-* build with binary_sha256 == the bench, build_variant_id ==
     build_info, platform_id set, stub_count 0, no fault injection / trace; every (ID, required
     variant) PASS with a copied case record matching report.case_records.
     M1-R2 L3: a different source_rev with the SAME source_tree_sha256 (e.g. a docs-only commit)
     is informational, not a failure; the implementation digest and binary SHA decide.
  4  build_info: fault_injection false, trace false, stub_count 0, re-scanned stubs 0, bench
     SHA-256 == build_info.binaries.cpulp_bench
  5  every plan TSV hashes to the main / E2a value frozen once in docs/decisions/CHANGELOG.md
     ("FROZEN-SHA256 <relpath> <sha256>", contract assets). M1-R2 L4: the ORDER is frozen per
     campaign, not in CHANGELOG: it must be exactly make_order.py's output for the given order
     seed and pass make_order.validate_order(); run_campaign.py stores the order copy, seed,
     hash and validation result in the campaign directory and refuses resumes with another order.
  6  platform (capture_platform.py, M1-R1 F02): manifest frozen; its platform_id recomputes
     from its own identity fields; == report candidate.platform_id; == platform_id of a fresh
     capture() of this machine; CPU map inside allowed_cpus
  7  CPU map has >= 8 distinct participants
There is no option to skip any condition. Exit status: 0 authorized, 2 rejected.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import re  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import capture_platform  # noqa: E402
import check_source_clean  # noqa: E402
import check_stubs  # noqa: E402
import e0_gate  # noqa: E402
import make_order  # noqa: E402

FROZEN_RE = re.compile(r"^FROZEN-SHA256\s+(\S+)\s+([0-9a-f]{64})\s*$", re.M)
MAIN_TSV = "configs/generated/main_matrix_v1.tsv"
E2A_TSV = "configs/generated/e2a_cells_v1.tsv"
SHA40 = re.compile(r"^[0-9a-f]{40}$")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def read_frozen(source_root):
    """{relpath: sha256} from the FROZEN-SHA256 lines of docs/decisions/CHANGELOG.md."""
    path = os.path.join(source_root, "docs", "decisions", "CHANGELOG.md")
    try:
        with open(path, encoding="utf-8") as f:
            return dict(FROZEN_RE.findall(f.read()))
    except OSError:
        return {}


def parse_cpu_map(value):
    if isinstance(value, (list, tuple)):
        return list(value), None
    if not value:
        return [], None
    try:
        return [int(x) for x in str(value).split(",") if x.strip()], None
    except ValueError:
        return [], "CPU map %r is not a comma-separated list of integers" % value


# ---------------------------------------------------------------- E0 evidence (rules 1-3)
def validate_e0_evidence(report_path, artifacts_root, group_id, registry_path, source_root, state,
                         bench_sha, build_info, info=None):
    """Returns (report or {}, failures)."""
    fails = []
    if not report_path:
        return {}, ["E0 report not provided (--e0-report)"]
    try:
        with open(report_path) as f:
            report = json.load(f)
    except (OSError, ValueError) as e:
        return {}, ["cannot read E0 report: %s" % e]
    if not isinstance(report, dict):
        return {}, ["E0 report is not a JSON object"]
    gid = report.get("e0_group_id")
    if not isinstance(gid, str) or not gid:
        fails.append("E0 report has no e0_group_id")
        gid = ""
    if group_id != gid:
        fails.append("--e0-group-id %r != report e0_group_id %r" % (group_id, gid))
    group_dir = os.path.join(os.path.realpath(artifacts_root), "e0", gid)
    if os.path.realpath(report_path) != os.path.join(group_dir, "e0_report.json"):
        fails.append("E0 report is not <artifacts-root>/e0/<e0_group_id>/e0_report.json (04 §1.1 rule 1)")
    if report.get("schema_version") != "e0_report_v2":
        fails.append("E0 report schema_version %r != e0_report_v2" % report.get("schema_version"))
    gate = report.get("gate")
    if gate not in ("PASS", "PASS_WITH_WAIVERS"):
        fails.append("E0 gate is %r, not PASS / PASS_WITH_WAIVERS" % gate)
    if report.get("failures") != []:
        fails.append("E0 report failures is not an empty list (incomplete evidence)")
    rev = report.get("source_rev")
    if rev != state.get("source_rev") and info is not None:
        info.append("E0 source_rev %s != checkout %s (provenance only; source_tree_sha256 decides, M1-R2 L3)" % (str(rev)[:12], str(state.get("source_rev"))[:12]))
    if not isinstance(rev, str) or not SHA40.match(rev):
        fails.append("E0 report source_rev is not a 40-hex Git SHA")
    elif gid and not gid.startswith("e0-%s-" % rev[:12]):
        fails.append("e0_group_id does not start with e0-<source_rev 12>-")
    if report.get("source_tree_sha256") != state.get("source_tree_sha256"):
        fails.append("E0 report source_tree_sha256 != checkout")
    if report.get("dirty") is not False:
        fails.append("E0 report dirty is not false")

    cand = report.get("candidate")
    if not isinstance(cand, dict):
        fails.append("E0 report has no candidate object")
        cand = {}
    cpreset = cand.get("preset")
    if not str(cpreset).startswith("release-"):
        fails.append("candidate.preset %r is not a release-* variant" % cpreset)
    if cand.get("binary_sha256") != bench_sha:
        fails.append("candidate.binary_sha256 != sha256 of the bench being run (%s)" % bench_sha)
    if cand.get("build_variant_id") != build_info.get("build_variant_id"):
        fails.append("candidate.build_variant_id != build_info.build_variant_id")
    if not cand.get("platform_id"):
        fails.append("candidate.platform_id is missing (no platform binding, M1-R1 F02)")
    if cand.get("stub_count") != 0:
        fails.append("candidate.stub_count = %r (must be 0)" % cand.get("stub_count"))
    if cand.get("fault_injection") is not False or cand.get("trace") is not False:
        fails.append("candidate fault_injection / trace are not both false")

    variants = {}
    for v in report.get("variants") or []:
        if isinstance(v, dict) and v.get("preset"):
            variants[v["preset"]] = v
    if not variants:
        fails.append("E0 report lists no variants")
    elif cpreset not in variants:
        fails.append("candidate preset %r is not among the report variants" % cpreset)

    waivers = report.get("waivers") or []
    waived_ids = set()
    if gate == "PASS" and waivers:
        fails.append("gate PASS but waivers are listed")
    if gate == "PASS_WITH_WAIVERS":
        if not waivers:
            fails.append("gate PASS_WITH_WAIVERS without waivers")
        for w in waivers:
            if w.get("test_id") != e0_gate.TSAN_ID or not all(
                    w.get(k) for k in ("reason", "alternative_evidence", "approved_by", "date")):
                fails.append("invalid waiver %r (only a complete %s waiver is allowed)" % (w.get("test_id"), e0_gate.TSAN_ID))
            else:
                waived_ids.add(w["test_id"])

    reg, reg_err = e0_gate.load_registry(registry_path)
    fails += ["registry: %s" % e for e in reg_err]
    entries = {}
    for t in report.get("tests") or []:
        if isinstance(t, dict):
            entries.setdefault((t.get("id"), t.get("preset")), []).append(t)
    case_hashes = report.get("case_records")
    if not isinstance(case_hashes, dict):
        fails.append("E0 report has no case_records digest map (incomplete evidence)")
        case_hashes = {}
    missing, bad = [], []
    required = 0
    for r in reg:
        for v in r["required"]:
            required += 1
            preset = (cpreset or "candidate") if v == "candidate" else v
            waivable = r["id"] in waived_ids and r["waivable"] == "tsan_only"
            ok_results = ("PASS", "NOT_RUN_WAIVED") if waivable else ("PASS",)
            ents = entries.get((r["id"], preset), [])
            if len(ents) != 1 or ents[0].get("result") not in ok_results:
                missing.append("%s@%s" % (r["id"], preset))
                continue
            key = "%s/%s.%s.json" % (preset, r["id"], preset)
            path = os.path.join(group_dir, "cases", key)
            if key not in case_hashes:
                bad.append("%s: not listed in case_records" % key)
                continue
            if not os.path.isfile(path):
                bad.append("%s: case record file missing" % key)
                continue
            if sha256_file(path) != case_hashes[key]:
                bad.append("%s: case record SHA-256 != report.case_records" % key)
                continue
            try:
                with open(path) as f:
                    rec = json.load(f)
            except (OSError, ValueError) as e:
                bad.append("%s: unreadable (%s)" % (key, e))
                continue
            var = variants.get(preset, {})
            probs = []
            if rec.get("id") != r["id"] or rec.get("variant") != preset:
                probs.append("id/variant")
            want = ("PASS", "NOT_RUN") if waivable else ("PASS",)
            if rec.get("result") not in want:
                probs.append("result %r" % rec.get("result"))
            if rec.get("result") == "PASS" and int(rec.get("checks_executed", 0) or 0) <= 0:
                probs.append("checks_executed 0")
            if rec.get("source_rev") != rev or rec.get("source_tree_sha256") != report.get("source_tree_sha256"):
                probs.append("source identity")
            if rec.get("build_variant_id") != var.get("build_variant_id"):
                probs.append("build_variant_id")
            exe = r["executable"]
            if exe.endswith(".py"):
                script = os.path.join(source_root, exe)
                expect = sha256_file(script) if os.path.isfile(script) else None
                if rec.get("executable") != exe or rec.get("binary_sha256") != expect:
                    probs.append("script identity")
            else:
                rel = "tests/" + exe
                if rec.get("executable") != rel or rec.get("binary_sha256") != (var.get("test_binaries") or {}).get(rel):
                    probs.append("test binary identity")
            if probs:
                bad.append("%s: %s" % (key, ", ".join(probs)))
    if missing:
        fails.append("E0 evidence incomplete: %d of %d required (ID, variant) pairs have no single PASS "
                     "test entry (first: %s)" % (len(missing), required, ", ".join(missing[:5])))
    if bad:
        fails.append("E0 case records do not support the report: %d problems (first: %s)"
                     % (len(bad), "; ".join(bad[:3])))
    return report, fails


# ---------------------------------------------------------------- platform (rule 6)
def check_platform(manifest_path, report, cpu_map, current=None):
    fails = []
    if not manifest_path:
        return ["frozen platform manifest not provided (--platform-json)"]
    try:
        with open(manifest_path) as f:
            plat = json.load(f)
    except (OSError, ValueError) as e:
        return ["cannot read frozen platform manifest: %s" % e]
    pid = plat.get("platform_id")
    if plat.get("frozen") is not True:
        fails.append("platform manifest is not frozen")
    if pid != capture_platform.platform_id_of(plat):
        fails.append("platform manifest platform_id %r does not match its identity fields (%s)"
                     % (pid, capture_platform.platform_id_of(plat)))
    cand_pid = (report.get("candidate") or {}).get("platform_id") if report else None
    if cand_pid != pid:
        fails.append("E0 candidate.platform_id %r != frozen platform_id %r (E0 ran on another platform)" % (cand_pid, pid))
    cur = current if current is not None else capture_platform.capture()
    cur_pid = capture_platform.platform_id_of(cur)
    if cur_pid != pid:
        diff = [k for k in capture_platform.IDENTITY_FIELDS if cur.get(k) != plat.get(k)]
        fails.append("this machine (%s) is not the frozen platform %r; differing fields: %s"
                     % (cur_pid, pid, ", ".join(diff) or "?"))
    for label, allowed_text in (("frozen manifest", plat.get("allowed_cpus")), ("this process", cur.get("allowed_cpus"))):
        allowed = capture_platform.parse_cpu_list(allowed_text)
        if allowed is None:
            fails.append("allowed_cpus of the %s is unknown" % label)
        elif cpu_map and not set(cpu_map) <= allowed:
            fails.append("CPU map %s is not inside allowed_cpus of the %s (%s)" % (cpu_map, label, allowed_text))
    return fails


# ---------------------------------------------------------------- all rules
def check(p, source_state=None, current_platform=None, frozen=None, info=None):
    """p: source_root, artifacts_root, bench, [bench_sha256], build_info, e0_report, e0_group_id,
    plans [(path, sha or None)], order, order_seed, platform_json, cpu_map, [registry],
    [main_tsv, e2a_tsv]. source_state / current_platform / frozen may be injected by tests
    (FIXTURE metadata); the CLI always recomputes them."""
    fails = []
    src = os.path.realpath(p["source_root"])
    art = p.get("artifacts_root")
    err = check_source_clean.check_artifacts_root(art, src)
    if err:
        fails.append(err)
    state = source_state if source_state is not None else check_source_clean.source_state(src)

    bi = {}
    bi_path = p.get("build_info")
    if not bi_path:
        fails.append("build_info.json not provided (--build-info)")
    else:
        try:
            with open(bi_path) as f:
                bi = json.load(f)
        except (OSError, ValueError) as e:
            fails.append("cannot read candidate build_info.json: %s" % e)
    fails += check_source_clean.problems(state, bi.get("source_tree_sha256"))
    if bi and bi.get("source_rev") != state.get("source_rev") and info is not None:
        info.append("build_info source_rev %s != checkout %s (provenance only; source_tree_sha256 decides, M1-R2 L3)"
                    % (str(bi.get("source_rev"))[:12], str(state.get("source_rev"))[:12]))

    bench = p.get("bench")
    bench_sha = sha256_file(bench) if bench and os.path.isfile(bench) else None
    if bench_sha is None:
        fails.append("bench binary not found: %s" % bench)
    elif p.get("bench_sha256") and p["bench_sha256"] != bench_sha:
        fails.append("bench SHA-256 changed between start and preflight")
    if bi:
        if bi.get("binaries", {}).get("cpulp_bench") != bench_sha:
            fails.append("bench SHA-256 != build_info binaries.cpulp_bench")
        if bi.get("fault_injection") is not False:
            fails.append("build_info fault_injection is not false")
        if bi.get("trace") is not False:
            fails.append("build_info trace is not false")
        if bi.get("stub_count") != 0:
            fails.append("build_info stub_count = %r (must be 0)" % bi.get("stub_count"))
        if bench_sha is not None:
            stubs = check_stubs.scan(src, build_dir=os.path.dirname(os.path.realpath(bi_path)), binary=bench)
            if stubs["stub_count"] != 0:
                fails.append("re-scanned stub_count = %d (source %d, binary %d) (must be 0)" % (
                    stubs["stub_count"], stubs["source_stub_count"], stubs["binary_stub_markers"]))

    registry = p.get("registry") or os.path.join(src, "tests", "e0_registry.tsv")
    report, efails = validate_e0_evidence(p.get("e0_report"), art or "/nonexistent", p.get("e0_group_id"),
                                          registry, src, state, bench_sha, bi, info)
    fails += efails

    fz = frozen if frozen is not None else read_frozen(src)
    main_tsv = p.get("main_tsv") or os.path.join(src, MAIN_TSV)
    e2a_tsv = p.get("e2a_tsv") or os.path.join(src, E2A_TSV)
    if not fz.get(MAIN_TSV) or not fz.get(E2A_TSV):
        fails.append("frozen matrix SHA-256 not recorded (FROZEN-SHA256 lines in docs/decisions/CHANGELOG.md)")
    else:
        for path, label in ((main_tsv, MAIN_TSV), (e2a_tsv, E2A_TSV)):
            if not os.path.isfile(path) or sha256_file(path) != fz[label]:
                fails.append("%s does not hash to its frozen value" % label)
    plans = p.get("plans") or []
    if not plans:
        fails.append("no plan TSV given")
    for path, given in plans:
        actual = sha256_file(path) if path and os.path.isfile(path) else None
        if actual is None:
            fails.append("plan not found: %s" % path)
            continue
        if given and given != actual:
            fails.append("plan %s changed between start and preflight" % path)
        if actual not in (fz.get(MAIN_TSV), fz.get(E2A_TSV)):
            fails.append("plan %s hash %s != frozen main / E2a matrix value" % (path, actual[:16]))
    order = p.get("order")
    if not order:
        fails.append("order not provided: formal requires a frozen --order (04 §3.5, M1-R1 F04)")
    elif not os.path.isfile(order):
        fails.append("order file not found: %s" % order)
    else:
        with open(order, newline="") as f:
            order_text = f.read()
        order_sha = hashlib.sha256(order_text.encode()).hexdigest()
        if p.get("order_sha256") and p["order_sha256"] != order_sha:
            fails.append("order SHA-256 changed between start and preflight")
        seed = p.get("order_seed")
        if seed is None or str(seed).strip() == "":
            fails.append("order seed not provided (--order-seed): a formal order must be reproducible (M1-R2 L4)")
        else:
            try:
                expect = make_order.render_order(main_tsv, e2a_tsv, int(seed))
            except (ValueError, OSError, KeyError) as e:
                expect = None
                fails.append("cannot regenerate the order for seed %r: %s" % (seed, e))
            if expect is not None and expect != order_text:
                fails.append("order %s is not make_order.py's output for seed %s" % (order_sha[:16], seed))
        errs = make_order.validate_order(order_text, main_tsv, e2a_tsv)
        if errs:
            fails.append("order is not a complete block-balanced order: %d problems (first: %s)"
                         % (len(errs), "; ".join(errs[:3])))

    cpu_map, cerr = parse_cpu_map(p.get("cpu_map"))
    if cerr:
        fails.append(cerr)
    fails += check_platform(p.get("platform_json"), report, cpu_map, current_platform)
    if len(set(cpu_map)) != len(cpu_map):
        fails.append("CPU map has duplicate CPUs")
    if len(set(cpu_map)) < 8:
        fails.append("CPU map has %d participants (< 8, 04 §1.1 rule 7)" % len(set(cpu_map)))
    return fails


def main():
    root = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--source-root", default=root)
    ap.add_argument("--artifacts-root", required=True)
    ap.add_argument("--bench", required=True)
    ap.add_argument("--bench-sha256", default=None)
    ap.add_argument("--build-info", default=None)
    ap.add_argument("--e0-report", default=None)
    ap.add_argument("--e0-group-id", default=None)
    ap.add_argument("--plan", action="append", default=[])
    ap.add_argument("--plan-sha256", action="append", default=[])
    ap.add_argument("--order", default=None)
    ap.add_argument("--order-sha256", default=None)
    ap.add_argument("--order-seed", default=None)
    ap.add_argument("--platform-json", default=None)
    ap.add_argument("--cpu-map", default="")
    ap.add_argument("--entry", default="cli", help="label of the caller (cpulp_bench, run_campaign, cli)")
    a = ap.parse_args()
    if os.path.realpath(a.source_root) != root:
        print("REJECT formal: --source-root %s is not the checkout containing this script (%s)" % (a.source_root, root))
        return 2
    shas = a.plan_sha256 + [None] * (len(a.plan) - len(a.plan_sha256))
    p = {"source_root": root, "artifacts_root": a.artifacts_root, "bench": a.bench,
         "bench_sha256": a.bench_sha256, "build_info": a.build_info, "e0_report": a.e0_report,
         "e0_group_id": a.e0_group_id, "plans": list(zip(a.plan, shas)), "order": a.order,
         "order_sha256": a.order_sha256, "order_seed": a.order_seed, "platform_json": a.platform_json,
         "cpu_map": a.cpu_map}
    info = []
    fails = check(p, info=info)
    for f in fails:
        print("REJECT formal: %s" % f)
    for i in info:
        print("INFO %s" % i)
    print("FORMAL PREFLIGHT (%s): %s (%d failed conditions)" % (a.entry, "AUTHORIZED" if not fails else "REJECTED", len(fails)))
    return 0 if not fails else 2


if __name__ == "__main__":
    sys.exit(main())
