#!/usr/bin/env python3
"""Python-side E0 cases of the Starter (05 §3.8): E0-U-CFG-01/03, E0-U-RAW-02/03,
E0-U-STUB-01..04, E0-U-GATE-01..05. Owner: A (WP-0 Starter). Stdlib only.

  py_cases.py --case <ID> --variant <preset> --build-dir <build> [--list]

Same contract as the C++ harness: PASS (0) / FAIL (1) / NOT_RUN (77); unknown ID -> 2; zero
executed checks -> FAIL; one record per run in $CPULP_E0_RESULTS_DIR/<ID>.<variant>.json, which
must be outside the checkout (errata C1), carrying source and script identity (errata C3).

Every negative test is paired with a positive control on the same synthetic input, so a guard
that always fails cannot pass these cases. All formal-guard inputs are synthetic fixtures
(synthetic source metadata injected through the module APIs); no real campaign is touched.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import csv  # noqa: E402
import datetime  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import shutil  # noqa: E402
import subprocess  # noqa: E402
import traceback  # noqa: E402

SRC = os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))
SCRIPTS = os.path.join(SRC, "scripts")
FIX = os.path.join(SRC, "tests", "fixtures")
sys.path.insert(0, SCRIPTS)
import capture_platform  # noqa: E402
import check_source_clean  # noqa: E402
import e0_gate  # noqa: E402
import formal_preflight  # noqa: E402
import make_order  # noqa: E402
import validate_raw  # noqa: E402

SELF_REL = "tests/support/py_cases.py"
CASES = {}


class NotRun(Exception):
    pass


class Ctx:
    def __init__(self, case_id, build_dir):
        self.id, self.build_dir = case_id, build_dir
        self.checks, self.failures = 0, []

    def check(self, ok, what):
        self.checks += 1
        if not ok:
            self.failures.append(what)
            print("CHECK failed: %s" % what, file=sys.stderr)

    def tmp(self, name=""):
        base = os.environ.get("CPULP_TEST_TMPDIR") or os.environ.get("TMPDIR") or "/tmp"
        d = os.path.join(base, "%s-%d" % (self.id, os.getpid()), name)
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        return d


def case(cid):
    def deco(fn):
        CASES[cid] = fn
        return fn
    return deco


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


def py(script, *args):
    r = subprocess.run([sys.executable, "-B", os.path.join(SCRIPTS, script)] + list(args),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    return r.returncode, r.stdout


# ------------------------------------------------------------------ CFG
@case("E0-U-CFG-01")
def cfg01(c):
    rc, out = py("expand_matrix.py", "--check")
    c.check(rc == 0, "expand_matrix --check exit 0")
    for k, v in (("E1", 108), ("E2_new", 30), ("E3_new", 26), ("main_total", 164),
                 ("operator", 138), ("compute", 26), ("E2a_cells", 18)):
        c.check("%-11s %d" % (k, v) in out, "count %s = %d" % (k, v))
    c.check("RESULT: OK" in out, "structure checks OK")
    # Negative control: a spec whose expected count differs must be rejected.
    spec = json.load(open(os.path.join(SRC, "configs", "matrix_v1.json")))
    spec["expected_counts"]["E1"] = 107
    bad = os.path.join(c.tmp(), "matrix_bad.json")
    json.dump(spec, open(bad, "w"))
    rc, out = py("expand_matrix.py", "--check", "--matrix", bad)
    c.check(rc != 0 and "count E1 = 108, expected 107" in out, "wrong expected count is rejected")


@case("E0-U-CFG-03")
def cfg03(c):
    d = c.tmp()
    a, b, other = (os.path.join(d, n) for n in ("a.tsv", "b.tsv", "c.tsv"))
    for out, seed in ((a, "12345"), (b, "12345"), (other, "999")):
        rc, _ = py("make_order.py", "--campaign", "t", "--seed", seed, "--out", out)
        c.check(rc == 0, "make_order exit 0 (seed %s)" % seed)
    c.check(open(a, "rb").read() == open(b, "rb").read(), "same seed -> bitwise identical order")
    c.check(open(a, "rb").read() != open(other, "rb").read(), "different seed -> different order")
    blocks = {}
    for tsv in ("main_matrix_v1.tsv", "e2a_cells_v1.tsv"):
        with open(os.path.join(SRC, "configs", "generated", tsv), newline="") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                blocks.setdefault(row["process_block"], []).extend([row["config_id"]] * (
                    int(row["timed"]) if row["scope"] == "seq" else 1))
    got = {}
    with open(a, newline="") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            got.setdefault((row["replicate"], row["block"]), []).append((int(row["position"]), row["config_id"]))
    ok = True
    for block, ids in blocks.items():
        reps = ["b%d" % i for i in range(1, 7)] if block == "e2a" else ["r%d" % i for i in range(1, 7)]
        for rep in reps:
            items = sorted(got.get((rep, block), []))
            ok = ok and [p for p, _ in items] == list(range(len(ids))) and sorted(x for _, x in items) == sorted(ids)
    c.check(ok, "every (replicate, block) is a complete permutation of the block")
    c.check(len(got) == 9 * 6 + 6, "9 main blocks x 6 replicates + E2a x 6 blocks")


# ------------------------------------------------------------------ RAW
def raw_row(**kw):
    r = {k: "" for k in validate_raw.COLUMNS}
    r.update(schema_version="raw_v1", mode="e0", campaign_id="c", replicate_id="r1",
             process_block_id="q-m8", session_id="c-r1-q-m8", matrix_version="matrix_v1",
             config_id="q-m8-fp32-pool-n-p4-op", experiments="E1;E2;E3", family="q", m="8", k="2048",
             n="2048", dtype="fp32", executor="pool", partition="n", requested_p="4",
             scope="operator_preallocated_v1", sample_kind="timed", sample_index="0", sequence_r="0",
             elapsed_ns="100", correctness="not_checked", status="valid", error_code="ok", sys_errno="0")
    r.update(kw)
    return r


def write_csv(path, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=validate_raw.COLUMNS)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    return path


@case("E0-U-RAW-02")
def raw02(c):
    d = c.tmp()
    good = [raw_row(), raw_row(sample_index="1")]
    rc, out = py("validate_raw.py", write_csv(os.path.join(d, "good.csv"), good))
    c.check(rc == 0, "positive control: valid file accepted")
    rc, out = py("validate_raw.py", write_csv(os.path.join(d, "dup.csv"), good + [raw_row()]))
    c.check(rc != 0 and "duplicate key" in out, "duplicate row rejected")
    rc, out = py("validate_raw.py", write_csv(os.path.join(d, "coll.csv"), good + [raw_row(sample_index="2", family="up")]))
    c.check(rc != 0 and "identity collision" in out, "identity collision rejected")
    rc, out = py("validate_raw.py", write_csv(os.path.join(d, "enum.csv"), good + [raw_row(sample_index="3", status="skipped")]))
    c.check(rc != 0 and "unknown status value 'skipped'" in out, "unknown enum rejected")
    rc, out = py("validate_raw.py", write_csv(os.path.join(d, "code.csv"), good + [raw_row(sample_index="4", error_code="kinda_ok")]))
    c.check(rc != 0 and "unknown error_code" in out, "unknown error_code rejected")


@case("E0-U-RAW-03")
def raw03(c):
    d = c.tmp()
    rows = [raw_row(), raw_row(sample_index="1", status="invalid", error_code="validation_failed"),
            raw_row(sample_index="2", status="not_run", error_code="not_implemented", elapsed_ns="")]
    rc, out = py("validate_raw.py", "--json", write_csv(os.path.join(d, "mixed.csv"), rows))
    c.check(rc == 0, "invalid and not_run rows are valid raw data")
    res = json.loads(out)
    c.check(res["summary"]["rows"] == 3, "all 3 rows kept")
    c.check(res["summary"]["status"] == {"valid": 1, "invalid": 1, "not_run": 1}, "status counts preserved")


# ------------------------------------------------------------------ synthetic evidence group
def synthetic_platform(**overrides):
    """FIXTURE platform manifest (capture_platform.py format), frozen, platform_id recomputed."""
    m = {"schema_version": "platform_v1", "frozen": True, "cpu_model": "FIXTURE CPU", "isa_flags": ["avx2"],
         "sockets": "1", "cores": "16", "threads_per_core": "1", "numa_nodes": "1", "allowed_cpus": "0-15"}
    m.update(overrides)
    m["platform_id"] = capture_platform.platform_id_of(m)
    return m


class Synth:
    """A complete synthetic E0 evidence group that PASSes, so each test can break one thing.
    Everything here is FIXTURE metadata; a PASS of this group is never a genuine E0 PASS."""

    def __init__(self, base, candidate_source):
        self.base = base
        self.src = os.path.join(base, "src")
        self.art = os.path.join(base, "art")
        os.makedirs(os.path.join(self.src, "src"))
        os.makedirs(self.art)
        with open(os.path.join(self.src, "src", "core.cpp"), "w") as f:
            f.write("// synthetic source, no stubs\n")
        self.state = {"git": True, "dirty": False, "source_rev": "a" * 40,
                      "source_tree_sha256": "b" * 64, "ignored_in_source": []}
        self.builds = {}
        for preset in ("dev-debug", "release-portable"):
            bdir = os.path.join(base, "build", preset)
            os.makedirs(os.path.join(bdir, "bin", "tests"))
            bins = {}
            for rel, content in (("cpulp_bench", "synthetic bench " + preset),
                                 ("tests/fake_test", "synthetic test " + preset)):
                p = os.path.join(bdir, "bin", rel)
                with open(p, "w") as f:
                    f.write(content)
                bins[rel] = sha256_file(p)
            with open(os.path.join(bdir, "candidate_sources.txt"), "w") as f:
                f.write(candidate_source + "\n")
            info = {"preset": preset, "source_rev": self.state["source_rev"], "dirty": False, "git": True,
                    "source_tree_sha256": self.state["source_tree_sha256"],
                    "build_variant_id": "bv-" + hashlib.sha256(preset.encode()).hexdigest()[:16],
                    "binaries": bins, "stub_count": 0, "fault_injection": False, "trace": False,
                    "platform_id": "plat-synthetic"}
            self.builds[preset] = (bdir, info)
            self.save_info(preset)
        self.registry = os.path.join(base, "registry.tsv")
        with open(self.registry, "w") as f:
            f.write("\t".join(e0_gate.REGISTRY_COLUMNS) + "\n")
            f.write("E0-U-SYN-01\tfake_test\tE0-U-SYN-01\tunit\tdev-debug\tno\tA\n")
            f.write("E0-U-SYN-02\tfake_test\tE0-U-SYN-02\tunit\tdev-debug;candidate\tno\tA\n")
        self.results = os.path.join(base, "results")
        for cid, preset in (("E0-U-SYN-01", "dev-debug"), ("E0-U-SYN-02", "dev-debug"),
                            ("E0-U-SYN-02", "release-portable")):
            self.write_record(cid, preset)
        self.platform = synthetic_platform()

    def save_info(self, preset):
        bdir, info = self.builds[preset]
        with open(os.path.join(bdir, "build_info.json"), "w") as f:
            json.dump(info, f)

    def record_path(self, cid, preset):
        return os.path.join(self.results, preset, "%s.%s.json" % (cid, preset))

    def write_record(self, cid, preset, **overrides):
        bdir, info = self.builds[preset]
        rec = {"schema_version": "e0_case_result_v1", "id": cid, "variant": preset,
               "executable": "tests/fake_test", "build_variant_id": info["build_variant_id"],
               "binary_sha256": info["binaries"]["tests/fake_test"], "source_rev": self.state["source_rev"],
               "source_tree_sha256": self.state["source_tree_sha256"], "result": "PASS",
               "checks_executed": 3, "reason": ""}
        rec.update(overrides)
        os.makedirs(os.path.join(self.results, preset), exist_ok=True)
        with open(self.record_path(cid, preset), "w") as f:
            json.dump(rec, f)

    def bench(self):
        return os.path.join(self.builds["release-portable"][0], "bin", "cpulp_bench")

    def evaluate(self, candidate_platform="default", current_platform="default"):
        cp = self.platform if candidate_platform == "default" else candidate_platform
        cur = self.platform if current_platform == "default" else current_platform
        return e0_gate.evaluate([b[0] for b in self.builds.values()], self.bench(), self.registry,
                                self.results, self.src, source_state=self.state, date="20000101",
                                candidate_platform=cp, current_platform=cur)

    def gate(self, **kw):
        return self.evaluate(**kw)[0]

    def write_group(self, report=None, records=None):
        """Writes the FIXTURE evidence group to <art>/e0/<gid>/ exactly as e0_gate.py does."""
        if report is None:
            report, records = self.evaluate()
        out = os.path.join(self.art, "e0", report["e0_group_id"], "e0_report.json")
        if os.path.exists(out):          # written earlier by this fixture: reuse it
            with open(out) as f:
                return out, json.load(f)
        e0_gate.write_group(report, records, out)
        return out, report

    def plans(self):
        """FIXTURE main / E2a TSVs (only the columns make_order.py reads) and a valid order."""
        main = os.path.join(self.base, "main.tsv")
        e2a = os.path.join(self.base, "e2a.tsv")
        with open(main, "w") as f:
            f.write("config_id\tprocess_block\tscope\ttimed\n")
            f.write("syn-a\tq-m8\top\t10\nsyn-b\tq-m8\top\t10\nsyn-c\tup-m1\top\t10\n")
        with open(e2a, "w") as f:
            f.write("config_id\tprocess_block\tscope\ttimed\n")
            f.write("syn-e1\te2a\tseq\t3\nsyn-e2\te2a\tseq\t3\n")
        order = os.path.join(self.base, "order_syn.tsv")
        with open(order, "w", newline="") as f:
            f.write("replicate\tblock\tposition\tconfig_id\n")
            for rep, block, pos, cid in make_order.build_order(main, e2a, 7):
                f.write("%s\t%s\t%d\t%s\n" % (rep, block, pos, cid))
        return main, e2a, order

    def preflight_params(self, report_path=None, group_id=None):
        if report_path is None:
            report_path, report = self.write_group()
            group_id = report["e0_group_id"]
        main, e2a, order = self.plans()
        bdir = self.builds["release-portable"][0]
        plat = os.path.join(self.base, "platform_frozen.json")
        with open(plat, "w") as f:
            json.dump(self.platform, f)
        p = {"artifacts_root": self.art, "source_root": self.src, "bench": self.bench(),
             "build_info": os.path.join(bdir, "build_info.json"), "e0_report": report_path,
             "e0_group_id": group_id, "plans": [(main, None), (e2a, None)], "order": order, "order_seed": 7,
             "platform_json": plat, "cpu_map": list(range(8)), "registry": self.registry,
             "main_tsv": main, "e2a_tsv": e2a}
        frozen = {formal_preflight.MAIN_TSV: sha256_file(main), formal_preflight.E2A_TSV: sha256_file(e2a)}
        return p, frozen

    def preflight(self, p=None, frozen=None, current_platform=None, state=None, info=None):
        if p is None:
            p, frozen = self.preflight_params()
        return formal_preflight.check(p, source_state=state or self.state, frozen=frozen,
                                      current_platform=current_platform or self.platform, info=info)


def has(report, text):
    return any(text in f for f in report["failures"])


def clean_source():
    return os.path.join(FIX, "clean_tree", "src", "fixture_clean.cpp")


def control(c, name="control"):
    s = Synth(c.tmp(name), clean_source())
    r = s.gate()
    c.check(r["gate"] == "PASS", "positive control: synthetic group PASS (got %s: %s)" % (r["gate"], r["failures"][:3]))
    return s


def stub_tree_case(c, tree, fixture_file, macro):
    rc, out = py(
        "check_stubs.py",
        "--source-root", os.path.join(FIX, tree),
        "--json"
    )
    res = json.loads(out) if rc == 0 else {}

    c.check(
        rc == 0 and res.get("source_stub_count") == 1,
        "%s fixture: source_stub_count = 1" % macro
    )

    key = (
        "source_stub_status"
        if macro == "CPULP_STATUS_STUB"
        else "source_stub_plain"
    )

    c.check(
        res.get(key) == 1,
        "%s counted in its own category" % macro
    )

    rc, out = py(
        "check_stubs.py",
        "--source-root", os.path.join(FIX, "clean_tree"),
        "--json"
    )

    c.check(
        rc == 0 and json.loads(out)["stub_count"] == 0,
        "positive control: clean tree stub_count = 0"
    )

    control(c)

    s = Synth(
        c.tmp("stub"),
        os.path.join(FIX, tree, "src", fixture_file)
    )

    r = s.gate()

    c.check(
        r["gate"] == "FAIL"
        and has(r, "candidate stub_count = 1"),
        "e0_gate FAIL for a candidate with one %s" % macro
    )

    clean = Synth(c.tmp("pf-ok"), clean_source())
    ok = clean.preflight()

    c.check(
        ok == [],
        "positive control: formal preflight accepts "
        "the clean synthetic candidate (%s)" % ok[:3]
    )

    fails = s.preflight()

    c.check(
        any(
            "re-scanned stub_count = 1" in f
            for f in fails
        ),
        "formal preflight independently detects "
        "the candidate stub"
    )

    # Exercise the actual campaign CLI using an isolated
    # fixture build. Do not depend on production stubs.
    art = c.tmp("cli-art")

    stub_build = s.builds["release-portable"][0]
    clean_build = clean.builds["release-portable"][0]

    rc, out = py(
        "run_campaign.py",
        "--mode", "formal",
        "--artifacts-root", art,
        "--campaign-id", "stub-guard",
        "--build-dir", stub_build,
        "--blocks", "q-m8"
    )

    c.check(
        rc == 2
        and "REJECT formal:" in out
        and "re-scanned stub_count = 1 (source 1, binary 0)" in out,
        "actual formal CLI rejects the isolated stub candidate"
    )

    c.check(
        not os.path.exists(
            os.path.join(art, "campaigns", "stub-guard")
        ),
        "stub rejection creates no formal campaign directory"
    )

    # Clean fixture control: incomplete real-world formal
    # evidence must still prevent execution, but not because
    # a stub was detected.
    rc, out = py(
        "run_campaign.py",
        "--mode", "formal",
        "--artifacts-root", art,
        "--campaign-id", "clean-guard",
        "--build-dir", clean_build,
        "--blocks", "q-m8"
    )

    c.check(
        rc == 2
        and "REJECT formal:" in out
        and "stub_count" not in out,
        "clean CLI fixture rejected for missing formal "
        "evidence, not for stubs"
    )

    c.check(
        not os.path.exists(
            os.path.join(art, "campaigns", "clean-guard")
        ),
        "incomplete clean fixture creates no formal artifacts"
    )


@case("E0-U-STUB-01")
def stub01(c):
    stub_tree_case(c, "stub_tree", "fixture_stub.cpp", "CPULP_STUB")


@case("E0-U-STUB-02")
def stub02(c):
    stub_tree_case(c, "status_stub_tree", "fixture_status_stub.cpp", "CPULP_STATUS_STUB")


@case("E0-U-STUB-03")
def stub03(c):
    rc, out = py("check_stubs.py", "--source-root", os.path.join(FIX, "bypass_tree"))
    c.check(rc != 0, "bypass of the macros -> non-zero exit")
    c.check("fixture_bypass.cpp:4: direct ErrorCode::kNotImplemented" in out, "violation names file and line")
    rc, out = py("check_stubs.py", "--source-root", os.path.join(FIX, "clean_tree"))
    c.check(rc == 0, "positive control: clean tree exit 0")


@case("E0-U-STUB-04")
def stub04(c):
    probe = os.path.join(c.build_dir, "bin", "tests", "cpulp_stub_marker_probe")
    c.check(os.path.isfile(probe), "stub marker probe binary exists")
    r = subprocess.run([probe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    c.check(r.returncode == 0, "probe runs without calling its stub")
    rc, out = py("check_stubs.py", "--source-root", os.path.join(FIX, "clean_tree"), "--binary", probe, "--json")
    res = json.loads(out) if rc == 0 else {}
    c.check(res.get("binary_stub_markers", 0) >= 1, "binary_stub_markers >= 1 for a never-called stub")
    c.check(res.get("stub_count", 0) != 0, "stub_count != 0 although the stub never ran")
    c.check("FIXTURE stub_marker_probe never_called" in res.get("markers", []), "marker text found in binary")
    plain = os.path.join(c.tmp(), "plain.bin")
    with open(plain, "wb") as f:
        f.write(b"\x7fELF no markers here\0")
    rc, out = py("check_stubs.py", "--source-root", os.path.join(FIX, "clean_tree"), "--binary", plain, "--json")
    c.check(rc == 0 and json.loads(out)["binary_stub_markers"] == 0, "positive control: binary without markers -> 0")


# ------------------------------------------------------------------ GATE
@case("E0-U-GATE-01")
def gate01(c):
    s = control(c)
    os.remove(s.record_path("E0-U-SYN-02", "release-portable"))
    r = s.gate()
    c.check(r["gate"] == "FAIL", "missing case record -> FAIL")
    c.check(has(r, "E0-U-SYN-02@release-portable: missing case result"), "missing (ID, variant) is listed")
    c.check(not has(r, "E0-U-SYN-01"), "other IDs are not blamed")


@case("E0-U-GATE-02")
def gate02(c):
    s = control(c)
    shutil.copy(s.record_path("E0-U-SYN-01", "dev-debug"), os.path.join(s.results, "dev-debug", "copy-of-syn01.json"))
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "duplicate case record for E0-U-SYN-01@dev-debug"), "duplicate record -> FAIL")
    s = Synth(c.tmp("unknown"), clean_source())
    s.write_record("E0-U-SYN-99", "dev-debug")
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "unknown E0 ID E0-U-SYN-99"), "ID outside the registry -> FAIL")


@case("E0-U-GATE-03")
def gate03(c):
    control(c)
    s = Synth(c.tmp("notrun"), clean_source())
    s.write_record("E0-U-SYN-01", "dev-debug", result="NOT_RUN", checks_executed=0, reason="stub")
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "E0-U-SYN-01@dev-debug: NOT_RUN"), "required NOT_RUN (not TSan) -> FAIL")
    s = Synth(c.tmp("zero"), clean_source())
    s.write_record("E0-U-SYN-01", "dev-debug", checks_executed=0)
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "PASS with checks_executed = 0"), "PASS with 0 checks -> FAIL")
    s = Synth(c.tmp("waiver"), clean_source())
    waiver = [{"test_id": "E0-U-SYN-01", "reason": "x", "alternative_evidence": [], "approved_by": "A", "date": "x"}]
    s.write_record("E0-U-SYN-01", "dev-debug", result="NOT_RUN", checks_executed=0)
    report, _ = e0_gate.evaluate([b[0] for b in s.builds.values()],
                                 os.path.join(s.builds["release-portable"][0], "bin", "cpulp_bench"),
                                 s.registry, s.results, s.src, waivers=waiver, source_state=s.state,
                                 candidate_platform=s.platform, current_platform=s.platform)
    c.check(report["gate"] == "FAIL" and has(report, "is not allowed"), "a waiver for a non-TSan ID is refused")


@case("E0-U-GATE-04")
def gate04(c):
    reg = os.path.join(FIX, "registry")
    contract = os.path.join(reg, "contract.md")
    rc, out = py("e0_gate.py", "--check-registry", "--registry", os.path.join(reg, "registry_ok.tsv"), "--contract", contract)
    c.check(rc == 0, "positive control: matching registry accepted")
    rc, out = py("e0_gate.py", "--check-registry", "--registry", os.path.join(reg, "registry_missing.tsv"), "--contract", contract)
    c.check(rc != 0 and "in contract but not in registry: E0-U-FIX-02" in out, "missing ID rejected")
    rc, out = py("e0_gate.py", "--check-registry", "--registry", os.path.join(reg, "registry_extra.tsv"), "--contract", contract)
    c.check(rc != 0 and "in registry but not in contract: E0-U-FIX-03" in out, "extra ID rejected")
    rc, out = py("e0_gate.py", "--check-registry", "--registry", os.path.join(reg, "registry_duplicate.tsv"), "--contract", contract)
    c.check(rc != 0 and "duplicate registry IDs: E0-U-FIX-02" in out, "duplicate ID rejected")
    rc, out = py("e0_gate.py", "--check-registry")
    c.check(rc == 0 and "registry IDs 119, contract IDs 119" in out, "real registry == docs/contracts/E0_TESTS.md (119 IDs)")


@case("E0-U-GATE-05")
def gate05(c):
    control(c)
    s = Synth(c.tmp("bin"), clean_source())
    s.write_record("E0-U-SYN-02", "dev-debug", binary_sha256="0" * 64)
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "binary_sha256 does not match build_info"), "binary_sha256 mismatch -> FAIL")
    s = Synth(c.tmp("bvid"), clean_source())
    s.write_record("E0-U-SYN-02", "release-portable", build_variant_id="bv-0000000000000000")
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "build_variant_id bv-0000000000000000"), "build_variant_id mismatch -> FAIL")
    s = Synth(c.tmp("tree"), clean_source())
    s.builds["release-portable"][1]["source_tree_sha256"] = "c" * 64
    s.save_info("release-portable")
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "release-portable: source_tree_sha256"), "variants with different source trees -> FAIL")
    s = Synth(c.tmp("c3"), clean_source())
    s.write_record("E0-U-SYN-01", "dev-debug", source_tree_sha256="d" * 64)
    r = s.gate()
    c.check(r["gate"] == "FAIL" and has(r, "E0-U-SYN-01@dev-debug: source_tree_sha256"),
            "case record from another source tree -> FAIL (errata C3)")


# ------------------------------------------------------------------ driver
def identity():
    ident = {"build_variant_id": "UNKNOWN", "source_rev": "UNKNOWN", "source_tree_sha256": "UNKNOWN"}
    bi_path = os.environ.get("CPULP_BUILD_INFO")
    if bi_path and os.path.isfile(bi_path):
        bi = json.load(open(bi_path))
        for k in ident:
            ident[k] = bi.get(k, "UNKNOWN")
    return ident


def write_record(path, cid, variant, result, checks, reason, started):
    if not path:
        return
    rec = {"schema_version": "e0_case_result_v1", "id": cid, "variant": variant, "executable": SELF_REL,
           "binary_sha256": sha256_file(os.path.realpath(__file__)), "result": result,
           "checks_executed": checks, "reason": reason, "started_utc": started,
           "finished_utc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ")}
    rec.update(identity())
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(rec, f, indent=2, sort_keys=True)
        f.write("\n")
    os.replace(tmp, path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--case", default=None)
    ap.add_argument("--variant", default=os.environ.get("CPULP_E0_VARIANT", "unspecified"))
    ap.add_argument("--build-dir", default=None)
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if a.list:
        print("\n".join(sorted(CASES)))
        return 0
    if a.case not in CASES:
        print("unknown case %r" % a.case, file=sys.stderr)
        return 2
    started = datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ")
    result_path = None
    rdir = os.environ.get("CPULP_E0_RESULTS_DIR")
    if rdir:
        if not os.path.isabs(rdir) or check_source_clean.path_inside(rdir, SRC):
            print("[FAIL] %s: CPULP_E0_RESULTS_DIR must be absolute and outside the checkout (errata C1)" % a.case)
            return 2
        os.makedirs(rdir, exist_ok=True)
        result_path = os.path.join(rdir, "%s.%s.json" % (a.case, a.variant))
    if not a.case.startswith("E0-"):
        result_path = None   # SUPPORT-* infrastructure cases are not E0 evidence (no record)
    write_record(result_path, a.case, a.variant, "FAIL", 0, "case started but did not complete", started)
    c = Ctx(a.case, os.path.realpath(a.build_dir) if a.build_dir else "")
    not_run = None
    try:
        CASES[a.case](c)
    except NotRun as e:
        not_run = str(e)
    except Exception:  # noqa: BLE001 - any exception is a FAIL with its traceback
        c.failures.append("exception: " + traceback.format_exc().strip().splitlines()[-1])
        traceback.print_exc()
    if c.failures:
        result, code, reason = "FAIL", 1, " | ".join(c.failures)
    elif not_run is not None:
        result, code, reason = "NOT_RUN", 77, not_run
    elif c.checks == 0:
        result, code, reason = "FAIL", 1, "0 checks executed (no silent PASS)"
    else:
        result, code, reason = "PASS", 0, ""
    write_record(result_path, a.case, a.variant, result, c.checks, reason, started)
    print("[%s] %s variant=%s checks=%d%s" % (result, a.case, a.variant, c.checks, (" reason=" + reason) if reason else ""))
    return code


if __name__ == "__main__":
    sys.exit(main())
