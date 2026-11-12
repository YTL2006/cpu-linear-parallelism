#!/usr/bin/env python3
"""Source identity and cleanliness (07 §5 rules 5, 7, 8; R1.1 N02). Owner: A (WP-0 Starter).

source_tree_sha256 scope (07 §5 rule 7): files under include/ src/ tests/ cmake/ configs/
scripts/ plus top-level CMakeLists.txt, CMakePresets.json, .gitignore. In a Git checkout the
file list is `git ls-files` (tracked files only); outside Git it is a filesystem walk in which
ignored-pattern files (__pycache__/, *.pyc, *.swp) are excluded from the hash but reported.

Digest definition: SHA-256 over, for every file in byte-wise sorted relative-path order,
    <relpath> NUL <sha256(content) as 64 lowercase hex> LF

Cleanliness (only read-only Git commands are used):
  * `git status --porcelain=v1 --untracked-files=all` is empty (whole repository)
  * `git ls-files --others --ignored --exclude-standard -- <source dirs>` is empty
  * recomputed source_tree_sha256 equals --expect-sha (when given)
Outside Git, cleanliness cannot be proven: clean = false, source_rev = nogit-<sha12>.

Exit status: 0 only if clean (Git, no changes, no ignored source files, digest matches).
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import subprocess  # noqa: E402

SOURCE_DIRS = ("include", "src", "tests", "cmake", "configs", "scripts")
TOP_FILES = ("CMakeLists.txt", "CMakePresets.json", ".gitignore")
IGNORED_DIR_NAMES = ("__pycache__",)
IGNORED_SUFFIXES = (".pyc", ".swp")


def repo_root_default():
    return os.path.dirname(os.path.dirname(os.path.realpath(__file__)))


def _git(root, *args):
    return subprocess.run(["git", "-C", root] + list(args), stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, universal_newlines=True)


def is_git_checkout(root):
    try:
        r = _git(root, "rev-parse", "--show-toplevel")
    except FileNotFoundError:
        return False
    return r.returncode == 0 and os.path.realpath(r.stdout.strip()) == os.path.realpath(root)


def _in_scope(rel):
    if rel in TOP_FILES:
        return True
    return rel.split("/", 1)[0] in SOURCE_DIRS and "/" in rel


def _is_ignored_name(rel):
    parts = rel.split("/")
    return any(p in IGNORED_DIR_NAMES for p in parts[:-1]) or rel.endswith(IGNORED_SUFFIXES)


def source_files(root, use_git):
    """Returns (files, ignored_files) as sorted relative paths."""
    if use_git:
        r = _git(root, "ls-files", "-z", "--", *SOURCE_DIRS, *TOP_FILES)
        files = sorted(p for p in r.stdout.split("\0") if p and _in_scope(p))
        ig = _git(root, "ls-files", "--others", "--ignored", "--exclude-standard", "-z", "--", *SOURCE_DIRS)
        ignored = sorted(p for p in ig.stdout.split("\0") if p)
        return files, ignored
    files, ignored = [], []
    for top in TOP_FILES:
        if os.path.isfile(os.path.join(root, top)):
            files.append(top)
    for d in SOURCE_DIRS:
        base = os.path.join(root, d)
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames.sort()
            for name in filenames:
                rel = os.path.relpath(os.path.join(dirpath, name), root).replace(os.sep, "/")
                (ignored if _is_ignored_name(rel) else files).append(rel)
    return sorted(files), sorted(ignored)


def digest_files(root, files):
    h = hashlib.sha256()
    for rel in sorted(files, key=lambda s: s.encode()):
        with open(os.path.join(root, rel), "rb") as f:
            content_hash = hashlib.sha256(f.read()).hexdigest()
        h.update(rel.encode() + b"\0" + content_hash.encode() + b"\n")
    return h.hexdigest()


def source_state(root):
    root = os.path.realpath(root)
    use_git = is_git_checkout(root)
    files, ignored = source_files(root, use_git)
    sha = digest_files(root, files)
    state = {"source_root": root, "git": use_git, "source_tree_sha256": sha,
             "files": len(files), "ignored_in_source": ignored}
    if use_git:
        rev = _git(root, "rev-parse", "HEAD").stdout.strip()
        porcelain = _git(root, "status", "--porcelain=v1", "--untracked-files=all").stdout.splitlines()
        state.update({"source_rev": rev, "dirty": bool(porcelain), "porcelain": porcelain})
    else:
        state.update({"source_rev": "nogit-" + sha[:12], "dirty": None, "porcelain": []})
    return state


def problems(state, expect_sha=None):
    out = []
    if not state["git"]:
        out.append("not a Git checkout: cleanliness cannot be proven (source_rev %s)" % state["source_rev"])
    elif state["dirty"]:
        out.append("working tree is dirty (%d porcelain lines)" % len(state["porcelain"]))
    if state["ignored_in_source"]:
        out.append("ignored files inside source directories: %s" % ", ".join(state["ignored_in_source"][:10]))
    if expect_sha is not None and state["source_tree_sha256"] != expect_sha:
        out.append("source_tree_sha256 %s != expected %s" % (state["source_tree_sha256"], expect_sha))
    return out


def check_artifacts_root(root, source_root):
    """07 §5.2 / errata C1: absolute, outside the checkout and not an ancestor of it."""
    if not root or not os.path.isabs(root):
        return "artifacts root must be an absolute path (got %r)" % root
    r = os.path.realpath(root)
    s = os.path.realpath(source_root)
    if r == s or r.startswith(s + os.sep):
        return "artifacts root %s is inside the source checkout %s" % (r, s)
    if s.startswith(r.rstrip(os.sep) + os.sep):
        return "artifacts root %s contains the source checkout %s" % (r, s)
    return None


def path_inside(path, root):
    p = os.path.realpath(path)
    r = os.path.realpath(root)
    return p == r or p.startswith(r.rstrip(os.sep) + os.sep)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--source-root", default=repo_root_default())
    ap.add_argument("--expect-sha", default=None, help="expected source_tree_sha256 (e.g. the candidate's)")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    st = source_state(a.source_root)
    probs = problems(st, a.expect_sha)
    st["clean"] = not probs
    st["problems"] = probs
    if a.json:
        print(json.dumps(st, indent=2, sort_keys=True))
    else:
        print("source_root        %s" % st["source_root"])
        print("git                %s" % st["git"])
        print("source_rev         %s" % st["source_rev"])
        print("source_tree_sha256 %s (%d files)" % (st["source_tree_sha256"], st["files"]))
        print("clean              %s" % st["clean"])
        for p in probs:
            print("PROBLEM: %s" % p)
    return 0 if not probs else 1


if __name__ == "__main__":
    sys.exit(main())
