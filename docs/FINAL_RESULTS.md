# Final experimental results

The primary dataset is `pp-final-v1`: six replicates, 60 complete processes, 24,264 valid raw rows, 164 main configurations and 18 sequence cells. The measured source revision is `c68792bcd8c6c37caddea50e208d8078f4a7b6cd`, not the later data-release commit. The formal executable SHA-256 is `e8dcc0d81404b76817cd89b321863eebdda6ef8a2280336698a3b37e9073bbf9`. E0 and platform/build evidence are retained separately. No subsequent diagnostic is pooled with the primary data.

## Evidence map

| Path (repository-relative) | Role |
|---|---|
| `results/campaigns/pp-final-v1/` | Primary raw data, order, authorization, placement and import manifest |
| `results/campaigns/pp-final-v1/derived/rq1/` | E1 primary partition contrasts, speedup/efficiency, paired points and sensitivity |
| `results/campaigns/pp-final-v1/derived/rq2/` | E2/E2a paired contrasts and counterpart model |
| `results/campaigns/pp-final-v1/derived/rq3/` | E3 scope benefits, additive model, cross-dtype and numerical metrics |
| `results/campaigns/pp-final-v1/derived/figures/` | 13 formal/diagnostic figures, PNG and SVG |
| `results/campaigns/pp-final-v1/derived/PROVENANCE.json` | Joint figure input/output hashes (paths relative to repository root) |
| `results/numerical/pp-final-v1/` | 18 complete untimed numerical evidence records and index |
| `results/diagnostics/runtime-empty-v1/` | Supplemental empty-job diagnostic |
| `results/real-model-e4/` | Independent fixed-tensor case study and 3 figures |
| `results/e0/` and `docs/platform/` | E0 gate/case evidence and platform/build identity |

## Method and limitations

Use the original frozen matrix and CPU map `0,2,4,6,8,10,12,14`, on the AMD Ryzen 9 8940HX WSL2 platform. Host settings for formal runs: AC power, G-Helper performance mode, CPU boost disabled, GPU Eco, Windows Balanced. These host settings are manually recorded rather than certified by platform ID. The six replicates were collected within one day rather than the planned multi-day schedule; this limits temporal generalization. Leave-one-day-out is not applicable. Leave-one-replicate-out is descriptive sensitivity, not a replacement for cross-day validation. The six replicates are retained unchanged.

Use paired session medians, not individual calls, as statistical units. Positive ratios use geometric means and signed differences use arithmetic means. Session-block percentile bootstrap: B=10,000, seed=42, descriptive 95% intervals. Engineering thresholds are unchanged ([0.95,1.05]). Prespecified contrasts follow BENCHMARK.md section 3.6; additional curves and comparisons are exploratory. Do not infer causal cache mechanisms without measurements or extrapolate a break-even R. Do not subtract empty-job latency from operator measurements. CTest logs are not included in the collected E0 bundle; the gate report and 714 hashed case records are included.

## Rebuild analysis and figures (no new measurement)

Run from repository root. A fresh external output path is required by RQ1/RQ3.

```bash
C="$PWD/results/campaigns/pp-final-v1"
N="$PWD/results/numerical/pp-final-v1"
O=$(mktemp -d "$HOME/cpulp-analysis-repro.XXXXXX")
python3 -B scripts/validate_raw.py "$C"/raw/*.csv
python3 -B -m analysis.rq1.pipeline --campaign-dir "$C" --out-dir "$O/rq1"
mkdir -p "$O/rq2"
python3 -B -m analysis.rq2.pipeline \
  --e2-raw "$C"/raw/pp-final-v1-r*.csv \
  --e2-manifests "$C"/manifests/pp-final-v1-r*.json \
  --e2a-raw "$C"/raw/pp-final-v1-b*-e2a.csv \
  --e2a-manifests "$C"/manifests/pp-final-v1-b*-e2a.json \
  --seed 42 --replicates 10000 --json-out "$O/rq2/summary.json" --md-out "$O/rq2/report.md"
python3 -B -m analysis.rq3 --campaign-dir "$C" --numerical-dir "$N" --out-dir "$O/rq3"
python3 -m venv .venv
.venv/bin/python -m pip install -r analysis/figures/requirements.txt
.venv/bin/python -B analysis/figures/plot_pp_final.py \
  --analysis-dir "$O" --campaign-dir "$C" \
  --e4-dir "$PWD/results/real-model-e4/full-20261205-124310" \
  --diagnostic-dir "$PWD/results/diagnostics/runtime-empty-v1" \
  --out-dir "$O/figures"
```

This regenerates analysis/plots from stored evidence. It does not require model downloads, recompilation or new measurements. PNG/SVG byte identity may differ by rendering environment, fonts and SVG metadata. Compare numerical content. The released figure hashes identify the actual distributed files. NumPy and Matplotlib are plotting-only dependencies, subject to team approval (D-19).

To rerun the untimed numerical replay, use a separate clean checkout of the measured source revision and its original matching build; see `analysis/rq3/README.md`. A rebuild is not automatically the same binary. For supplemental experiments, see `experiments/runtime-empty/README.md` and `experiments/real-model-e4/README.md`.
