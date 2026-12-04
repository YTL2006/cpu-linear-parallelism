# RQ2 / E2 & E2a analysis (`WP-C5`)

Standard library only (D-19). Run all RQ2 tests from the repository root:

```bash
python3 -B -m unittest analysis.rq2.test_metrics analysis.rq2.test_pipeline -v
```

All test inputs use synthetic fixtures (`synthetic_fixture`), not pilot or formal measurements.

## Modules

- `metrics.py`: core E2/E2a metrics, 5% band classification, counterpart $\hat{L}(R) = S + R \cdot t + F$, and pairing status rules (`paired`, `missing_counterpart`, `mismatched_identity`).
- `pipeline.py`: end-to-end `raw_v1` CSV & `manifest_v1` ingestion built on `analysis/common/` (WP-B5), producing E2 / E2a reports with 10,000-replicate session-block bootstrap 95% intervals, day groups, leave-one-day-out sensitivity, excluded-row tracking, and CLI / Markdown / JSON export.

## CLI Usage

```bash
python3 -B -m analysis.rq2.pipeline \
  --e2-raw results/main/*.csv --e2-manifests results/main/*.manifest.json \
  --e2a-raw results/e2a/*.csv --e2a-manifests results/e2a/*.manifest.json \
  --seed 20261203 --json-out rq2_summary.json --md-out rq2_summary.md
```

## Contract Boundaries (`BENCHMARK.md` §5, §6, §7.1–§7.5, §7.7)

- Never drops invalid or `not_run` rows silently; every excluded `timed` / `sequence` row is recorded in `excluded_rows`.
- Rejects mixed campaign, build, binary, CPU map, platform, or placement policy inside one dataset via `analysis.common.check_single_identity`.
- Marks `Direct1` contrasts (`direct-none-p1`) as `same_p=False`; only `Spawn` vs `Pool` at equal `P` isolates lifecycle overhead cleanly.
- Never extrapolates break-even $R$ or crossover (C-08), never subtracts `runtime_empty_v1` (§7.7), and never substitutes missing or mismatched main-matrix counterparts (§7.5).
