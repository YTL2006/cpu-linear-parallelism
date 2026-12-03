# RQ2 / E2 & E2a mathematical and pairing core (WP-C5)

Standard library only. Run unit tests from the repository root:

```bash
python3 -B -m unittest analysis.rq2.test_metrics -v
```

All test inputs use synthetic fixtures (`synthetic_fixture`), not pilot or formal measurements.

## Scope & Contract Boundaries (`BENCHMARK.md` §7.1–§7.5, `C_SPEC.md` §10)

- **Shared statistical primitives**: finite positive `median`, `geometric_mean`, and 5% threshold interval classification (`classify_ratio_interval`: `gain`, `loss`, `equivalent`, `unresolved`).
- **E2 steady-state same-session pairing**: enforces `status == "valid"` and at least 10 valid timed samples (`not_run` otherwise); evaluates `t_spawn_over_t_pool` (`same_p=True`), plus `t_direct_over_t_pool` and `t_direct_over_t_spawn` explicitly flagged `same_p=False` because Direct uses `P = 1`.
- **E2a amortization trend**: enforces at least 3 valid sequences per cell (`not_run` otherwise), computes per-block cell medians $L_{\text{cell}, b}$ and paired ratios `L_spawn/L_pool` (`same_p=True`) and `L_direct/L_pool` (`same_p=False`). Does **not** compute break-even $R$ or crossover extrapolation (C-08).
- **E2a counterpart linear estimate**: computes descriptive $\hat{L}(R) = S + R \cdot t + F$ from main-matrix counterpart `q-m1-<dtype>-<strategy>-op` (Direct1 maps to `direct-none-p1`, never `P = 4`). Rejects mismatched config identities, flags platform/build differences as `mismatched_identity`, flags missing/invalid/insufficient counterparts as `missing_counterpart`, preserves measured $L_{\text{cell}, b}$, and reports per-cell paired/unpaired counts without substitution.
- **Not included here**: raw CSV ingestion, `runtime_empty_v1` subtraction (prohibited by §7.7), block bootstrap, day clustering, and leave-one-day-out sensitivity belong to `analysis/common/` (WP-B5) and integration.
