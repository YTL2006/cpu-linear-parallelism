#!/usr/bin/env python3
"""E0-I-REL-01 main-matrix acceptance. Owner: A (WP-0).

Runs the real candidate bench binary in E0 mode.
No benchmark timing samples are collected.
"""

import csv
import hashlib
import json
import os
import subprocess
import sys

from collections import Counter, defaultdict
from pathlib import Path


EXPECTED_BLOCK_COUNTS = {
    "q-m1": 20,
    "q-m8": 36,
    "q-m128": 36,
    "up-m1": 8,
    "up-m8": 14,
    "up-m128": 14,
    "down-m1": 8,
    "down-m8": 14,
    "down-m128": 14,
}

EXPECTED_COMPONENTS = {
    "caller_affinity",
    "alloc_first_touch",
    "weight_prep",
    "plan",
    "executor_start",
}

EXPECTED_KINDS = Counter({
    "setup_component": 5,
    "setup_total": 1,
    "validation_pre": 1,
    "validation_post": 1,
    "teardown": 1,
})

SCOPE_NAMES = {
    "op": "operator_preallocated_v1",
    "cp": "compute_prequantized_v1",
}

IDENTITY_COLUMNS = (
    "config_id",
    "experiments",
    "family",
    "m",
    "k",
    "n",
    "dtype",
    "executor",
    "partition",
    "requested_p",
)

BLOCK_TIMEOUT_S = 180


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def sha256_file(path):
    h = hashlib.sha256()

    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024*1024), b""):
            h.update(chunk)

    return h.hexdigest()


def read_json(path):
    with path.open() as f:
        return json.load(f)


def read_csv(path):
    with path.open(newline="") as f:
        return list(csv.DictReader(f))


def run_command(command, timeout=BLOCK_TIMEOUT_S):
    result = subprocess.run(
        [str(arg) for arg in command],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        timeout=timeout,
    )

    if result.stdout:
        print(result.stdout, end="", flush=True)

    return result.returncode


# ============================================================
# Load the frozen main matrix.
# ============================================================

def load_main_matrix(source):
    path = (
        source / "configs" / "generated"
        / "main_matrix_v1.tsv"
    )

    with path.open(newline="") as f:
        reader = csv.DictReader(f, delimiter="\t")
        fields = reader.fieldnames
        rows = list(reader)

    require(fields is not None, "missing TSV header")

    require(
        len(rows) == 164,
        f"expected 164 configurations, got {len(rows)}",
    )

    ids = [row["config_id"] for row in rows]

    require(
        len(set(ids)) == 164,
        "duplicate configuration IDs",
    )

    counts = Counter(
        row["process_block"] for row in rows
    )

    require(
        dict(counts) == EXPECTED_BLOCK_COUNTS,
        f"unexpected block coverage: {counts}",
    )

    for row in rows:
        require(
            row["scope"] in SCOPE_NAMES,
            f"unexpected scope: {row}",
        )

        require(
            row["sequence_r"] == "0",
            f"sequence row in main matrix: {row}",
        )

        require(
            row["warmups"] == "5"
            and row["timed"] == "10",
            f"unexpected formal sample counts: {row}",
        )

    return fields, rows


def make_e0_plan(source, tmp, smoke):
    fields, original = load_main_matrix(source)

    if smoke:
        # Real q-like M=1 W8A8 configurations.
        # Does not depend on the unfinished B3 kernel.
        selected = [
            row for row in original
            if row["process_block"] == "q-m1"
            and row["dtype"] == "w8a8"
        ]

        require(
            len(selected) == 10,
            "expected 10 q-m1 W8A8 configurations",
        )
    else:
        selected = original

    path = tmp / "rel01_plan.tsv"
    expected = defaultdict(dict)

    with path.open("x", newline="") as f:
        writer = csv.DictWriter(
            f,
            fieldnames=fields,
            delimiter="\t",
            lineterminator="\n",
        )

        writer.writeheader()

        for original_row in selected:
            row = dict(original_row)

            # Correctness only; preserve treatments.
            row["warmups"] = "0"
            row["timed"] = "0"

            writer.writerow(row)

            block = row["process_block"]
            cid = row["config_id"]

            expected[block][cid] = row

    return path, expected


# ============================================================
# Verify one configuration's raw records.
# ============================================================

def verify_config(rows, expected):
    cid = expected["config_id"]

    actual_kinds = Counter(
        row["sample_kind"] for row in rows
    )

    require(
        actual_kinds == EXPECTED_KINDS,
        f"{cid}: unexpected samples {actual_kinds}",
    )

    components = {
        row["component"]
        for row in rows
        if row["sample_kind"] == "setup_component"
    }

    require(
        components == EXPECTED_COMPONENTS,
        f"{cid}: incomplete setup components",
    )

    for row in rows:
        require(
            row["status"] == "valid",
            f"{cid}: invalid raw row {row}",
        )

        require(
            row["error_code"] == "ok",
            f"{cid}: unexpected error {row}",
        )

        for col in IDENTITY_COLUMNS:
            require(
                row[col] == expected[col],
                f"{cid}: {col} identity mismatch",
            )

        require(
            row["scope"] == SCOPE_NAMES[expected["scope"]],
            f"{cid}: scope mismatch",
        )

    pre = next(
        row for row in rows
        if row["sample_kind"] == "validation_pre"
    )

    post = next(
        row for row in rows
        if row["sample_kind"] == "validation_post"
    )

    p = int(expected["requested_p"])
    partition = expected["partition"]

    if partition == "m":
        active = min(p, int(expected["m"]))
    elif partition == "n":
        active = min(p, int(expected["n"]))
    else:
        active = 1

    expected_workers = (
        active-1
        if expected["executor"] == "spawn"
        else 0
    )

    for row in (pre, post):
        require(
            row["correctness"] == "pass",
            f"{cid}: correctness did not pass",
        )

        require(
            row["elapsed_ns"] == "",
            f"{cid}: validation contains timing",
        )

        require(
            int(row["active_p"]) == active,
            f"{cid}: active P mismatch",
        )

        require(
            int(row["threads_created"]) == expected_workers,
            f"{cid}: threads_created mismatch",
        )

        require(
            int(row["threads_joined"]) == expected_workers,
            f"{cid}: threads_joined mismatch",
        )

        require(
            bool(row["checksum"]),
            f"{cid}: missing checksum",
        )

    require(
        pre["checksum"] == post["checksum"],
        f"{cid}: pre/post checksum mismatch",
    )


# ============================================================
# Verify one process block.
# ============================================================

def verify_block(
    rows,
    expected,
    manifest,
    block,
    session,
    build_info,
    binary_sha,
    plan_sha,
    platform,
    cpu_map,
):
    require(
        manifest["schema_version"] == "manifest_v1",
        f"{session}: manifest schema mismatch",
    )

    require(
        manifest["mode"] == "e0",
        f"{session}: incorrect manifest mode",
    )

    require(
        manifest["session_id"] == session,
        f"{session}: manifest session mismatch",
    )

    require(
        manifest["session_status"] == "complete"
        and manifest["exit_code"] == 0,
        f"{session}: session not complete",
    )

    require(
        manifest["build"]["binary_sha256"] == binary_sha,
        f"{session}: manifest binary hash mismatch",
    )

    require(
        manifest["build"]["source_rev"]
        == build_info["source_rev"],
        f"{session}: source revision mismatch",
    )

    require(
        manifest["build"]["build_variant_id"]
        == build_info["build_variant_id"],
        f"{session}: build variant mismatch",
    )

    require(
        manifest["contracts"]["matrix_sha256"] == plan_sha,
        f"{session}: matrix hash mismatch",
    )

    require(
        manifest["platform"]["platform_id"]
        == platform["platform_id"],
        f"{session}: platform mismatch",
    )

    require(
        manifest["placement"]["cpu_map"] == cpu_map,
        f"{session}: CPU map mismatch",
    )

    require(
        manifest["placement"]["policy"] == "pin_and_verify",
        f"{session}: affinity policy mismatch",
    )

    grouped = defaultdict(list)

    for row in rows:
        require(
            row["mode"] == "e0",
            f"{session}: incorrect raw mode",
        )

        require(
            row["session_id"] == session
            and row["process_block_id"] == block,
            f"{session}: raw session/block mismatch",
        )

        require(
            row["binary_sha256"] == binary_sha,
            f"{session}: raw binary hash mismatch",
        )

        require(
            row["source_rev"] == build_info["source_rev"]
            and row["build_variant_id"]
            == build_info["build_variant_id"],
            f"{session}: raw build identity mismatch",
        )

        require(
            row["input_seed"] == "1",
            f"{session}: input seed mismatch",
        )

        grouped[row["config_id"]].append(row)

    require(
        set(grouped) == set(expected),
        f"{session}: configuration coverage mismatch",
    )

    for cid, config in expected.items():
        verify_config(grouped[cid], config)

    # All configurations in one block share X and W.
    for col in ("x_hash", "w_hash"):
        hashes = {row[col] for row in rows}

        require(
            len(hashes) == 1 and "" not in hashes,
            f"{session}: inconsistent {col}",
        )

    require(
        len(rows) == len(expected)*9,
        f"{session}: unexpected raw row count",
    )


# ============================================================
# Real bench execution.
# ============================================================

def main():
    require(
        len(sys.argv) == 5,
        "usage: release_main.py TMP SOURCE BENCH full|smoke",
    )

    tmp = Path(sys.argv[1]).resolve()
    source = Path(sys.argv[2]).resolve()
    bench = Path(sys.argv[3]).resolve()
    mode = sys.argv[4]

    require(mode in ("full", "smoke"), "invalid mode")

    smoke = mode == "smoke"

    require(bench.is_file(), "missing cpulp_bench")

    build = bench.parent.parent
    build_path = build / "build_info.json"

    build_info = read_json(build_path)

    preset = build_info["variant_inputs"]["cmake"]["preset"]

    if not smoke:
        require(
            preset in ("release-portable", "release-avx2"),
            "REL-01 requires a release candidate build",
        )

        require(
            build_info["fault_injection"] is False
            and build_info["trace"] is False,
            "invalid release candidate flags",
        )

    binary_sha = sha256_file(bench)

    require(
        binary_sha == build_info["binaries"]["cpulp_bench"],
        "bench SHA-256 differs from build_info",
    )

    allowed = sorted(os.sched_getaffinity(0))

    if len(allowed) < 8:
        print("NOT_RUN: requires 8 allowed CPUs")
        return 77

    cpu_map = allowed[:8]
    cpu_map_arg = ",".join(map(str, cpu_map))

    print(f"preset={preset}")
    print(f"binary_sha256={binary_sha}")
    print(f"cpu_map={cpu_map_arg}", flush=True)

    platform_path = tmp / "platform.json"

    require(
        run_command([
            sys.executable,
            "-B",
            source / "scripts" / "capture_platform.py",
            "--out",
            platform_path,
        ]) == 0,
        "platform capture failed",
    )

    platform = read_json(platform_path)

    require(
        bool(platform["platform_id"]),
        "missing platform ID",
    )

    print(
        "platform_id=" + platform["platform_id"],
        flush=True,
    )

    plan, expected_blocks = make_e0_plan(
        source, tmp, smoke
    )

    plan_sha = sha256_file(plan)

    out = tmp / "run_out"

    completed = 0
    raw_count = 0
    seen = set()

    for block, expected in expected_blocks.items():
        session = "rel01-r1-" + block

        print(
            f"[RUN] {block}: {len(expected)} configs",
            flush=True,
        )

        rc = run_command([
            bench,
            "--mode", "e0",
            "--artifacts-root", tmp,
            "--output-dir", out,
            "--plan", plan,
            "--block", block,
            "--session-id", session,
            "--campaign-id", "rel01",
            "--replicate-id", "r1",
            "--input-seed", "1",
            "--cpu-map", cpu_map_arg,
            "--build-info", build_path,
            "--platform-json", platform_path,
            "--source-rev", build_info["source_rev"],
            "--build-variant-id",
            build_info["build_variant_id"],
            "--binary-sha256", binary_sha,
        ])

        csv_path = out / "raw" / (session + ".csv")

        manifest_path = (
            out / "manifests" / (session + ".json")
        )

        if rc == 77:
            manifest = read_json(manifest_path)
            rows = read_csv(csv_path)

            require(
                manifest["session_status"] == "not_run"
                and manifest["exit_code"] == 77,
                "inconsistent NOT_RUN manifest",
            )

            require(
                all(row["status"] != "invalid" for row in rows),
                "invalid rows before stub exit",
            )

            print(
                f"NOT_RUN: core dependency in {block}; "
                f"completed={completed}",
                flush=True,
            )

            return 77

        require(
            rc == 0,
            f"{session}: bench exited {rc}",
        )

        require(
            run_command([
                sys.executable,
                "-B",
                source / "scripts" / "validate_raw.py",
                csv_path,
            ]) == 0,
            f"{session}: raw schema validation failed",
        )

        rows = read_csv(csv_path)
        manifest = read_json(manifest_path)

        verify_block(
            rows,
            expected,
            manifest,
            block,
            session,
            build_info,
            binary_sha,
            plan_sha,
            platform,
            cpu_map,
        )

        require(
            not seen.intersection(expected),
            "configuration executed more than once",
        )

        seen.update(expected)
        completed += len(expected)
        raw_count += len(rows)

        print(
            f"[PASS] {block}: "
            f"{len(expected)} configurations",
            flush=True,
        )

    target = 10 if smoke else 164

    require(
        completed == target and len(seen) == target,
        f"incomplete coverage: {completed}/{target}",
    )

    require(
        raw_count == target*9,
        "incomplete raw evidence",
    )

    require(
        sha256_file(bench) == binary_sha,
        "binary changed during acceptance",
    )

    print(
        f"REL-01 {'SMOKE' if smoke else 'FULL'}: "
        f"{completed}/{target} configurations PASS",
        flush=True,
    )

    print(f"raw_rows={raw_count}")
    print("warmup_rows=0 timed_rows=0")

    return 0


if __name__ == "__main__":
    sys.exit(main())