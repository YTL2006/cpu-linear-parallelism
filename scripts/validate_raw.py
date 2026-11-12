#!/usr/bin/env python3
"""raw_v1 validator (04 §5.2, §5.5, §5.6). Owner: A (WP-0 Starter). Stdlib only.

Rejects: wrong header, unknown enum values, malformed integers, duplicate
(session_id, config_id, sample_kind, component, sample_index, sequence_id) keys, and identity
collisions (one config_id with different treatment columns). invalid / not_run rows are kept
and counted, never dropped (04 §5.5).

  validate_raw.py FILE.csv [...] [--json]     validate; exit 0 only if no error
  validate_raw.py --print-columns              the expected header (one per line)
  validate_raw.py --check-enum-table FILE      compare a C++ (field<TAB>value) enum dump with
                                               this script's allowed sets; exit 0 iff equal
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import collections  # noqa: E402
import csv  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import re  # noqa: E402

COLUMNS = [
    "schema_version", "mode", "campaign_id", "replicate_id", "process_block_id", "session_id",
    "day_id", "time_window_id", "source_rev", "build_variant_id", "binary_sha256", "e0_group_id",
    "manifest_id", "matrix_version", "config_id", "experiments", "family", "m", "k", "n",
    "ldx", "ldw", "ldy", "dtype", "numerical_contract", "kernel_id", "executor", "wait_policy",
    "sync_impl_id", "partition", "requested_p", "active_p", "capacity", "cpu_map_id", "scope",
    "execution_order", "sample_kind", "component", "sample_index", "sequence_id", "sequence_r",
    "elapsed_ns", "threads_created", "threads_joined", "generation", "input_seed", "x_hash",
    "w_hash", "wq_hash", "scale_x", "scale_w", "checksum", "correctness", "status", "error_code",
    "error_site", "sys_errno"]

ENUMS = {
    "mode": ["e0", "pilot", "formal", "diagnostic"],
    "dtype": ["fp32", "w8a8"],
    "executor": ["direct", "spawn", "pool"],
    "partition": ["none", "m", "n"],
    "scope": ["compute_prequantized_v1", "operator_preallocated_v1", "setup_v1", "teardown_v1",
              "runtime_empty_v1", "sequence_total_v1"],
    "sample_kind": ["validation_pre", "warmup", "timed", "validation_post", "setup_component",
                    "setup_total", "teardown", "empty", "sequence", "sequence_replay"],
    "component": ["caller_affinity", "alloc_first_touch", "weight_prep", "plan", "executor_start"],
    "status": ["valid", "invalid", "not_run"],
    "correctness": ["pass", "fail", "not_checked"],
    "wait_policy": ["none", "spawn_start_barrier_v1+join", "blocking_condvar_v1"],
}
# Columns that may legitimately be empty (e.g. rows of a configuration that never ran).
EMPTY_OK = {"component", "wait_policy"}
INT_COLUMNS = ["m", "k", "n", "ldx", "ldw", "ldy", "requested_p", "active_p", "capacity",
               "execution_order", "sample_index", "sequence_r", "elapsed_ns", "threads_created",
               "threads_joined", "generation"]
IDENTITY = ["experiments", "family", "m", "k", "n", "dtype", "executor", "partition",
            "requested_p", "scope"]
KEY = ["session_id", "config_id", "sample_kind", "component", "sample_index", "sequence_id"]
SYNC_IMPL_RE = re.compile(r"^[a-z0-9_]*$")


def error_codes(source_root=None):
    """ErrorCode names from include/cpulp/status.hpp -> snake_case without the 'k' (04 §5.6)."""
    root = source_root or os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
    text = open(os.path.join(root, "include", "cpulp", "status.hpp")).read()
    body = re.search(r"enum class ErrorCode[^{]*\{(.*?)\};", text, re.S).group(1)
    names = re.findall(r"^\s*k(\w+)", body, re.M)
    return [re.sub(r"(?<!^)(?=[A-Z])", "_", n).lower() for n in names]


def allowed_sets():
    sets = {k: set(v) for k, v in ENUMS.items()}
    sets["error_code"] = set(error_codes())
    return sets


def validate(paths):
    sets = allowed_sets()
    errors, seen, identity = [], {}, {}
    summary = {"files": len(paths), "rows": 0, "status": collections.Counter(),
               "sample_kind": collections.Counter()}
    for path in paths:
        with open(path, newline="") as f:
            reader = csv.reader(f)
            try:
                header = next(reader)
            except StopIteration:
                errors.append("%s: empty file" % path)
                continue
            if header != COLUMNS:
                errors.append("%s: header mismatch" % path)
                continue
            for lineno, values in enumerate(reader, 2):
                if len(values) != len(COLUMNS):
                    errors.append("%s:%d: %d fields, expected %d" % (path, lineno, len(values), len(COLUMNS)))
                    continue
                row = dict(zip(COLUMNS, values))
                summary["rows"] += 1
                where = "%s:%d" % (path, lineno)
                if row["schema_version"] != "raw_v1":
                    errors.append("%s: schema_version %r" % (where, row["schema_version"]))
                for col, allowed in sets.items():
                    v = row[col]
                    if v == "" and col in EMPTY_OK:
                        continue
                    if v not in allowed:
                        errors.append("%s: unknown %s value %r" % (where, col, v))
                if row["sample_kind"] == "setup_component" and row["component"] == "":
                    errors.append("%s: setup_component row without component" % where)
                if row["sample_kind"] != "setup_component" and row["component"] != "":
                    errors.append("%s: component set on a %s row" % (where, row["sample_kind"]))
                if not SYNC_IMPL_RE.match(row["sync_impl_id"]):
                    errors.append("%s: bad sync_impl_id %r" % (where, row["sync_impl_id"]))
                for col in INT_COLUMNS:
                    v = row[col]
                    if v != "" and not re.match(r"^-?\d+$", v):
                        errors.append("%s: %s is not an integer: %r" % (where, col, v))
                if not re.match(r"^-?\d+$", row["sys_errno"]):
                    errors.append("%s: sys_errno is not an integer" % where)
                key = tuple(row[k] for k in KEY)
                if key in seen:
                    errors.append("%s: duplicate key %s (first at %s)" % (where, key, seen[key]))
                else:
                    seen[key] = where
                ident = tuple(row[k] for k in IDENTITY)
                prev = identity.setdefault(row["config_id"], (ident, where))
                if prev[0] != ident:
                    errors.append("%s: identity collision for config_id %s (differs from %s)" %
                                  (where, row["config_id"], prev[1]))
                summary["status"][row["status"]] += 1
                summary["sample_kind"][row["sample_kind"]] += 1
    summary["status"] = dict(summary["status"])
    summary["sample_kind"] = dict(summary["sample_kind"])
    return errors, summary


def check_enum_table(path):
    cpp = collections.defaultdict(set)
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if line:
                field, value = line.split("\t", 1)
                cpp[field].add(value)
    py = allowed_sets()
    problems = []
    for field in sorted(set(cpp) | set(py)):
        a, b = cpp.get(field, set()), py.get(field, set())
        if a != b:
            problems.append("%s: only C++ %s; only Python %s" % (field, sorted(a - b), sorted(b - a)))
    return problems


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("files", nargs="*")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--print-columns", action="store_true")
    ap.add_argument("--check-enum-table", default=None)
    a = ap.parse_args()
    if a.print_columns:
        print("\n".join(COLUMNS))
        return 0
    if a.check_enum_table:
        problems = check_enum_table(a.check_enum_table)
        for p in problems:
            print("ENUM MISMATCH %s" % p)
        print("RESULT: %s" % ("OK" if not problems else "FAIL"))
        return 0 if not problems else 1
    if not a.files:
        ap.error("no input files")
    errors, summary = validate(a.files)
    if a.json:
        print(json.dumps({"errors": errors, "summary": summary}, indent=2, sort_keys=True))
    else:
        for e in errors:
            print("ERROR %s" % e)
        print("rows=%d status=%s" % (summary["rows"], summary["status"]))
        print("RESULT: %s" % ("OK" if not errors else "FAIL"))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
