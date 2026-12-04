import csv
import json
import tempfile
import unittest
from pathlib import Path

from scripts.validate_raw import COLUMNS

from analysis.rq3.test_pipeline import fixture
from analysis.rq3.campaign import (
    cpu_map_id,
    read_campaign,
    sha256_file,
)

from analysis.rq3.__main__ import analyze_campaign


def dump(path, obj):
    path.write_text(
        json.dumps(obj, indent=2) + "\n",
        encoding="utf-8",
    )


def build_campaign(root, seed=137):
    root.mkdir()

    for sub in ("raw", "manifests", "placement"):
        (root / sub).mkdir()

    index = []
    campaign = None
    cpus = "0,2,4,6,8,10,12,14"
    map_id = cpu_map_id(cpus)
    plan_sha = "a" * 64

    for rep, day in (
        ("r1", "d1"),
        ("r2", "d2"),
    ):
        rows, manifest = fixture(
            m=8, rep=rep, day=day
        )

        first = rows[0]
        cid = first["campaign_id"]
        sid = first["session_id"]

        if campaign is None:
            campaign = {
                "campaign_id": cid,
                "mode": "pilot",
                "bootstrap_seed": seed,
                "input_seed_scheme": "cpulp-input-v2",
                "input_seed": first["input_seed"],
                "source_rev": first["source_rev"],
                "build_variant_id": first["build_variant_id"],
                "binary_sha256": first["binary_sha256"],
                "platform_id": manifest["platform"]["platform_id"],
                "cpu_map": cpus,
                "plan_sha256": plan_sha,
            }

        manifest["session_status"] = "complete"
        manifest["exit_code"] = 0

        manifest["placement"].update(
            cpu_map_id=map_id,
            cpu_map=[int(x) for x in cpus.split(",")],
            policy="pin_and_verify",
        )

        manifest.setdefault(
            "contracts", {}
        )["matrix_sha256"] = plan_sha

        for row in rows:
            row["cpu_map_id"] = map_id

        raw_path = root / "raw" / (sid + ".csv")

        with open(raw_path, "w", newline="", encoding="utf-8") as f:
            writer = csv.DictWriter(
                f, fieldnames=COLUMNS
            )

            writer.writeheader()
            writer.writerows(rows)

        manifest_path = root / "manifests" / (sid + ".json")
        dump(manifest_path, manifest)

        # Synthetic placeholder, not actual affinity evidence.
        placement_path = root / "placement" / (sid + ".jsonl")

        placement_path.write_text(
            '{"synthetic_fixture": true}\n',
            encoding="utf-8",
        )

        for path in (
            raw_path,
            manifest_path,
            placement_path,
        ):
            index.append({
                "session_id": sid,
                "path": str(path.relative_to(root)),
                "sha256": sha256_file(path),
                "bytes": path.stat().st_size,
                "status": "complete",
                "exit_code": 0,
                "plan_sha256": plan_sha,
            })

    dump(root / "campaign.json", campaign)

    (root / "artifact_index.jsonl").write_text(
        "".join(
            json.dumps(record) + "\n"
            for record in index
        ),
        encoding="utf-8",
    )


class CampaignTests(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()

        self.base = Path(self.tmp.name)
        self.root = self.base / "campaign"

        build_campaign(self.root)

    def tearDown(self):
        self.tmp.cleanup()

    def edit_campaign(self, **changes):
        path = self.root / "campaign.json"

        data = json.loads(path.read_text())
        data.update(changes)

        dump(path, data)

    def test_load_and_aggregate_real_pipeline(self):
        out = self.base / "analysis"

        payload = analyze_campaign(
            self.root,
            out,
            replicates=100,
        )

        result = payload["statistics"]

        self.assertEqual(
            result["bootstrap_seed"], 137
        )

        shape = result["shapes"]["8"]

        self.assertEqual(
            shape["n_observed_sessions"], 2
        )

        self.assertEqual(
            shape["dtypes"]["fp32"]["fit"][
                "a_hat_ns"
            ]["interval"]["seed"],
            137,
        )

        self.assertEqual(
            payload["numerical_evidence_status"],
            "pending",
        )

        expected = {
            "summary.json",
            "metrics.csv",
            "session_points.csv",
            "sensitivity.csv",
            "transfer.csv",
            "report.md",
        }

        self.assertEqual(
            {p.name for p in out.iterdir()},
            expected,
        )

        with open(out / "metrics.csv", newline="") as f:
            self.assertTrue(list(csv.DictReader(f)))

        with open(out / "session_points.csv", newline="") as f:
            points = list(csv.DictReader(f))

        self.assertEqual(
            {p["replicate_id"] for p in points},
            {"r1", "r2"},
        )

    def test_missing_seed_rejected(self):
        path = self.root / "campaign.json"
        data = json.loads(path.read_text())

        data.pop("bootstrap_seed")
        dump(path, data)

        with self.assertRaisesRegex(
            ValueError, "bootstrap_seed"
        ):
            read_campaign(self.root, 100)

    def test_invalid_seed_rejected(self):
        self.edit_campaign(bootstrap_seed=-1)

        with self.assertRaisesRegex(
            ValueError, "bootstrap_seed"
        ):
            read_campaign(self.root, 100)

    def test_wrong_scheme_rejected(self):
        self.edit_campaign(
            input_seed_scheme="old-scheme"
        )

        with self.assertRaisesRegex(
            ValueError, "seed scheme"
        ):
            read_campaign(self.root, 100)

    def test_sha256_mismatch_rejected(self):
        raw = next(
            (self.root / "raw").glob("*.csv")
        )

        with open(raw, "ab") as f:
            f.write(b"corrupted")

        with self.assertRaisesRegex(
            ValueError, "SHA-256 mismatch"
        ):
            read_campaign(self.root, 100)

    def test_missing_artifact_rejected(self):
        raw = next(
            (self.root / "raw").glob("*.csv")
        )

        raw.unlink()

        with self.assertRaisesRegex(
            ValueError, "missing or unindexed"
        ):
            read_campaign(self.root, 100)

    def test_mixed_platform_rejected(self):
        self.edit_campaign(
            platform_id="another-platform"
        )

        with self.assertRaisesRegex(
            ValueError, "platform mismatch"
        ):
            read_campaign(self.root, 100)

    def test_formal_without_import_rejected(self):
        self.edit_campaign(mode="formal")

        with self.assertRaisesRegex(
            ValueError, "IMPORT_MANIFEST"
        ):
            read_campaign(self.root, 10000)

    def test_formal_bootstrap_budget_frozen(self):
        self.edit_campaign(mode="formal")

        with self.assertRaisesRegex(
            ValueError, "10000 bootstrap"
        ):
            read_campaign(self.root, 100)

    def test_output_overwrite_rejected(self):
        out = self.base / "analysis"
        out.mkdir()

        with self.assertRaisesRegex(
            ValueError, "already exists"
        ):
            analyze_campaign(
                self.root, out, 100
            )

    def test_output_inside_campaign_rejected(self):
        with self.assertRaisesRegex(
            ValueError, "outside the campaign"
        ):
            analyze_campaign(
                self.root,
                self.root / "analysis",
                100,
            )


if __name__ == "__main__":
    unittest.main()
