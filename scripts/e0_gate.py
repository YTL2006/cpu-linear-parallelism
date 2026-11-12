#!/usr/bin/env python3
"""E0 evidence-group gate (05 §7; R1.1 N04; errata C1, C2, C3). Owner: A (WP-0 Starter).
Stdlib only.

  e0_gate.py --check-registry [--registry tests/e0_registry.tsv] [--contract docs/contracts/E0_TESTS.md]
      Registry vs contract ID sets, columns, labels, waivable rules, executables (E0-U-GATE-04).

  e0_gate.py --builds build/dev-debug ... --candidate build/<release-*>/bin/cpulp_bench
             --artifacts-root ABS [--results-root ABS] [--out FILE] [--waivers FILE]
      Judges ONLY from per-case result records (never from CTest exit codes):
        <results-root>/<preset>/<ID>.<preset>.json, default results-root <artifacts-root>/e0-cases
      and rejects: missing / duplicated / unknown records, records whose file name and content
      disagree, NOT_RUN outside the TSan waiver, checks_executed == 0, and any identity mismatch
      (build_variant_id, binary_sha256 vs build_info.json, source_rev / source_tree_sha256 of the
      record vs the group; errata C3). Group rules: same source_rev and source_tree_sha256 for all
      variants, equal to the recomputed value; Git checkout and clean; candidate is a release-*
      variant with stub_count 0 (re-scanned, errata C2), fault_injection and trace false.
      Writes e0_report.json under <artifacts-root>/e0/<e0_group_id>/ (never in the checkout) and
      copies the case records used. Exit 0 for PASS / PASS_WITH_WAIVERS, 1 for FAIL, 2 for usage.

  M1-R1 additions:
    F02 platform binding: --candidate-platform <capture_platform.py manifest> names the execution
      environment of the candidate's E0 cases. The gate recomputes its platform_id from the
      manifest's identity fields and from a fresh capture() of the machine the gate runs on (the
      gate must run where the candidate cases ran); both must agree, otherwise FAIL. The result
      is candidate.platform_id. It is never read from build_info.json, which is a pure
      compile identity. Dev / sanitizer / trace variants are not platform-bound (05 §7.1).
    F05 every file listed in each variant's build_info.json "binaries" is re-hashed on disk;
      a missing or replaced executable (e.g. a test binary swapped after its run) is a FAIL.
    The report lists the SHA-256 of every copied case record (case_records) so that
    formal_preflight.py can verify the complete evidence, not only the gate field.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import datetime  # noqa: E402
import glob  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import re  # noqa: E402
import shutil  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import capture_platform  # noqa: E402
import check_source_clean  # noqa: E402
import check_stubs  # noqa: E402

REGISTRY_COLUMNS = ["id", "executable", "case_selector", "label", "required_variants", "waivable", "owner"]
LABELS = {"unit", "integration", "stress", "tsan", "config"}
VARIANTS = {"dev-debug", "dev-asan", "dev-tsan", "trace", "release-portable", "release-avx2", "candidate"}
TSAN_ID = "E0-S-TSAN-01"
ID_RE = re.compile(r"^E0-[A-Z]+-[A-Z0-9]+-\d+$")
CONTRACT_ROW_RE = re.compile(r"^\|\s*(E0-[A-Z]+-[A-Z0-9]+-\d+)\s*\|", re.M)
PY_CASES = "tests/support/py_cases.py"


def repo_root_default():
    return os.path.dirname(os.path.dirname(os.path.realpath(__file__)))


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


# ---------------------------------------------------------------- registry
def load_registry(path):
    rows, errors = [], []
    with open(path) as f:
        lines = [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    if not lines or lines[0].split("\t") != REGISTRY_COLUMNS:
        return [], ["%s: header must be %s" % (path, "\\t".join(REGISTRY_COLUMNS))]
    for n, line in enumerate(lines[1:], 2):
        f = line.split("\t")
        if len(f) != len(REGISTRY_COLUMNS):
            errors.append("%s row %d: %d columns" % (path, n, len(f)))
            continue
        row = dict(zip(REGISTRY_COLUMNS, f))
        row["required"] = [v for v in row["required_variants"].split(";") if v]
        rows.append(row)
    return rows, errors


def contract_ids(path):
    with open(path, encoding="utf-8") as f:
        return CONTRACT_ROW_RE.findall(f.read())


def check_registry(registry_path, contract_path, source_root):
    rows, errors = load_registry(registry_path)
    ids = [r["id"] for r in rows]
    dup = sorted(set(i for i in ids if ids.count(i) > 1))
    if dup:
        errors.append("duplicate registry IDs: %s" % ", ".join(dup))
    for r in rows:
        if not ID_RE.match(r["id"]):
            errors.append("%s: malformed ID" % r["id"])
        if r["label"] not in LABELS:
            errors.append("%s: unknown label %r" % (r["id"], r["label"]))
        if not r["required"] or any(v not in VARIANTS for v in r["required"]):
            errors.append("%s: bad required_variants %r" % (r["id"], r["required_variants"]))
        want = "tsan_only" if r["id"] == TSAN_ID else "no"
        if r["waivable"] != want:
            errors.append("%s: waivable must be %r" % (r["id"], want))
        if r["case_selector"] != r["id"]:
            errors.append("%s: case_selector %r differs from id" % (r["id"], r["case_selector"]))
        exe = r["executable"]
        if exe.endswith(".py"):
            ok = os.path.isfile(os.path.join(source_root, exe))
        else:
            ok = any(os.path.isfile(os.path.join(source_root, "tests", d, exe + ".cpp"))
                     for d in ("unit", "integration", "stress"))
        if not ok:
            errors.append("%s: executable source for %r not found" % (r["id"], exe))
    doc = contract_ids(contract_path)
    doc_dup = sorted(set(i for i in doc if doc.count(i) > 1))
    if doc_dup:
        errors.append("duplicate IDs in contract: %s" % ", ".join(doc_dup))
    missing = sorted(set(doc) - set(ids))
    extra = sorted(set(ids) - set(doc))
    if missing:
        errors.append("in contract but not in registry: %s" % ", ".join(missing))
    if extra:
        errors.append("in registry but not in contract: %s" % ", ".join(extra))
    return len(rows), len(set(doc)), errors


# ---------------------------------------------------------------- gate
def load_build(build_dir):
    with open(os.path.join(build_dir, "build_info.json")) as f:
        bi = json.load(f)
    return {"dir": os.path.realpath(build_dir), "info": bi, "preset": bi.get("preset")}


def load_records(results_root, presets, registry_ids):
    """Returns (records keyed by (id, variant), problems)."""
    records, problems = {}, []
    for preset in presets:
        for path in sorted(glob.glob(os.path.join(results_root, preset, "*.json"))):
            try:
                with open(path) as f:
                    rec = json.load(f)
            except (OSError, ValueError) as e:
                problems.append("unreadable case record %s: %s" % (path, e))
                continue
            rid, var = rec.get("id"), rec.get("variant")
            if os.path.basename(path) != "%s.%s.json" % (rid, var) or var != preset:
                problems.append("case record %s does not match its id/variant (%s, %s)" % (path, rid, var))
                continue
            if rid not in registry_ids:
                problems.append("unknown E0 ID %s in %s (not in registry)" % (rid, path))
                continue
            key = (rid, var)
            if key in records:
                problems.append("duplicate case record for %s@%s" % key)
                continue
            rec["_path"] = path
            records[key] = rec
    # A second copy of the same (id, variant) under another name is also a duplicate.
    for preset in presets:
        seen = {}
        for path in sorted(glob.glob(os.path.join(results_root, preset, "*.json"))):
            try:
                with open(path) as f:
                    rec = json.load(f)
            except (OSError, ValueError):
                continue
            key = (rec.get("id"), rec.get("variant"))
            if key in seen and seen[key] != path:
                problems.append("duplicate case record for %s@%s (%s, %s)" % (key[0], key[1], seen[key], path))
            seen.setdefault(key, path)
    return records, sorted(set(problems))


def validate_waivers(waivers, results):
    """Returns (valid waiver for TSAN or None, problems)."""
    problems, valid = [], None
    for w in waivers or []:
        if w.get("test_id") != TSAN_ID:
            problems.append("waiver for %r is not allowed (only %s, 05 §7.3)" % (w.get("test_id"), TSAN_ID))
            continue
        missing = [k for k in ("reason", "alternative_evidence", "approved_by", "date") if not w.get(k)]
        if missing:
            problems.append("TSan waiver lacks %s" % ", ".join(missing))
            continue
        for ev in w["alternative_evidence"]:
            tid, _, var = ev.partition("@")
            if results.get((tid, var)) != "PASS":
                problems.append("waiver alternative evidence %s is not PASS" % ev)
        if not problems:
            valid = w
    return valid, problems


def bind_platform(manifest, current=None):
    """M1-R1 F02. Returns (platform_id or None, problems)."""
    if manifest is None:
        return None, ["candidate platform binding missing: pass --candidate-platform <capture_platform.py output> "
                      "captured where the candidate's E0 cases ran"]
    problems = []
    pid = manifest.get("platform_id")
    recomputed = capture_platform.platform_id_of(manifest)
    if pid != recomputed:
        problems.append("candidate platform manifest platform_id %r != recomputed %r (edited manifest?)" % (pid, recomputed))
    cur = current if current is not None else capture_platform.capture()
    cur_pid = capture_platform.platform_id_of(cur)
    if cur_pid != recomputed:
        problems.append("gate runs on %s, not on the candidate platform %s: run the gate where the candidate "
                        "E0 cases ran" % (cur_pid, recomputed))
    return (pid if not problems else None), problems


def write_group(report, records, out):
    """Writes <group>/cases/<variant>/<ID>.<variant>.json copies and the report with the SHA-256
    of every copied record (report["case_records"]). `out` must not exist."""
    group_dir = os.path.dirname(out)
    os.makedirs(group_dir, exist_ok=True)
    digests = {}
    for (rid, var), rec in sorted(records.items()):
        dst = os.path.join(group_dir, "cases", var)
        os.makedirs(dst, exist_ok=True)
        name = "%s.%s.json" % (rid, var)
        shutil.copy2(rec["_path"], os.path.join(dst, name))
        digests["%s/%s" % (var, name)] = sha256_file(os.path.join(dst, name))
    report["case_records_copied_to"] = os.path.join(group_dir, "cases")
    report["case_records"] = digests
    with open(out, "x") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")


def evaluate(builds, candidate, registry_path, results_root, source_root, waivers=None,
             source_state=None, date=None, seq=1, candidate_platform=None, current_platform=None):
    """Core gate. `source_state` and `current_platform` may be injected by tests (synthetic
    metadata); the CLI always recomputes them. `candidate_platform` is the parsed
    --candidate-platform manifest (M1-R1 F02) or None."""
    failures = []
    source_root = os.path.realpath(source_root)
    state = source_state if source_state is not None else check_source_clean.source_state(source_root)
    if not state.get("git"):
        failures.append("source is not a Git checkout (source_rev %s); formal identity cannot be proven"
                        % state.get("source_rev"))
    if state.get("dirty") is not False:
        failures.append("source tree dirty = %r (must be false)" % state.get("dirty"))
    if state.get("ignored_in_source"):
        failures.append("ignored files inside source directories: %s" % state["ignored_in_source"][:5])

    loaded = []
    for b in builds:
        try:
            loaded.append(load_build(b))
        except (OSError, ValueError) as e:
            failures.append("cannot read build_info.json in %s: %s" % (b, e))
    presets = [b["preset"] for b in loaded]
    if len(presets) != len(set(presets)):
        failures.append("duplicate presets in --builds: %s" % presets)
    for b in loaded:
        bi = b["info"]
        if bi.get("source_rev") != state.get("source_rev"):
            failures.append("%s: source_rev %s != group %s" % (b["preset"], bi.get("source_rev"), state.get("source_rev")))
        if bi.get("source_tree_sha256") != state.get("source_tree_sha256"):
            failures.append("%s: source_tree_sha256 %s != recomputed %s" % (
                b["preset"], bi.get("source_tree_sha256"), state.get("source_tree_sha256")))
        if bi.get("dirty") is not False:
            failures.append("%s: build_info dirty = %r" % (b["preset"], bi.get("dirty")))
        # M1-R1 F05: the executables on disk must still be the ones build_info recorded.
        for rel, recorded in sorted(bi.get("binaries", {}).items()):
            path = os.path.join(b["dir"], "bin", rel)
            if not os.path.isfile(path):
                failures.append("%s: bin/%s listed in build_info is missing on disk" % (b["preset"], rel))
            elif sha256_file(path) != recorded:
                failures.append("%s: on-disk sha256 of bin/%s != build_info binaries (replaced after build?)"
                                % (b["preset"], rel))

    # ---- candidate ----
    cand = None
    cand_real = os.path.realpath(candidate) if candidate else None
    for b in loaded:
        if cand_real and os.path.realpath(os.path.join(b["dir"], "bin", "cpulp_bench")) == cand_real:
            cand = b
    cand_info = {}
    if cand is None:
        failures.append("candidate %s is not the cpulp_bench of any --builds variant" % candidate)
    else:
        bi = cand["info"]
        cand_sha = sha256_file(cand_real)
        stubs = check_stubs.scan(source_root, build_dir=cand["dir"], binary=cand_real)
        plat_id, plat_problems = bind_platform(candidate_platform, current_platform)
        failures += plat_problems
        cand_info = {"preset": cand["preset"], "build_variant_id": bi.get("build_variant_id"),
                     "binary_sha256": cand_sha, "platform_id": plat_id,
                     "platform_binding": "gate-time capture equality (M1-R1 F02)",
                     "stub_count": stubs["stub_count"], "source_stub_count": stubs["source_stub_count"],
                     "binary_stub_markers": stubs["binary_stub_markers"],
                     "fault_injection": bi.get("fault_injection"), "trace": bi.get("trace")}
        if not str(cand["preset"]).startswith("release-"):
            failures.append("candidate preset %s is not a release-* variant" % cand["preset"])
        if bi.get("binaries", {}).get("cpulp_bench") != cand_sha:
            failures.append("candidate binary sha256 %s != build_info binaries.cpulp_bench" % cand_sha)
        if stubs["stub_count"] != 0 or bi.get("stub_count") != 0:
            failures.append("candidate stub_count = %d (source %d, binary %d; build_info %s) — must be 0"
                            % (stubs["stub_count"], stubs["source_stub_count"], stubs["binary_stub_markers"],
                               bi.get("stub_count")))
        if stubs["bypass_violations"]:
            failures.append("bypass of stub macros: %s" % stubs["bypass_violations"][:3])
        if bi.get("fault_injection") is not False:
            failures.append("candidate fault_injection = %r" % bi.get("fault_injection"))
        if bi.get("trace") is not False:
            failures.append("candidate trace = %r" % bi.get("trace"))

    # ---- registry and case records ----
    reg, reg_err = load_registry(registry_path)
    failures += reg_err
    reg_ids = {r["id"] for r in reg}
    by_preset = {b["preset"]: b for b in loaded}
    records, rec_problems = load_records(results_root, presets, reg_ids)
    failures += rec_problems
    statuses = {k: r.get("result") for k, r in records.items()}
    waiver, waiver_problems = validate_waivers(waivers, statuses)
    failures += waiver_problems
    tests, waived = [], []
    counts = {p: {"pass": 0, "fail": 0, "not_run": 0, "missing": 0} for p in presets}
    for r in reg:
        for v in r["required"]:
            preset = cand["preset"] if (v == "candidate" and cand) else v
            entry = {"id": r["id"], "preset": preset, "required_as": v, "result": "MISSING", "reason": ""}
            rec = records.get((r["id"], preset))
            if preset not in by_preset:
                entry["reason"] = "required variant %s not in --builds" % v
                failures.append("%s@%s: required variant not in the evidence group" % (r["id"], v))
            elif rec is None:
                entry["reason"] = "no case result record"
                failures.append("%s@%s: missing case result" % (r["id"], preset))
                counts[preset]["missing"] += 1
            else:
                bi = by_preset[preset]["info"]
                entry["result"] = rec.get("result")
                entry["reason"] = rec.get("reason", "")
                problems = []
                if rec.get("build_variant_id") != bi.get("build_variant_id"):
                    problems.append("build_variant_id %s != %s" % (rec.get("build_variant_id"), bi.get("build_variant_id")))
                if rec.get("source_rev") != state.get("source_rev"):
                    problems.append("source_rev %s != group" % rec.get("source_rev"))
                if rec.get("source_tree_sha256") != state.get("source_tree_sha256"):
                    problems.append("source_tree_sha256 %s != group" % rec.get("source_tree_sha256"))
                exe = r["executable"]
                if exe.endswith(".py"):
                    script = os.path.join(source_root, exe)
                    expect = sha256_file(script) if os.path.isfile(script) else None
                    if rec.get("executable") != exe or rec.get("binary_sha256") != expect:
                        problems.append("script identity mismatch (%s)" % rec.get("executable"))
                else:
                    rel = "tests/" + exe
                    if rec.get("executable") != rel:
                        problems.append("executable %s != registry %s" % (rec.get("executable"), rel))
                    if rec.get("binary_sha256") != bi.get("binaries", {}).get(rel):
                        problems.append("binary_sha256 does not match build_info binaries[%s]" % rel)
                result = rec.get("result")
                if result == "PASS" and int(rec.get("checks_executed", 0)) <= 0:
                    problems.append("PASS with checks_executed = 0")
                if problems:
                    failures.append("%s@%s: %s" % (r["id"], preset, "; ".join(problems)))
                    entry["result"] = "FAIL" if result == "PASS" else result
                    entry["reason"] = "; ".join(problems)
                if result == "PASS" and not problems:
                    counts[preset]["pass"] += 1
                elif result == "NOT_RUN":
                    counts[preset]["not_run"] += 1
                    if r["id"] == TSAN_ID and r["waivable"] == "tsan_only" and waiver is not None:
                        entry["result"] = "NOT_RUN_WAIVED"
                        waived.append(dict(waiver, status="NOT_RUN_WAIVED"))
                    else:
                        failures.append("%s@%s: NOT_RUN (%s)" % (r["id"], preset, rec.get("reason", "")))
                elif result != "PASS":
                    counts[preset]["fail"] += 1
                    failures.append("%s@%s: %s (%s)" % (r["id"], preset, result, rec.get("reason", "")))
                else:
                    counts[preset]["fail"] += 1   # PASS record with an identity problem
            tests.append(entry)

    gate = "FAIL" if failures else ("PASS_WITH_WAIVERS" if waived else "PASS")
    day = date or datetime.date.today().strftime("%Y%m%d")
    rev = str(state.get("source_rev"))
    report = {
        "schema_version": "e0_report_v2",
        "e0_group_id": "e0-%s-%s-%d" % (rev[:12], day, seq),
        "source_rev": state.get("source_rev"),
        "dirty": state.get("dirty"),
        "source_tree_sha256": state.get("source_tree_sha256"),
        "variants": [{"preset": b["preset"], "build_variant_id": b["info"].get("build_variant_id"),
                      "platform_id": cand_info.get("platform_id") if cand and b is cand else None,
                      "test_binaries": {k: v for k, v in b["info"].get("binaries", {}).items() if k.startswith("tests/")},
                      "counts": counts.get(b["preset"], {})} for b in loaded],
        "candidate": cand_info,
        "tests": tests,
        "waivers": waived,
        "fp32_bitwise_parity": {"match": 0, "mismatch": 0, "mismatch_cases": [],
                                "note": "not collected by the M1 skeleton"},
        "errata": ["M1-C1 external case-result path", "M1-C2 candidate-scoped stub scan",
                   "M1-C3 per-case source identity"],
        "failures": failures,
        "gate": gate,
    }
    return report, records


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--source-root", default=repo_root_default())
    ap.add_argument("--registry", default=None)
    ap.add_argument("--contract", default=None)
    ap.add_argument("--check-registry", action="store_true")
    ap.add_argument("--builds", nargs="*", default=[])
    ap.add_argument("--candidate", default=None)
    ap.add_argument("--artifacts-root", default=None)
    ap.add_argument("--results-root", default=None)
    ap.add_argument("--out", default=None)
    ap.add_argument("--waivers", default=None)
    ap.add_argument("--candidate-platform", default=None,
                    help="capture_platform.py manifest of the machine where the candidate's E0 cases ran (M1-R1 F02)")
    ap.add_argument("--seq", type=int, default=1)
    a = ap.parse_args()
    src = os.path.realpath(a.source_root)
    registry = a.registry or os.path.join(src, "tests", "e0_registry.tsv")

    if a.check_registry:
        contract = a.contract or os.path.join(src, "docs", "contracts", "E0_TESTS.md")
        n_reg, n_doc, errors = check_registry(registry, contract, src)
        print("registry IDs %d, contract IDs %d (%s)" % (n_reg, n_doc, contract))
        for e in errors:
            print("ERROR %s" % e)
        print("RESULT: %s" % ("OK" if not errors else "FAIL"))
        return 0 if not errors else 1

    if not a.builds or not a.candidate or not a.artifacts_root:
        ap.error("--builds, --candidate and --artifacts-root are required")
    err = check_source_clean.check_artifacts_root(a.artifacts_root, src)
    if err:
        print("REJECT %s" % err)
        return 2
    art = os.path.realpath(a.artifacts_root)
    results_root = a.results_root or os.path.join(art, "e0-cases")
    if check_source_clean.path_inside(results_root, src):
        print("REJECT results root %s is inside the source checkout (errata C1)" % results_root)
        return 2
    waivers = None
    if a.waivers:
        with open(a.waivers) as f:
            waivers = json.load(f)
    cand_plat = None
    if a.candidate_platform:
        with open(a.candidate_platform) as f:
            cand_plat = json.load(f)
    report, records = evaluate(a.builds, a.candidate, registry, results_root, src, waivers, seq=a.seq,
                               candidate_platform=cand_plat)
    out = a.out or os.path.join(art, "e0", report["e0_group_id"], "e0_report.json")
    if not check_source_clean.path_inside(out, art) or check_source_clean.path_inside(out, src):
        print("REJECT --out must be inside the artifacts root and outside the checkout: %s" % out)
        return 2
    if os.path.exists(out):
        print("REJECT %s already exists (use --seq to start a new group)" % out)
        return 2
    write_group(report, records, out)
    for p in report["variants"]:
        print("variant %-16s %s" % (p["preset"], p["counts"]))
    print("candidate %s" % json.dumps(report["candidate"], sort_keys=True))
    shown = report["failures"][:25]
    for fl in shown:
        print("FAILURE %s" % fl)
    if len(report["failures"]) > len(shown):
        print("... %d more failures (see report)" % (len(report["failures"]) - len(shown)))
    print("e0_group_id %s" % report["e0_group_id"])
    print("report %s" % out)
    print("GATE: %s" % report["gate"])
    return 0 if report["gate"] != "FAIL" else 1


if __name__ == "__main__":
    sys.exit(main())
