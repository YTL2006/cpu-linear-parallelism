# results/ — imported data only (01 §6; 07 §5.2; R1.1 N02)

Nothing writes here while a program runs. `cpulp_bench`, `run_campaign.py` and `e0_gate.py` write
only to an artifacts root **outside** the checkout. After a campaign (or an E0 group) the lead runs
`scripts/import_results.py`, which re-hashes every file against `artifact_index.jsonl`, copies it
and writes `IMPORT_MANIFEST.json`; the lead then reviews and commits manually.

| Subdirectory | Content | In Git | Usable for conclusions |
|---|---|---|---|
| `campaigns/<campaign_id>/` | formal raw CSV, manifests, placement, campaign.json, derived/ | yes | yes |
| `e0/<e0_group_id>/` | e0_report.json + case records + CTest logs | yes | gate evidence |
| `diagnostics/<diag_id>/` | diagnostic mode output | yes (marked diagnostic) | descriptive only |
| `pilot/<pilot_id>/` | `summary.md` only; raw is ignored | summary only | **no** |
| `scratch/` | personal | never | no |
