"""RQ3 campaign ingestion and provenance validation."""

import hashlib
import json
import re
from pathlib import Path

from analysis.common.raw import load_raw, load_manifest
from analysis.common.stats import BOOTSTRAP_REPLICATES
from analysis.rq3.pipeline import collect_sessions


INPUT_SEED_SCHEME = "cpulp-input-v2"

SESSION_ARTIFACTS = (
    ("raw", ".csv"),
    ("manifests", ".json"),
    ("placement", ".jsonl"),
)


def sha256_file(path):
    h = hashlib.sha256()

    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)

    return h.hexdigest()


def read_json(path):
    with open(path, encoding="utf-8") as f:
        obj = json.load(f)

    if not isinstance(obj, dict):
        raise ValueError(f"{path}: expected JSON object")

    return obj


def safe_path(root, relative):
    path = (root / relative).resolve()

    if not path.is_relative_to(root):
        raise ValueError(
            f"artifact escapes campaign directory: {relative}"
        )

    return path


def check_u64(value, name):
    if type(value) is not int or not 0 <= value < 2**64:
        raise ValueError(f"invalid {name}: {value!r}")

    return value


def check_file(root, relative, expected):
    path = safe_path(root, relative)

    if not path.is_file():
        raise ValueError(f"missing artifact: {relative}")

    actual = sha256_file(path)

    if actual != expected:
        raise ValueError(
            f"SHA-256 mismatch: {relative}"
        )

    return path


def cpu_map_id(text):
    tokens = text.split(",")

    if not all(
        t.isascii() and t.isdecimal()
        for t in tokens
    ):
        raise ValueError("invalid campaign CPU map")

    cpus = [int(t) for t in tokens]

    if len(cpus) > 64 or len(set(cpus)) != len(cpus):
        raise ValueError("invalid campaign CPU map")

    canonical = ",".join(str(cpu) for cpu in cpus)

    return (
        "cpumap-"
        + hashlib.sha256(
            canonical.encode("ascii")
        ).hexdigest()[:16]
    )


def read_campaign(root, replicates=BOOTSTRAP_REPLICATES):
    root = Path(root).resolve()

    campaign = read_json(root / "campaign.json")

    mode = campaign.get("mode")

    if mode not in ("pilot", "formal"):
        raise ValueError(
            "RQ3 campaign analysis requires pilot or formal mode"
        )

    cid = campaign.get("campaign_id")

    if (
        not isinstance(cid, str)
        or re.fullmatch(
            r"[A-Za-z0-9][A-Za-z0-9_.-]*", cid
        ) is None
    ):
        raise ValueError("invalid campaign ID")

    seed = check_u64(
        campaign.get("bootstrap_seed"),
        "bootstrap_seed",
    )

    if (
        campaign.get("input_seed_scheme")
        != INPUT_SEED_SCHEME
    ):
        raise ValueError(
            "missing or incompatible input seed scheme"
        )

    if type(replicates) is not int or replicates < 1:
        raise ValueError("invalid bootstrap replicate count")

    if mode == "formal" and replicates != BOOTSTRAP_REPLICATES:
        raise ValueError(
            "formal analysis requires 10000 bootstrap replicates"
        )

    for key in (
        "source_rev",
        "build_variant_id",
        "binary_sha256",
        "platform_id",
        "cpu_map",
        "input_seed",
        "plan_sha256",
    ):
        if not campaign.get(key):
            raise ValueError(
                f"campaign missing {key}"
            )

    expected_map_id = cpu_map_id(campaign["cpu_map"])

    # Formal results must first pass the project importer.
    imported = None

    import_path = root / "IMPORT_MANIFEST.json"

    if import_path.is_file():
        imported = read_json(import_path)["files"]

        if not isinstance(imported, dict):
            raise ValueError("invalid import manifest")

    elif mode == "formal":
        raise ValueError(
            "formal results require IMPORT_MANIFEST.json"
        )

    checked = {}

    def verify(relative, expected=None):
        if imported is not None:
            if relative not in imported:
                raise ValueError(
                    f"artifact missing from import manifest: {relative}"
                )

            if expected is not None:
                if imported[relative] != expected:
                    raise ValueError(
                        f"index/import hash mismatch: {relative}"
                    )

            expected = imported[relative]

        path = safe_path(root, relative)

        if not path.is_file():
            raise ValueError(f"missing artifact: {relative}")

        actual = sha256_file(path)

        if expected is not None and actual != expected:
            raise ValueError(f"SHA-256 mismatch: {relative}")

        checked[relative] = actual

        return path

    verify("campaign.json")
    index_path = verify("artifact_index.jsonl")

    # Select only q-like sessions used by E3.
    sid_pattern = re.compile(
        re.escape(cid)
        + r"-(.+)-q-m(?:1|8|128)"
    )

    sessions = {}

    with open(index_path, encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue

            record = json.loads(line)

            sid = record["session_id"]

            if not sid_pattern.fullmatch(sid):
                continue

            records = sessions.setdefault(sid, [])

            records.append(record)

    if not sessions:
        raise ValueError("no indexed q-like sessions")

    # Do not silently ignore orphan q-like CSVs/manifests.
    for sub, ext in SESSION_ARTIFACTS:
        actual = {
            p.name[:-len(ext)]
            for p in (root / sub).glob("*" + ext)
            if sid_pattern.fullmatch(
                p.name[:-len(ext)]
            )
        }

        if actual != set(sessions):
            raise ValueError(
                f"{sub}: missing or unindexed q-like session artifacts"
            )

    if mode == "formal":
        for key in (
            "e0_group_id",
            "order_sha256",
        ):
            if not campaign.get(key):
                raise ValueError(
                    f"formal campaign missing {key}"
                )

        verify("order.tsv", campaign["order_sha256"])

    all_rows = []
    manifests = []

    for sid, records in sorted(sessions.items()):
        expected_paths = {
            f"{sub}/{sid}{ext}"
            for sub, ext in SESSION_ARTIFACTS
        }

        actual_paths = [
            r["path"] for r in records
        ]

        if (
            set(actual_paths) != expected_paths
            or len(actual_paths) != len(expected_paths)
        ):
            raise ValueError(
                f"{sid}: incomplete or duplicate index records"
            )

        for record in records:
            relative = record["path"]

            path = verify(
                relative,
                record["sha256"],
            )

            if path.stat().st_size != record["bytes"]:
                raise ValueError(
                    f"artifact size mismatch: {relative}"
                )

            if record.get("plan_sha256") != campaign["plan_sha256"]:
                raise ValueError(
                    f"{sid}: index plan identity mismatch"
                )

        raw_path = root / "raw" / (sid + ".csv")
        manifest_path = root / "manifests" / (sid + ".json")

        manifest = load_manifest(str(manifest_path))
        rows = load_raw([str(raw_path)])

        if not rows:
            raise ValueError(f"{sid}: empty raw session")

        if (
            manifest["session_id"] != sid
            or manifest["campaign_id"] != cid
            or manifest["mode"] != mode
        ):
            raise ValueError(
                f"{sid}: manifest identity mismatch"
            )

        for record in records:
            if (
                record["status"] != manifest["session_status"]
                or record["exit_code"] != manifest["exit_code"]
            ):
                raise ValueError(
                    f"{sid}: index/manifest status mismatch"
                )

        build = manifest["build"]

        for key in (
            "source_rev",
            "build_variant_id",
            "binary_sha256",
        ):
            if build.get(key) != campaign[key]:
                raise ValueError(
                    f"{sid}: manifest {key} mismatch"
                )

        if (
            manifest["platform"]["platform_id"]
            != campaign["platform_id"]
        ):
            raise ValueError(
                f"{sid}: platform mismatch"
            )

        placement = manifest["placement"]

        if (
            placement["cpu_map_id"] != expected_map_id
            or placement["policy"] != "pin_and_verify"
            or placement.get("cpu_map") != [
                int(v)
                for v in campaign["cpu_map"].split(",")
            ]
        ):
            raise ValueError(
                f"{sid}: placement identity mismatch"
            )

        if (
            str(manifest["seeds"]["input_seed"])
            != str(campaign["input_seed"])
        ):
            raise ValueError(
                f"{sid}: manifest input seed mismatch"
            )

        contracts = manifest["contracts"]

        if contracts["matrix_sha256"] != campaign["plan_sha256"]:
            raise ValueError(
                f"{sid}: manifest plan mismatch"
            )

        if mode == "formal":
            if (
                manifest["session_status"] != "complete"
                or manifest["exit_code"] != 0
            ):
                raise ValueError(
                    f"{sid}: incomplete formal session"
                )

            if (
                contracts.get("order_sha256")
                != campaign["order_sha256"]
            ):
                raise ValueError(
                    f"{sid}: manifest order mismatch"
                )

            aid = manifest.get("formal_authorization_id")

            if (
                not isinstance(aid, str)
                or re.fullmatch(r"[A-Za-z0-9_-]+", aid) is None
            ):
                raise ValueError(
                    f"{sid}: invalid formal authorization ID"
                )

            auth_path = verify(
                f"authorizations/{aid}.json"
            )

            auth = read_json(auth_path)

            if (
                auth.get("preflight") != "PASS"
                or auth.get("formal_authorization_id") != aid
                or auth.get("campaign_id") != cid
                or auth.get("binary_sha256")
                    != campaign["binary_sha256"]
                or auth.get("e0_group_id")
                    != campaign["e0_group_id"]
                or sid not in auth.get("session_ids", [])
            ):
                raise ValueError(
                    f"{sid}: formal authorization mismatch"
                )

        expected = {
            "session_id": sid,
            "campaign_id": cid,
            "mode": mode,
            "source_rev": campaign["source_rev"],
            "build_variant_id": campaign["build_variant_id"],
            "binary_sha256": campaign["binary_sha256"],
            "cpu_map_id": expected_map_id,
            "input_seed": str(campaign["input_seed"]),
        }

        if mode == "formal":
            expected["e0_group_id"] = campaign["e0_group_id"]

        for row in rows:
            for key, value in expected.items():
                if row[key] != value:
                    raise ValueError(
                        f"{sid}: raw {key} mismatch"
                    )

        all_rows.extend(rows)
        manifests.append(manifest)

    collection = collect_sessions(
        all_rows, manifests
    )

    return {
        "campaign": campaign,
        "collection": collection,
        "bootstrap_seed": seed,
        "bootstrap_replicates": replicates,
        "verified_artifacts": checked,
    }
