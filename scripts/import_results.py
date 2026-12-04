#!/usr/bin/env python3
"""Imports a finished campaign (or E0 group) from the artifacts root into results/ (07 §5.2).
Owner: A (WP-0 Starter). Run MANUALLY by the lead after a campaign; the lead reviews and commits.
Stdlib only.

  import_results.py --from <artifacts-root>/campaigns/<id> --to results/campaigns/<id>

Steps: recompute every file's SHA-256 and compare with artifact_index.jsonl (missing or
mismatched -> abort); check that every raw row's source_rev / binary_sha256 / e0_group_id equal
campaign.json (when present there); refuse to write into a non-empty destination; copy; write
IMPORT_MANIFEST.json (source path, per-file SHA-256, time, importer = $USER).

Formal validation (M1-R2 L1): cpulp_bench does not certify formal status. A campaign whose
campaign.json has mode "formal", and every session manifest with mode "formal", is imported only
if: the manifest's formal_authorization_id names authorizations/<id>.json in the campaign
directory with preflight "PASS" and the same campaign_id / binary_sha256; the manifest's
binary_sha256 equals campaign.json; matrix_sha256 is the campaign's main or E2a plan hash; and
order_sha256 equals the campaign order hash. A formal manifest in a non-formal campaign, or a
non-formal manifest in a formal campaign, is rejected. Otherwise nothing is copied.

Formal session completeness (M1-R2 P1; formal campaigns only): the index must list at least one
session, and EVERY indexed session must have exactly one raw/<session>.csv and one
manifests/<session>.json; its index entries must carry session_id == <session>, exit_code 0 and
status "complete"; the manifest must have session_id == <session>, the campaign's campaign_id,
session_status "complete" and exit_code 0; and the raw CSV must have >= 1 row, pass
validate_raw.validate() (header, schema, enums, integers, duplicate keys, identity collisions)
and carry this session_id / campaign_id / mode "formal" in every row. A formal campaign with any
incomplete, not_run or invalid session is not imported (no silent filtering).
This checks that the imported artifacts are internally valid. It does NOT check protocol
completeness (number of replicates, sessions per block, coverage of days); that is the analysis
pipeline's job.
Pilot / diagnostic / e0 imports are unchanged: partial and not_run sessions are imported as is.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import csv  # noqa: E402
import datetime  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import shutil  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import validate_raw  # noqa: E402


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def formal_problems(src, campaign, index):
    """M1-R2 L1: returns the reasons a campaign's formal sessions are not validated."""
    errors = []
    camp_formal = campaign.get("mode") == "formal"
    for rec in index:
        if not (rec["path"].startswith("manifests/") and rec["path"].endswith(".json")):
            continue
        with open(os.path.join(src, rec["path"])) as f:
            man = json.load(f)
        where = rec["path"]
        if (man.get("mode") == "formal") != camp_formal:
            errors.append("%s: manifest mode %r in a campaign of mode %r" % (where, man.get("mode"), campaign.get("mode")))
            continue
        if not camp_formal:
            continue
        aid = man.get("formal_authorization_id")
        auth_path = os.path.join(src, "authorizations", "%s.json" % aid) if aid else None
        if not aid or not os.path.isfile(auth_path):
            errors.append("%s: formal session without a campaign authorization record (id %r): unverified" % (where, aid))
            continue
        with open(auth_path) as f:
            auth = json.load(f)
        if auth.get("preflight") != "PASS" or auth.get("campaign_id") != campaign.get("campaign_id"):
            errors.append("%s: authorization %s is not a PASS record of this campaign" % (where, aid))
        if auth.get("formal_authorization_id") != aid:
            errors.append(
                "%s: authorization ID does not match its record"
                % where
            )

        authorized_sessions = auth.get("session_ids")

        if (
            not isinstance(authorized_sessions, list)
            or man.get("session_id") not in authorized_sessions
        ):
            errors.append(
                "%s: session not covered by authorization %s"
                % (where, aid)
            )

        build = man.get("build") or {}
        if build.get("binary_sha256") != campaign.get("binary_sha256") or auth.get("binary_sha256") != campaign.get("binary_sha256"):
            errors.append("%s: binary_sha256 differs from campaign.json / authorization" % where)
        contracts = man.get("contracts") or {}
        if contracts.get("matrix_sha256") not in (campaign.get("plan_sha256"), campaign.get("e2a_plan_sha256")):
            errors.append("%s: matrix_sha256 is not a campaign plan hash" % where)
        if contracts.get("order_sha256") != campaign.get("order_sha256") or not campaign.get("order_sha256"):
            errors.append("%s: order_sha256 differs from the campaign order" % where)
    return errors


def formal_session_problems(src, campaign, index):
    """M1-R2 P1: per-session completeness of a formal campaign (see module docstring)."""
    if campaign.get("mode") != "formal":
        return []
    errors = []
    sessions = {}
    for rec in index:
        path = rec.get("path", "")
        sub, _, name = path.partition("/")
        stem, ext = os.path.splitext(name)
        sessions.setdefault(rec.get("session_id"), []).append(rec)
        if rec.get("session_id") != stem:
            errors.append("%s: index session_id %r != file name" % (path, rec.get("session_id")))
        if rec.get("exit_code") != 0 or rec.get("status") != "complete":
            errors.append("%s: index exit_code=%r status=%r (formal import needs a complete session, exit 0)"
                          % (path, rec.get("exit_code"), rec.get("status")))
    if not sessions:
        errors.append("formal campaign has no indexed session (empty artifact_index.jsonl)")
    for sid, recs in sorted(sessions.items(), key=lambda kv: str(kv[0])):
        paths = [r.get("path") for r in recs]
        raw, man = "raw/%s.csv" % sid, "manifests/%s.json" % sid
        placement = "placement/%s.jsonl" % sid

        if any(paths.count(path) != 1
               for path in (raw, man, placement)):
            errors.append(
                "session %s: needs exactly one raw, manifest and placement artifact in the index (got %s)"
                % (sid, paths)
            )
            continue
        if len(set(paths)) != len(paths):
            errors.append("session %s: duplicate index entries" % sid)
        if not (os.path.isfile(os.path.join(src, raw)) and os.path.isfile(os.path.join(src, man))):
            continue   # already reported as "indexed file missing"
        with open(os.path.join(src, man)) as f:
            mf = json.load(f)
        if mf.get("session_id") != sid or mf.get("campaign_id") != campaign.get("campaign_id"):
            errors.append("%s: session_id / campaign_id do not match the index / campaign.json" % man)
        if mf.get("session_status") != "complete" or mf.get("exit_code") != 0:
            errors.append("%s: session_status=%r exit_code=%r (needs complete, 0)"
                          % (man, mf.get("session_status"), mf.get("exit_code")))
        raw_errors, summary = validate_raw.validate([os.path.join(src, raw)])
        if raw_errors:
            errors.append("%s: validate_raw: %d errors (first: %s)" % (raw, len(raw_errors), "; ".join(raw_errors[:3])))
        if summary["rows"] < 1:
            errors.append("%s: no data rows" % raw)
        with open(os.path.join(src, raw), newline="") as f:
            for n, row in enumerate(csv.DictReader(f), 2):
                if (row.get("session_id"), row.get("campaign_id"), row.get("mode")) != (sid, campaign.get("campaign_id"), "formal"):
                    errors.append("%s:%d: session_id / campaign_id / mode do not match the session" % (raw, n))
                    break
    return errors


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--from", dest="src", required=True)
    ap.add_argument("--to", dest="dst", required=True)
    a = ap.parse_args()
    src = os.path.realpath(a.src)
    errors = []
    index = []
    idx_path = os.path.join(src, "artifact_index.jsonl")
    if os.path.isfile(idx_path):
        with open(idx_path) as f:
            index = [json.loads(l) for l in f if l.strip()]
    else:
        errors.append("artifact_index.jsonl missing in %s" % src)
    for rec in index:
        p = os.path.join(src, rec["path"])
        if not os.path.isfile(p):
            errors.append("indexed file missing: %s" % rec["path"])
        elif sha256_file(p) != rec["sha256"]:
            errors.append("SHA-256 mismatch: %s" % rec["path"])
    if errors:
        for error in errors[:50]:
            print("ERROR " + error)
        print("RESULT: FAIL (nothing copied)")
        return 1

    campaign = {}
    cj = os.path.join(src, "campaign.json")
    if os.path.isfile(cj):
        with open(cj) as f:
            campaign = json.load(f)
    for rec in index:
        if rec["path"].startswith("raw/") and rec["path"].endswith(".csv"):
            with open(os.path.join(src, rec["path"]), newline="") as f:
                for row in csv.DictReader(f):
                    for key in ("source_rev", "binary_sha256", "e0_group_id"):
                        want = campaign.get(key)
                        if want and row.get(key) != want:
                            errors.append("%s: %s=%s != campaign.json %s" % (rec["path"], key, row.get(key), want))
                            break
    errors += formal_problems(src, campaign, index)
    errors += formal_session_problems(src, campaign, index)
    if os.path.isdir(a.dst) and os.listdir(a.dst):
        errors.append("destination %s is not empty" % a.dst)
    if errors:
        for e in errors[:50]:
            print("ERROR %s" % e)
        print("RESULT: FAIL (nothing copied)")
        return 1
    os.makedirs(a.dst, exist_ok=True)
    files = {}
    for rec in index:
        out = os.path.join(a.dst, rec["path"])
        os.makedirs(os.path.dirname(out), exist_ok=True)
        shutil.copy2(os.path.join(src, rec["path"]), out)
        files[rec["path"]] = sha256_file(out)
    extras = ["campaign.json", "artifact_index.jsonl", "order.tsv"]
    if os.path.isdir(os.path.join(src, "authorizations")):
        extras += ["authorizations/" + n for n in sorted(os.listdir(os.path.join(src, "authorizations")))]
    for extra in extras:
        if os.path.isfile(os.path.join(src, extra)):
            os.makedirs(os.path.dirname(os.path.join(a.dst, extra)), exist_ok=True)
            shutil.copy2(os.path.join(src, extra), os.path.join(a.dst, extra))
            files[extra] = sha256_file(os.path.join(a.dst, extra))
    with open(os.path.join(a.dst, "IMPORT_MANIFEST.json"), "x") as f:
        json.dump({"source": src, "files": files, "importer": os.environ.get("USER"),
                   "imported_utc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ")},
                  f, indent=2, sort_keys=True)
        f.write("\n")
    print("imported %d files into %s" % (len(files), a.dst))
    return 0


if __name__ == "__main__":
    sys.exit(main())
