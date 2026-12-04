# RQ3 / E3 Analysis Pipeline (WP-A5)

Research question: How much of the compute-scope parallelism benefit
transfers to the full operator scope?

Standard library only (D-19).

## Module structure

- `metrics.py`: per-session additive model, scope benefits,
  cross-dtype ratios and guarded benefit transfer.
- `numerical.py`: W8A8 numerical error metrics against the original
  FP32-input FP64 reference.
- `pipeline.py`: validated session collection, session medians,
  paired E3 metrics and missing-data records.
- `aggregate.py`: session-level statistical aggregation,
  bootstrap intervals, day/window groups and LODO sensitivity.
- `campaign.py`: campaign identity, artifact integrity and seed checks.
- `report.py`: JSON, CSV and Markdown reporting.
- `__main__.py`: campaign analysis CLI.

## Experiment grid

The analysis covers q-like configurations with:

- M = 1, 8, 128
- K = N = 2048
- FP32 and W8A8
- Compute and operator scopes
- Direct1, Pool-M-P4/P8 and Pool-N-P4/P8
- M = 1 excludes M partition

Internal strategy keys:

- direct-none-p1
- pool-m-p4
- pool-m-p8
- pool-n-p4
- pool-n-p8

## Statistical contract

The independent experimental unit is a session or replicate,
not an individual timed call.

Positive latency ratios use geometric means.
Signed latency differences use arithmetic means.

Bootstrap intervals use session-level resampling with a
95% percentile interval and 10000 bootstrap replicates.

The bootstrap seed is read from campaign.json.

The analysis retains:

- Individual session points
- Day and time-window groups
- Leave-one-day-out sensitivity
- Missing sessions and configurations
- Excluded timed samples and exclusion reasons

Partial grids retain available paired contrasts.
Complete additive model fits require the full strategy grid
for the corresponding session and dtype.

Negative unconstrained A_hat values are preserved.
Only the constrained additive model uses max(0, A_hat).

Benefit transfer uses mean(BO) / mean(BC) over the same
matched sessions, subject to both the compute-speedup
interval and BC stability guards.

Scope difference is not pure quantization cost.
Model predictions are descriptive, not causal evidence.

## Campaign analysis

Run from the repository root:

```sh
python3 -B -m analysis.rq3 \
    --campaign-dir "$CAMPAIGN_DIR" \
    --out-dir "$ANALYSIS_DIR"
```

The output directory must not exist and must be outside both
the source checkout and the campaign directory.

Formal analysis requires imported campaign evidence,
including IMPORT_MANIFEST.json.

The bootstrap seed cannot be overridden through the CLI.

Pilot debugging may use a smaller bootstrap budget:

```sh
python3 -B -m analysis.rq3 \
    --campaign-dir "$CAMPAIGN_DIR" \
    --out-dir "$ANALYSIS_DIR" \
    --bootstrap-replicates 200
```

Pilot results must not support formal performance conclusions.

## Output files

| File | Contents |
|---|---|
| summary.json | Session collection, statistics and provenance |
| metrics.csv | Statistical estimates and intervals |
| session_points.csv | Individual session-level points |
| sensitivity.csv | Day/window and leave-one-day-out summaries |
| transfer.csv | Matched benefit-transfer estimates |
| report.md | Human-readable statistical report |

## Numerical evidence

Numerical metrics compare logical W8A8 output elements against
the original FP32-input FP64 reference, following NUMERICAL section 4.

Padding and quantized-reference outputs must not be used as
the numerical error baseline.

Numerical evidence collection still requires a provenance-bound,
untimed export or independent replay with matching input hashes
and validated W8A8 output.

A checksum alone is insufficient.

Cross-dtype latency ratios alone are not sufficient for the
final RQ3 conclusions.

## Tests

Run all RQ3 unit and integration tests:

```sh
python3 -B -m unittest \
    analysis.rq3.test_metrics \
    analysis.rq3.test_numerical \
    analysis.rq3.test_pipeline \
    analysis.rq3.test_aggregate \
    analysis.rq3.test_campaign \
    -v
```

All synthetic fixtures are software validation evidence,
not pilot or formal measurement results.

## Phase 3: Numerical replay and evidence analysis

The numerical replay uses the same benchmark executable as the
measured campaign, with an independent untimed diagnostic path.

Replay requires matching binary SHA-256, build identity, plan hash,
platform identity, CPU map and original input seed scheme.

Run from the repository root:

    python3 -B -m analysis.rq3.replay \
        --campaign-dir "$CAMPAIGN_DIR" \
        --build-dir "$BUILD_DIR" \
        --out-dir "$NUMERICAL_DIR"

Then analyze performance and numerical evidence together:

    python3 -B -m analysis.rq3 \
        --campaign-dir "$CAMPAIGN_DIR" \
        --numerical-dir "$NUMERICAL_DIR" \
        --out-dir "$ANALYSIS_DIR"

The replay bundle index is written only after every eligible replay
passes validation.

The analysis compares actual W8A8 output against the independent
original FP32-input FP64 reference.

Replay input hashes, quantized weight hashes, scales and output
checksums must match measured pre/post validation records.

Numerical evidence is counted once per session, not once per
strategy. Strategy-level trade-offs may share numerical metrics
without treating them as independent observations.

Additional outputs:

- numerical.csv: one numerical observation per input session
- numerical_tradeoffs.csv: matched latency and numerical error
- summary.json: numerical provenance, coverage and metrics
- report.md: numerical error tables and descriptive shape summaries

Formal numerical coverage requires all 18 q-like input sessions
and complete E3 W8A8 operator strategy evidence.

These numerical metrics describe synthetic-input approximation
error, not real LLM quality.

Additional test:

    python3 -B -m unittest analysis.rq3.test_evidence -v
