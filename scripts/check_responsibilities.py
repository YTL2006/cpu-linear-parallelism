#!/usr/bin/env python3
"""Responsibility check against docs/MODULE_RESPONSIBILITIES.tsv (06 §7, 07 §9). Primary implementer: A (WP-0 Starter).
Stdlib only; only read-only Git commands.

  check_responsibilities.py --wp WP-B1 --range origin/main..HEAD   paths changed in the range
  check_responsibilities.py --wp WP-B1 --files a b c               explicit paths (no Git needed)
  check_responsibilities.py --check-tree                           every file in the tree has a matrix row
  check_responsibilities.py --render                               markdown table for WORK_PACKAGES.md

A path is allowed for a WP when the first matching MODULE_RESPONSIBILITIES.tsv pattern lists that
WP in its `wp` column. Paths assigned to another WP need an approved CCR (--ccr CCR-nnn is
recorded, not verified).
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import fnmatch  # noqa: E402
import os  # noqa: E402
import subprocess  # noqa: E402

COLUMNS = ["pattern", "implementer", "reviewer", "wp", "note"]
SKIP_DIRS = {".git", "build", "__pycache__", ".venv"}


def load(path):
    rows = []
    with open(path) as f:
        lines = [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    if lines[0].split("\t") != COLUMNS:
        raise SystemExit("MODULE_RESPONSIBILITIES.tsv header must be: %s" % "\t".join(COLUMNS))
    for l in lines[1:]:
        f = l.split("\t")
        rows.append(dict(zip(COLUMNS, f + [""] * (len(COLUMNS) - len(f)))))
    return rows


def match(rows, path):
    for r in rows:
        if fnmatch.fnmatchcase(path, r["pattern"]):
            return r
    return None


def main():
    root = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--matrix", default=os.path.join(root, "docs", "MODULE_RESPONSIBILITIES.tsv"),
                    help="responsibility matrix TSV (default: docs/MODULE_RESPONSIBILITIES.tsv)")
    ap.add_argument("--wp", default=None)
    ap.add_argument("--range", default=None)
    ap.add_argument("--files", nargs="*", default=None)
    ap.add_argument("--ccr", default=None)
    ap.add_argument("--check-tree", action="store_true")
    ap.add_argument("--render", action="store_true")
    a = ap.parse_args()
    rows = load(a.matrix)
    if a.render:
        print("| Path | Implementer | Reviewer | WP | Note |\n|---|---|---|---|---|")
        for r in rows:
            print("| `%s` | %s | %s | %s | %s |" % (r["pattern"], r["implementer"], r["reviewer"], r["wp"], r["note"]))
        return 0
    if a.check_tree:
        missing = []
        for dirpath, dirnames, filenames in os.walk(root):
            dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
            for n in filenames:
                rel = os.path.relpath(os.path.join(dirpath, n), root).replace(os.sep, "/")
                if match(rows, rel) is None:
                    missing.append(rel)
        for m in missing:
            print("NO MATRIX ROW %s" % m)
        print("RESULT: %s" % ("OK" if not missing else "FAIL"))
        return 0 if not missing else 1
    if not a.wp:
        ap.error("--wp is required (or use --check-tree / --render)")
    if a.files is not None:
        paths = a.files
    elif a.range:
        r = subprocess.run(["git", "-C", root, "diff", "--name-only", a.range], stdout=subprocess.PIPE,
                           universal_newlines=True, check=True)
        paths = [p for p in r.stdout.splitlines() if p]
    else:
        ap.error("--range or --files is required")
    bad = []
    for p in paths:
        r = match(rows, p)
        wps = [w.strip() for w in (r["wp"] if r else "").replace("/", ";").split(";")]
        if r is None or a.wp not in wps:
            bad.append("%s (matrix row: %s)" % (p, r["pattern"] + " -> " + r["wp"] if r else "none"))
    for b in bad:
        print("OUTSIDE %s: %s" % (a.wp, b))
    if bad and a.ccr:
        print("NOTE: --ccr %s given; the integration coordinator (A) must verify the CCR before accepting" % a.ccr)
    print("RESULT: %s (%d paths)" % ("OK" if not bad else "FAIL", len(paths)))
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
