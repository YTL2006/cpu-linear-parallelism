# RQ3 / E3 mathematical core (WP-A5)

A5.1–A5.3 (independent portion). Standard library only. Run from repository root:

    python3 -B -m unittest analysis.rq3.test_metrics analysis.rq3.test_numerical -v

All fixtures are `synthetic_fixture`, not pilot/formal results.

- `metrics.py`: complete q-like E3 grid for each M in {1,8,128}; per-session additive model and scope benefits; same-session cross-dtype ratios; guarded transfer helper.
- `numerical.py`: logical flattened W8A8 output and original FP32-input FP64 reference, NUMERICAL §4. No use of padding or quantized-reference output as the error baseline.

Internal strategy keys follow the config ID suffix without scope: `direct-none-p1`, `pool-m-p4`, `pool-m-p8`, `pool-n-p4`, `pool-n-p8` (M=1 excludes M partition).

The caller/ future B5 adapter must validate session/build/platform/placement/input identity, family q, K=N=2048, dtype, valid timed samples and complete pairing. An incomplete grid is rejected here, not imputed. Future reporting must record missing groups, show available valid paired contrasts as appropriate, and not silently drop data. The complete-grid restriction applies to the fit, not a claim that individual valid contrasts are unusable.

`benefit_transfer` consumes supplied point estimates and intervals; it does not define the final aggregation or resampling estimator. The BC interval touching or crossing zero is treated conservatively as undefined/unstable in addition to the SC band rule. Negative valid transfers are retained. Bootstrap and session summaries belong to B5 and later integration.

Numerical evidence still needs a provenance-bound, untimed export or independent replay with matching input hashes and validated W8A8 output. A checksum alone is insufficient. No runner changes or formal analysis are included.
