# analysis/common: shared statistics core (WP-B5)

Standard library only. Used by `rq1/` (B), `rq2/` (C) and `rq3/` (A). Run the tests from the repository root:

```bash
python3 -B -m unittest analysis.common.test_stats analysis.common.test_raw -v
```

All test inputs are synthetic (`campaign_id = synthetic_fixture`), never pilot or formal measurements.

## Modules

| Module | Contents | Contract |
|---|---|---|
| `stats.py` | `median`, `session_median` (fewer than 10 valid samples gives `None` = not_run), `paired_ratio` (baseline / strategy), `ratio_of_ratios`, `geometric_mean`, `bootstrap_gm_interval` (session-block, B = 10,000, percentile 95%, fixed seed), `bootstrap_mean_interval` (same, for signed ns quantities such as RQ3's B_C, B_O, D_p, §7.6 rule 1), `classify_ratio_interval` (gain / loss / equivalent / unresolved), `group_by_day`, `leave_one_day_out`, `summarize_ratios` (all of the above for one comparison) | BENCHMARK §7.1 to §7.3 |
| `raw.py` | `load_raw` (validates with `scripts/validate_raw.py`), `load_manifest`, `check_single_identity` (rejects mixed campaign, build, binary, CPU map, platform or placement policy), `session_medians` (lists every excluded timed row with its rule), `paired_points` (same-session pairing, missing sessions listed), `ratio_of_ratios_by_replicate` (cross-shape pairing) | BENCHMARK §5, §6, §7.1, §7.7 |
| `synthetic.py` | `make_row`, `timed_rows`, `write_csv`: valid synthetic raw_v1 rows for tests | B_SPEC §4.5 |

## Typical use

```python
from analysis.common import (check_single_identity, load_raw, paired_points,
                             session_medians, summarize_ratios)

rows = load_raw(csv_paths)
check_single_identity(rows, manifests)
pairs = paired_points(session_medians(rows), "q-m1-fp32-direct-none-p1-op", "q-m1-fp32-pool-n-p4-op")
summary = summarize_ratios("direct/pool", pairs.points, seed=bootstrap_seed)
# summary.geometric_mean, summary.interval, summary.classification,
# summary.points, summary.day_groups, summary.leave_one_day_out; pairs.missing
```

## Choices left open by the contract

- Percentile: linear interpolation (Hyndman-Fan type 7, the numpy default).
- Bootstrap: `random.Random(seed)`; each replicate draws n session ratios with replacement and averages their logs.
- A timed row is used when `status == valid` and `elapsed_ns > 0`. Slow valid samples are always kept.
- Cross-shape points from processes on different days get `day_id = "<day a>|<day b>"`, so the mismatch stays visible.
- `summarize_ratios` with data from a single day returns an empty leave-one-day-out table.

## Not included

- Bootstrap seed source: the seed is a parameter. `campaign.json` has no bootstrap seed field yet (§7.2 says it is recorded there).
- `runtime_empty_v1` subtraction (prohibited by §7.7), figures, and any package beyond the standard library (D-19).
