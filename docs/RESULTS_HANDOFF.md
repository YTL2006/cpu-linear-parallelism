# Results handoff and reporting responsibilities

Use `docs/FINAL_RESULTS.md` for data locations, methods and regeneration commands. All three RQ statistics and 16 figures have been generated; review the results rather than repeating the data-processing work. See the joint figure index at `results/campaigns/pp-final-v1/derived/FIGURE_INDEX.md`.

| Owner | Primary question and next work | Recommended figures |
|---|---|---|
| 余青澔 (B) | RQ1: explain the prespecified shape × partition contrast, check speedup/efficiency and small-M exceptions; review the added RQ1 pipeline. | `rq1_01_primary_partition`, `rq1_02_speedup_grid` |
| 曹錸森 (C) | RQ2: interpret equal-P Spawn/Pool and E2a measured R; check counterpart-model deviations; review empty-job diagnostic. | `rq2_01_primary_e2`, `rq2_02_spawn_pool`, `rq2_02_direct_pool`, `rq2_04_runtime_empty` |
| 李彥霆 (A) | RQ3: interpret absolute parallel benefit, scope differences and additive residuals; distinguish cross-dtype ratios; numerical replay and E4, methodology and final synthesis. | `rq3_01_primary_benefit`, `rq3_02_primary_residual`, `rq3_03_cross_dtype`, `rq3_04_numerical`, `e4_01_error`, `e4_02_tradeoff` |

## Starting findings (verify and explain)

- RQ1 primary: M=8, Pool P=4. FP32 T_M/T_N is 0.8756 (up), 0.5685 (down), ratio of ratios 1.5404; W8A8 0.7630, 0.5874, ratio of ratios 1.2989. The down shape favors M partition relatively more. This does not establish a specific cache mechanism. Exploratory E1: 85/90 Pool vs Direct contrasts are classified gain; four unresolved and one loss. The Q M=1 boundary deserves discussion.
- RQ2 primary: Q M=1, P=4 Spawn/Pool GM 2.2517 FP32, 2.4742 W8A8; Direct/Pool remains unresolved at this point. E2a R=256 Spawn/Pool 2.1957 FP32, 2.1788 W8A8; Direct/Pool 1.1293 and 0.9233 respectively. Pool can amortize lifecycle cost without necessarily beating serial execution. Empty-job at P=8 gives ~4.87x Spawn/Pool descriptively; do not subtract it from operator time.
- RQ3 primary: Q M=8 P=4, FP32 M partition mean compute benefit 3.209 ms, operator benefit 2.994 ms; scope-difference change 0.215 ms [0.073, 0.365]. W8A8 M partition compute/OP benefits 1.754/1.735 ms; scope difference change 0.019 ms [-0.010,0.050]. W8A8 N partition mean operator benefit is slightly larger than compute benefit, so avoid claiming universal attenuation. Distinguish same-dtype parallel-benefit transfer from FP32/W8A8 cross-dtype acceleration. Assess signed residuals and uncertainty in the full tables. Synthetic Q relative L2 mean ~0.56% across M, from 18 validated input sessions.
- E4 descriptive: fixed real tensors show much higher relative L2 than matched synthetic data (~0.56%), most clearly down projection (~12.87–14.90%). The best measured parallel strategy is generally consistent across datasets; this is not full-model quality or a generalization across layers/models. Discuss plausible data-distribution effects without asserting causality.

## Reporting

Each owner should check the primary contrasts and intervals, choose 2–4 main figures, explain both expected results and exceptions, state limitations, and draft their report/slides. Use supplementary figures for questions. A coordinates terminology, scope and shared visual style. No additional performance runs are required for this handoff; any later measurement must be independent and explicitly labeled. Review shared plotting dependencies and added code in the PR.
