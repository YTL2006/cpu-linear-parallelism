"""Run untimed numerical replays using the measured campaign binary."""

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

from analysis.rq3.campaign import (
    cpu_map_id,
    read_campaign,
    sha256_file,
)

from analysis.rq3.evidence import (
    build_targets,
    validate_evidence,
    verify_platform,
)

from scripts import capture_platform


REPO = Path(__file__).resolve().parents[2]


def run_replays(
    campaign_dir,
    build_dir,
    out_dir,
    plan=None,
):
    source = Path(campaign_dir).resolve()
    build = Path(build_dir).resolve()
    out = Path(out_dir).resolve()

    if out.exists():
        raise ValueError(
            f"replay output already exists: {out}"
        )

    if out.is_relative_to(source):
        raise ValueError(
            "replay output must be outside source campaign"
        )

    if out.is_relative_to(REPO):
        raise ValueError(
            "replay output must be outside source checkout"
        )

    evidence = read_campaign(source)
    campaign = evidence["campaign"]

    bench = build / "bin" / "cpulp_bench"

    if not bench.is_file():
        raise ValueError("benchmark executable missing")

    actual_sha = sha256_file(bench)

    if actual_sha != campaign["binary_sha256"]:
        raise ValueError(
            "replay binary differs from measured binary"
        )

    build_info = json.loads(
        (build / "build_info.json").read_text()
    )

    for field in ("source_rev", "build_variant_id"):
        if build_info.get(field) != campaign[field]:
            raise ValueError(
                f"replay build {field} mismatch"
            )

    if plan is None:
        plan = (
            REPO
            / "configs"
            / "generated"
            / "main_matrix_v1.tsv"
        )

    plan = Path(plan).resolve()

    if sha256_file(plan) != campaign["plan_sha256"]:
        raise ValueError(
            "replay plan differs from measured plan"
        )

    platform = capture_platform.capture()

    verify_platform(platform, campaign)

    targets, missing = build_targets(
        source, evidence
    )

    if not targets:
        raise ValueError(
            "no eligible numerical replay sessions"
        )

    out.mkdir(parents=True, exist_ok=False)

    files = {}

    for i, (sid, target) in enumerate(
        sorted(targets.items()), 1
    ):
        print(
            f"REPLAY [{i}/{len(targets)}] {sid}",
            flush=True,
        )

        block = f"q-m{target['m']}"
        session_out = out / sid

        cmd = [
            str(bench),

            "--mode", "diagnostic",
            "--numerical-replay", "1",

            "--artifacts-root", str(out),
            "--output-dir", str(session_out),

            "--plan", str(plan),
            "--block", block,

            "--campaign-id", campaign["campaign_id"],
            "--replicate-id", target["replicate_id"],
            "--session-id", sid,

            "--input-seed", str(campaign["input_seed"]),

            "--cpu-map", campaign["cpu_map"],
            "--cpu-map-id", cpu_map_id(campaign["cpu_map"]),

            "--source-rev", campaign["source_rev"],
            "--build-variant-id", campaign["build_variant_id"],
            "--binary-sha256", campaign["binary_sha256"],
        ]

        subprocess.run(cmd, check=True)

        path = session_out / "numerical_evidence.json"

        data = json.loads(path.read_text())

        # Reject mismatched evidence immediately, not after all replays.
        validate_evidence(data, target)

        files[sid] = sha256_file(path)

    # Recheck binary, execution environment and source evidence
    # before certifying the bundle as complete.
    if sha256_file(bench) != actual_sha:
        raise ValueError("benchmark binary changed during replay")

    verify_platform(
        capture_platform.capture(),
        campaign,
    )

    for relative, expected in evidence["verified_artifacts"].items():
        if sha256_file(source / relative) != expected:
            raise ValueError(
                f"source artifact changed during replay: {relative}"
            )

    index = {
        "schema_version": "rq3_numerical_index_v1",
        "campaign_id": campaign["campaign_id"],
        "platform": platform,
        "source_artifacts": evidence["verified_artifacts"],
        "missing_sessions": missing,
        "files": files,
    }

    # Write the index only after all eligible replays succeed.
    with open(
        out / "numerical_index.json",
        "x",
        encoding="utf-8",
    ) as f:
        json.dump(
            index, f,
            indent=2,
            sort_keys=True,
            allow_nan=False,
        )

        f.write("\n")

    return index


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__
    )

    parser.add_argument("--campaign-dir", required=True)
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--plan", default=None)

    args = parser.parse_args(argv)

    try:
        index = run_replays(
            args.campaign_dir,
            args.build_dir,
            args.out_dir,
            args.plan,
        )

    except (
        OSError,
        ValueError,
        KeyError,
        OverflowError,
        subprocess.CalledProcessError,
    ) as exc:
        print(
            f"NUMERICAL REPLAY FAILED: {exc}",
            file=sys.stderr,
        )

        return 1

    print("NUMERICAL BUNDLE COMPLETE")
    print("Verified sessions:", len(index["files"]))
    print("Missing sessions:", len(index["missing_sessions"]))
    print("Output:", args.out_dir)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
