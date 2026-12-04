"""Run RQ3 analysis using provenance-checked campaign artifacts."""

import argparse
import sys
from pathlib import Path

from analysis.common.stats import BOOTSTRAP_REPLICATES
from analysis.rq3.aggregate import aggregate_sessions
from analysis.rq3.campaign import read_campaign
from analysis.rq3.report import write_report
from analysis.rq3.evidence import read_bundle


def analyze_campaign(
    campaign_dir,
    out_dir,
    replicates=BOOTSTRAP_REPLICATES,
    numerical_dir=None,
):
    source = Path(campaign_dir).resolve()
    destination = Path(out_dir).resolve()

    if destination.is_relative_to(source):
        raise ValueError(
            "analysis output must be outside the campaign directory"
        )

    repo = Path(__file__).resolve().parents[2]

    if destination.is_relative_to(repo):
        raise ValueError(
            "analysis output must be outside the source checkout"
        )

    if destination.exists():
        raise ValueError(
            f"analysis output already exists: {destination}"
        )

    evidence = read_campaign(
        source,
        replicates=replicates,
    )

    result = aggregate_sessions(
        evidence["collection"],
        seed=evidence["bootstrap_seed"],
        replicates=evidence["bootstrap_replicates"],
    )

    payload = {
        "schema_version": "rq3_analysis_v1",
        "campaign": evidence["campaign"],
        "verified_artifacts": evidence["verified_artifacts"],
        "collection": evidence["collection"],
        "statistics": result,
        "numerical_evidence_status": "pending",
    }

    if numerical_dir is not None:
        numerical = read_bundle(
            source,
            numerical_dir,
            evidence,
        )

        payload["numerical"] = numerical
        payload["numerical_evidence_status"] = numerical["status"]

    write_report(payload, destination)

    return payload


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__
    )

    parser.add_argument(
        "--campaign-dir",
        required=True,
    )

    parser.add_argument(
        "--out-dir",
        required=True,
    )

    parser.add_argument(
        "--bootstrap-replicates",
        type=int,
        default=BOOTSTRAP_REPLICATES,
        help="Pilot debugging only; formal requires 10000",
    )

    parser.add_argument(
        "--numerical-dir",
        default=None,
        help="Verified numerical replay bundle",
    )

    args = parser.parse_args(argv)

    try:
        payload = analyze_campaign(
            args.campaign_dir,
            args.out_dir,
            args.bootstrap_replicates,
            numerical_dir=args.numerical_dir,
        )

    except (OSError, ValueError, KeyError, OverflowError) as exc:
        print(
            f"RQ3 ANALYSIS FAILED: {exc}",
            file=sys.stderr,
        )

        return 1

    result = payload["statistics"]

    print("RQ3 ANALYSIS COMPLETE")
    print("Mode:", payload["campaign"]["mode"])
    print("Bootstrap seed:", result["bootstrap_seed"])
    print("Bootstrap replicates:", result["bootstrap_replicates"])
    print(
        "Numerical evidence:",
        payload["numerical_evidence_status"],
    )
    print("Output:", args.out_dir)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
