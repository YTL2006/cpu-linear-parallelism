#!/usr/bin/env python3
"""Static stub count (07 §5, §5.1; R1.1 N03; errata C2). Owner: A (WP-0 Starter).

source_stub_count   occurrences of CPULP_STUB( and CPULP_STATUS_STUB( (excluding #define
                    lines) in the candidate-scoped sources:
                      --build-dir B : translation units listed in B/candidate_sources.txt
                                      (link closure of cpulp_bench, written by CMake) plus
                                      every *.hpp/*.h in their directories and in include/
                      --sources F.. : exactly these files
                      otherwise     : every C++ file under <source-root>/src and /include
                    Test executables, tests/support and tests/fixtures are never in scope
                    unless named explicitly, so negative-test fixtures cannot change the
                    formal candidate's count (errata C2).
binary_stub_markers number of distinct "CPULP_STUB_MARKER:<what>" strings in the binary
                    (--binary, or B/bin/cpulp_bench with --build-dir).
stub_count          max(source_stub_count, binary_stub_markers); independent of whether any
                    test ever called a stub.
bypass check        any "ErrorCode::kNotImplemented" under <source-root>/src/ is a violation
                    (stubs must use the macros); reported as file:line, exit status 1.

Exit status: 1 on bypass violations; with --require-zero also 1 when stub_count > 0; else 0.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import re  # noqa: E402

STUB_RE = re.compile(r"\bCPULP_(STATUS_)?STUB\s*\(")
BYPASS_RE = re.compile(r"ErrorCode\s*::\s*kNotImplemented")
MARKER = b"CPULP_STUB_MARKER:"
CXX_SUFFIXES = (".cpp", ".cc", ".cxx", ".hpp", ".h", ".hh")
HDR_SUFFIXES = (".hpp", ".h", ".hh")


def repo_root_default():
    return os.path.dirname(os.path.dirname(os.path.realpath(__file__)))


def _walk_cxx(base):
    out = []
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames.sort()
        for n in sorted(filenames):
            if n.endswith(CXX_SUFFIXES):
                out.append(os.path.join(dirpath, n))
    return out


def candidate_files(source_root, build_dir=None, sources=None):
    if sources:
        return sorted(set(os.path.realpath(s) for s in sources))
    if build_dir:
        listing = os.path.join(build_dir, "candidate_sources.txt")
        with open(listing) as f:
            tus = [l.strip() for l in f if l.strip()]
        files = set(os.path.realpath(t) for t in tus)
        dirs = set(os.path.dirname(t) for t in files)
        for d in dirs:
            for n in os.listdir(d):
                if n.endswith(HDR_SUFFIXES):
                    files.add(os.path.realpath(os.path.join(d, n)))
        files.update(os.path.realpath(p) for p in _walk_cxx(os.path.join(source_root, "include")))
        return sorted(files)
    out = []
    for sub in ("src", "include"):
        out.extend(_walk_cxx(os.path.join(source_root, sub)))
    return sorted(set(os.path.realpath(p) for p in out))


def count_source_stubs(files):
    plain, status, hits = 0, 0, []
    for path in files:
        with open(path, encoding="utf-8", errors="replace") as f:
            for lineno, line in enumerate(f, 1):
                if line.lstrip().startswith("#define"):
                    continue
                for m in STUB_RE.finditer(line):
                    if m.group(1):
                        status += 1
                    else:
                        plain += 1
                    hits.append("%s:%d" % (path, lineno))
    return plain, status, hits


def bypass_violations(source_root):
    out = []
    src = os.path.join(source_root, "src")
    if not os.path.isdir(src):
        return out
    for path in _walk_cxx(src):
        with open(path, encoding="utf-8", errors="replace") as f:
            for lineno, line in enumerate(f, 1):
                if BYPASS_RE.search(line):
                    out.append("%s:%d: direct ErrorCode::kNotImplemented (use CPULP_STATUS_STUB)" % (path, lineno))
    return out


def binary_markers(path):
    with open(path, "rb") as f:
        data = f.read()
    found = set()
    start = 0
    while True:
        i = data.find(MARKER, start)
        if i < 0:
            break
        j = data.find(b"\0", i)
        if j < 0:
            j = len(data)
        found.add(data[i + len(MARKER):j].decode("utf-8", "replace"))
        start = i + len(MARKER)
    return sorted(found)


def scan(source_root, build_dir=None, sources=None, binary=None):
    source_root = os.path.realpath(source_root)
    files = candidate_files(source_root, build_dir, sources)
    plain, status, hits = count_source_stubs(files)
    if binary is None and build_dir:
        cand = os.path.join(build_dir, "bin", "cpulp_bench")
        binary = cand if os.path.exists(cand) else None
    markers = binary_markers(binary) if binary else []
    bypass = bypass_violations(source_root)
    src_count = plain + status
    return {
        "source_root": source_root,
        "scope": "build-dir candidate closure" if (build_dir and not sources) else
                 ("explicit sources" if sources else "src/ + include/"),
        "files_scanned": len(files),
        "source_stub_plain": plain,
        "source_stub_status": status,
        "source_stub_count": src_count,
        "binary": binary,
        "binary_stub_markers": len(markers),
        "markers": markers,
        "stub_count": max(src_count, len(markers)),
        "bypass_violations": bypass,
        "stub_sites": hits,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--source-root", default=repo_root_default())
    ap.add_argument("--build-dir", default=None)
    ap.add_argument("--sources", nargs="*", default=None)
    ap.add_argument("--binary", default=None)
    ap.add_argument("--require-zero", action="store_true")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--list", action="store_true", help="print every stub site and marker")
    a = ap.parse_args()
    r = scan(a.source_root, a.build_dir, a.sources, a.binary)
    if a.json:
        print(json.dumps(r, indent=2, sort_keys=True))
    else:
        print("scope               %s (%d files)" % (r["scope"], r["files_scanned"]))
        print("source_stub_count   %d (CPULP_STUB %d, CPULP_STATUS_STUB %d)" %
              (r["source_stub_count"], r["source_stub_plain"], r["source_stub_status"]))
        print("binary_stub_markers %d (%s)" % (r["binary_stub_markers"], r["binary"]))
        print("stub_count          %d" % r["stub_count"])
        for v in r["bypass_violations"]:
            print("VIOLATION %s" % v)
        if a.list:
            for s in r["stub_sites"]:
                print("  stub   %s" % s)
            for m in r["markers"]:
                print("  marker %s" % m)
    if r["bypass_violations"]:
        return 1
    if a.require_zero and r["stub_count"] != 0:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
