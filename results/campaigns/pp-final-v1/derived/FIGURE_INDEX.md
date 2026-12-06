# Figure index

- **rq1_01_primary_partition** (core): E1 primary contrasts, M=8, Pool P=4; six paired replicates, 95% bootstrap intervals. For T(M)/T(N), below 1 favors M partition.
- **rq1_02_speedup_grid** (detail): Exploratory E1 grid, six paired replicates. Blank cells not in design. See speedup.csv for intervals.
- **rq1_03_efficiency_grid** (detail): Exploratory E1 grid, six paired replicates. Blank cells not in design. See speedup.csv for intervals.
- **rq2_01_primary_e2** (core): Q M=1, N partition, P=4 (Direct 1T); six paired replicates. Only equal-P Spawn/Pool isolates lifecycle overhead.
- **rq2_02_spawn_pool** (core): E2a measured R only; six sequence blocks, 95% bootstrap interval. No interpolated crossover.
- **rq2_02_direct_pool** (core): E2a measured R only; six sequence blocks, 95% bootstrap interval. No interpolated crossover.
- **rq2_03_counterpart** (detail): 108 paired-by-replicate counterpart estimates; descriptive only, different processes. No interval.
- **rq3_01_primary_benefit** (core): Prespecified Q M=8 P=4 contrasts, six sessions; signed arithmetic means and session bootstrap intervals. Scope differences are not pure quantization cost.
- **rq3_02_primary_residual** (core): Prespecified Q M=8 P=4 contrasts, six sessions; signed arithmetic means and session bootstrap intervals. Scope differences are not pure quantization cost.
- **rq3_03_cross_dtype** (detail): Cross-dtype comparisons, not same-dtype parallel speedup. Six paired replicates; compute comparison diagnostic.
- **rq3_04_numerical** (core): 18 validated input sessions; dots are sessions, orange line is arithmetic mean. Not model quality.
- **rq2_04_runtime_empty** (core): Independent diagnostic, GM of six process medians; whiskers min/max medians, not confidence intervals. Do not subtract from formal latency.
- **e4_01_error** (core): Single fixed tensor set per shape and dataset, three timing repeats do not create numerical independence. Layer-level error, not LLM accuracy.
- **e4_02_tradeoff** (core): M=128, Pool-M 8T; ratio GM over three timing repetitions; one fixed error value per tensor set.
- **e4_03_best_speedup** (detail): Descriptive GM of three paired timing repeats; select best GM among Direct 1T, Pool 4T, Pool 8T, separately by dataset. Fixed tensors, not independent input samples.
- **quality_01_rq1_loro** (appendix): RQ1 96 contrasts; largest deviation from full six-replicate GM when one replicate is omitted. No data deleted.
