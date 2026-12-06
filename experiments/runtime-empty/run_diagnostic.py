import argparse
import csv
import hashlib
import json
import subprocess
import sys
from collections import Counter
from pathlib import Path

REV = "c68792bcd8c6c37caddea50e208d8078f4a7b6cd"

EXPECTED = {
    "bin/cpulp_bench":
        "e8dcc0d81404b76817cd89b321863eebdda6ef8a2280336698a3b37e9073bbf9",
    "src/core/libcpulp_core.a":
        "1d97ac4f560c530ee923ab20b75773151b1dd0e84fcc66f62ff60be1f7ec7ab3",
    "src/runtime/libcpulp_runtime.a":
        "8cb1d890369a7ee93097f7d8ecfa509676560a9a99f3d47702b02d392247c952",
    "src/bench/libcpulp_bench_lib.a":
        "e2488c160d0c3477b97d3a7c2f0d27023ffec46f61d342bdb87f9de3ca6ceeb1",
}

CONFIGS = [
    ("direct", 1),
    ("spawn", 2),
    ("spawn", 4),
    ("spawn", 8),
    ("pool", 2),
    ("pool", 4),
    ("pool", 8),
]

CPU_MAP = [0, 2, 4, 6, 8, 10, 12, 14]


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def git(repo, *args):
    return subprocess.check_output(
        ["git", "-C", str(repo), *args], text=True
    ).strip()


def verify_build(repo, build):
    require(git(repo, "rev-parse", "HEAD") == REV,
            "source revision mismatch")

    require(not git(repo, "status", "--porcelain"),
            "frozen source checkout is dirty")

    for relative, expected in EXPECTED.items():
        require(sha(build / relative) == expected,
                f"build hash mismatch: {relative}")


def validate(path, replicate):
    with path.open(newline="") as f:
        rows = list(csv.DictReader(f))

    require(len(rows) == 105, f"{path}: row count")

    counts = Counter()
    seen = set()

    for row in rows:
        p = int(row["threads"])
        cfg = (row["executor"], p)
        kind = row["sample_kind"]
        index = int(row["sample_index"])
        order = int(row["execution_order"])

        require(int(row["replicate"]) == replicate,
                "replicate mismatch")

        require(0 <= order < 7, "order range")
        require(cfg == CONFIGS[(order + replicate - 1) % 7],
                "configuration order mismatch")

        require(row["status"] == "valid", "invalid sample")
        require(row["scope"] == "runtime_empty_v1", "scope")

        require(kind in ("warmup", "timed"), "sample kind")

        limit = 5 if kind == "warmup" else 10
        require(0 <= index < limit, "sample index")

        key = (cfg, kind, index)
        require(key not in seen, "duplicate sample")
        seen.add(key)

        if kind == "timed":
            require(int(row["elapsed_ns"]) > 0, "elapsed_ns")
        else:
            require(row["elapsed_ns"] == "", "warmup timed")

        expected_cpus = ";".join(map(str, CPU_MAP[:p]))
        require(row["observed_cpus"] == expected_cpus,
                "affinity mismatch")

        expected_threads = p - 1 if cfg[0] == "spawn" else 0

        require(int(row["threads_created"]) == expected_threads,
                "threads_created")

        require(int(row["threads_joined"]) == expected_threads,
                "threads_joined")

        counts[(cfg, kind)] += 1

    for cfg in CONFIGS:
        require(counts[(cfg, "warmup")] == 5, "warmup coverage")
        require(counts[(cfg, "timed")] == 10, "timed coverage")

    return len(rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frozen-repo", required=True)
    ap.add_argument("--campaign-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()

    repo = Path(args.frozen_repo).resolve()
    build = repo / "build/release-avx2"
    campaign_dir = Path(args.campaign_dir).resolve()
    out = Path(args.out_dir).resolve()

    require(not out.exists(), "output directory already exists")

    source = Path(__file__).resolve().with_name(
        "runtime_empty_bench.cpp"
    )

    verify_build(repo, build)

    sys.path.insert(0, str(repo))

    from scripts import capture_platform
    from analysis.rq3.evidence import verify_platform

    campaign = json.loads(
        (campaign_dir / "campaign.json").read_text()
    )

    require(campaign["source_rev"] == REV, "campaign source")
    require(campaign["binary_sha256"] == EXPECTED["bin/cpulp_bench"],
            "campaign binary")

    platform = capture_platform.capture()
    verify_platform(platform, campaign)

    out.mkdir(parents=True, exist_ok=False)

    binary = out / "runtime_empty_bench"

    cmd = [
        "g++", "-std=c++17", "-O3", "-DNDEBUG", "-mavx2",
        "-D_GNU_SOURCE",
        "-ffp-contract=off", "-fno-fast-math",
        "-fno-associative-math",
        "-fno-reciprocal-math",
        "-fno-unsafe-math-optimizations",
        "-Wall", "-Wextra", "-Wpedantic", "-Wshadow",
        "-pthread",
        "-I" + str(repo / "include"),
        "-I" + str(repo / "src"),
        str(source),
        str(build / "src/bench/libcpulp_bench_lib.a"),
        str(build / "src/runtime/libcpulp_runtime.a"),
        str(build / "src/core/libcpulp_core.a"),
        "-o", str(binary),
    ]

    subprocess.run(cmd, check=True)

    total = 0
    files = {}

    for replicate in range(1, 7):
        raw = out / f"r{replicate}.csv"
        log = out / f"r{replicate}.log"

        print(f"DIAGNOSTIC [{replicate}/6]", flush=True)

        with raw.open("x") as stdout, log.open("x") as stderr:
            subprocess.run(
                [str(binary), str(replicate)],
                stdout=stdout, stderr=stderr, check=True
            )

        require("RUNTIME_EMPTY_PASS" in log.read_text(),
                "missing PASS marker")

        total += validate(raw, replicate)

        files[raw.name] = sha(raw)
        files[log.name] = sha(log)

    require(total == 630, "total raw rows")

    verify_build(repo, build)
    verify_platform(capture_platform.capture(), campaign)

    manifest = {
        "schema_version": "runtime_empty_diagnostic_v1",
        "diagnostic_id": "runtime-empty-v1",
        "mode": "diagnostic",
        "source_rev": REV,
        "formal_binary_sha256": EXPECTED["bin/cpulp_bench"],
        "linked_artifact_hashes": EXPECTED,
        "diagnostic_binary_sha256": sha(binary),
        "diagnostic_source_sha256": sha(source),
        "orchestrator_sha256": sha(Path(__file__).resolve()),
        "compiler": subprocess.check_output(
            ["g++", "--version"], text=True
        ).splitlines()[0],
        "compile_command": cmd,
        "platform": platform,
        "cpu_map": CPU_MAP,
        "shape": [1, 2048, 2048],
        "replicates": 6,
        "configuration_order": "cyclic_shift_v1",
        "warmup_per_config": 5,
        "timed_per_config": 10,
        "raw_rows": total,
        "timed_rows": 420,
        "files": files,
        "status": "complete",
    }

    with (out / "manifest.json").open("x") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")

    print("RUNTIME_EMPTY_BUNDLE_COMPLETE")
    print(f"Raw rows: {total}")
    print("Timed rows: 420")
    print("Output:", out)


if __name__ == "__main__":
    main()
