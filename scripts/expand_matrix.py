#!/usr/bin/env python3
"""Expands configs/matrix_v1.json into configs/generated/{main_matrix_v1,e2a_cells_v1}.tsv and
verifies the 164 / 18 counts and the structural rules of 04 §3.4. Owner: A (WP-0 Starter).
Standard library only.

  --check        (default) regenerate in memory, verify counts and structure, and require the
                 committed TSVs to be byte-identical; non-zero exit on any mismatch
  --write        write the TSVs (the lead commits them; their SHA-256 is frozen in CHANGELOG)
  --print main|e2a   print the regenerated TSV to stdout (used by E0-U-CFG-02)
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import collections  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402

COLUMNS = ["config_id", "experiments", "family", "m", "k", "n", "dtype", "executor", "partition",
           "requested_p", "scope", "warmups", "timed", "sequence_r", "process_block"]
FAMILY_ORDER = ["q", "up", "down"]
EXEC_ORDER = {"direct": 0, "spawn": 1, "pool": 2}
PART_ORDER = {"none": 0, "m": 1, "n": 2}
SCOPE_ORDER = {"op": 0, "cp": 1, "seq": 2}


def repo_root():
    return os.path.dirname(os.path.dirname(os.path.realpath(__file__)))


def config_id(c):
    s = "%s-m%d-%s-%s-%s-p%d-%s" % (c["family"], c["m"], c["dtype"], c["executor"], c["partition"],
                                     c["requested_p"], c["scope"])
    return s + ("-r%d" % c["sequence_r"] if c["scope"] == "seq" else "")


def partitions_for(m, spec_partitions, rules):
    parts = spec_partitions if m != 1 else rules["m1_partitions"]
    return [p.lower() for p in parts]


def expand(spec):
    proto = spec["protocol"]
    fam = spec["families"]
    rules = spec["rules"]
    exps = spec["experiments"]
    cells = {}

    def add(family, m, dtype, executor, partition, p, scope, exp, r=0):
        k, n = fam[family]
        c = {"family": family, "m": m, "k": k, "n": n, "dtype": dtype, "executor": executor,
             "partition": partition, "requested_p": p, "scope": scope, "sequence_r": r}
        cid = config_id(c)
        if cid not in cells:
            c["experiments"] = []
            if scope == "seq":
                c.update(warmups=0, timed=proto["e2a_sequences_per_cell_min"], process_block="e2a")
            else:
                c.update(warmups=proto["warmups"], timed=proto["timed_min"],
                         process_block="%s-m%d" % (family, m))
            c["config_id"] = cid
            cells[cid] = c
        if exp not in cells[cid]["experiments"]:
            cells[cid]["experiments"].append(exp)

    for ename in ("E1", "E2", "E3"):
        e = exps[ename]
        for family in e["families"]:
            for m in spec["M"]:
                for dtype in spec["dtypes"]:
                    for executor, plist in e["executors"].items():
                        for p in plist:
                            if executor == "direct":
                                add(family, m, dtype, "direct", rules["direct"]["partition"], p, e["scope"], ename)
                                continue
                            for part in partitions_for(m, e["partitions"], rules):
                                add(family, m, dtype, executor, part, p, e["scope"], ename)
    # E2 also analyses the q-like E1 Direct/Pool operator configurations of the same block.
    for c in cells.values():
        if c["family"] in exps["E2"]["families"] and c["scope"] == "op" and c["executor"] in ("direct", "pool"):
            if "E2" not in c["experiments"]:
                c["experiments"].append("E2")
    # E3 operator counterparts (same family/M/dtype/executor/partition/P, scope op).
    for c in list(cells.values()):
        if c["scope"] == "cp":
            cp = dict(c, scope="op")
            ocid = config_id(cp)
            if ocid in cells and "E3" not in cells[ocid]["experiments"]:
                cells[ocid]["experiments"].append("E3")
    e2a = exps["E2a"]
    for dtype in spec["dtypes"]:
        for executor, p, part in e2a["cells"]:
            for r in e2a["R"]:
                for family in e2a["families"]:
                    for m in e2a["M"]:
                        add(family, m, dtype, executor, part.lower(), p, e2a["scope"], "E2a", r)

    def order(c):
        return (c["scope"] == "seq", FAMILY_ORDER.index(c["family"]), c["m"], c["dtype"],
                SCOPE_ORDER[c["scope"]], EXEC_ORDER[c["executor"]], PART_ORDER[c["partition"]],
                c["requested_p"], c["sequence_r"])

    rows = sorted(cells.values(), key=order)
    for c in rows:
        c["experiments"] = ";".join(sorted(c["experiments"], key=lambda x: ["E1", "E2", "E3", "E2a"].index(x)))
    main = [c for c in rows if c["scope"] != "seq"]
    seq = [c for c in rows if c["scope"] == "seq"]
    return main, seq


def to_tsv(rows):
    lines = ["\t".join(COLUMNS)]
    for c in rows:
        lines.append("\t".join(str(c[k]) for k in COLUMNS))
    return "\n".join(lines) + "\n"


def verify(spec, main, seq):
    """Returns (counts, errors)."""
    errors = []
    exp_ids = lambda tag: [c for c in main if tag in c["experiments"].split(";")]  # noqa: E731
    counts = collections.OrderedDict([
        ("E1", len(exp_ids("E1"))),
        ("E2_new", sum(1 for c in main if c["executor"] == "spawn")),
        ("E3_new", sum(1 for c in main if c["scope"] == "cp")),
        ("main_total", len(main)),
        ("operator", sum(1 for c in main if c["scope"] == "op")),
        ("compute", sum(1 for c in main if c["scope"] == "cp")),
        ("E2a_cells", len(seq)),
    ])
    for k, v in spec["expected_counts"].items():
        if counts.get(k) != v:
            errors.append("count %s = %s, expected %s" % (k, counts.get(k), v))
    ids = [c["config_id"] for c in main + seq]
    if len(ids) != len(set(ids)):
        errors.append("config_id not unique")
    by_id = {c["config_id"]: c for c in main}
    for c in main + seq:
        if c["m"] == 1 and c["partition"] == "m":
            errors.append("M=1 with M-partition: %s" % c["config_id"])
        if c["executor"] == "direct" and (c["requested_p"] != 1 or c["partition"] != "none"):
            errors.append("direct must be P=1/none: %s" % c["config_id"])
        if c["executor"] != "direct" and c["partition"] == "none":
            errors.append("parallel executor with partition none: %s" % c["config_id"])
    counterparts = 0
    for c in main:
        if c["scope"] == "cp":
            o = by_id.get(config_id(dict(c, scope="op")))
            if o is None or "E1" not in o["experiments"].split(";"):
                errors.append("E3 compute config without E1 operator counterpart: %s" % c["config_id"])
            else:
                counterparts += 1
    if counterparts != spec["expected_counts"]["E3_new"]:
        errors.append("E3 operator counterparts = %d, expected %d" % (counterparts, spec["expected_counts"]["E3_new"]))
    for c in main:
        if c["executor"] == "spawn":
            pool = by_id.get(config_id(dict(c, executor="pool")))
            direct = by_id.get(config_id(dict(c, executor="direct", partition="none", requested_p=1)))
            if pool is None or "E1" not in pool["experiments"].split(";"):
                errors.append("E2 spawn config without E1 pool twin: %s" % c["config_id"])
            if direct is None:
                errors.append("E2 spawn config without same-dtype direct: %s" % c["config_id"])
    blocks = collections.Counter(c["process_block"] for c in main)
    expect_blocks = {"q-m1": 20, "q-m8": 36, "q-m128": 36, "up-m1": 8, "up-m8": 14, "up-m128": 14,
                     "down-m1": 8, "down-m8": 14, "down-m128": 14}
    if dict(blocks) != expect_blocks:
        errors.append("process block sizes %s != %s" % (dict(blocks), expect_blocks))
    return counts, blocks, errors


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--matrix", default=os.path.join(repo_root(), "configs", "matrix_v1.json"))
    ap.add_argument("--out-dir", default=os.path.join(repo_root(), "configs", "generated"))
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--check", action="store_true")
    g.add_argument("--write", action="store_true")
    g.add_argument("--print", dest="print_which", choices=["main", "e2a"])
    a = ap.parse_args()

    with open(a.matrix) as f:
        spec = json.load(f)
    main_rows, seq_rows = expand(spec)
    tsv = {"main_matrix_v1.tsv": to_tsv(main_rows), "e2a_cells_v1.tsv": to_tsv(seq_rows)}
    if a.print_which:
        sys.stdout.write(tsv["main_matrix_v1.tsv" if a.print_which == "main" else "e2a_cells_v1.tsv"])
        return 0
    counts, blocks, errors = verify(spec, main_rows, seq_rows)
    if a.write:
        os.makedirs(a.out_dir, exist_ok=True)
        for name, text in tsv.items():
            with open(os.path.join(a.out_dir, name), "w", newline="") as f:
                f.write(text)
    else:
        for name, text in tsv.items():
            path = os.path.join(a.out_dir, name)
            try:
                with open(path, newline="") as f:
                    on_disk = f.read()
            except OSError as e:
                errors.append("cannot read %s: %s" % (path, e))
                continue
            if on_disk != text:
                errors.append("%s differs from the regenerated content (run --write and review)" % path)
    for k, v in counts.items():
        print("%-11s %d" % (k, v))
    print("blocks      %s" % ", ".join("%s=%d" % kv for kv in sorted(blocks.items())))
    for e in errors:
        print("ERROR: %s" % e)
    print("RESULT: %s" % ("OK" if not errors else "FAIL"))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
