# Runtime-empty diagnostic

Independent diagnostic (not raw_v1 formal data). Six processes, seven configurations each, 5 warmups and 10 timed calls; 420 timed observations. Shape (M,K,N)=(1,2048,2048), Direct 1T uses none partition, Spawn and Pool P=2,4,8 use N partition. Reuses the frozen runtime, core and benchmark timing libraries; separately compiled executable is not an E0-certified formal binary. The timed interval is `Executor::run(make_empty_job(...))`, including its dispatch/synchronization and Spawn create/pin/join. Pool start and teardown are outside the interval. No matrix arithmetic. CPU placement and lifecycle are checked outside the timer. Order is a cyclic shift (six of seven rotations), not fully position-balanced. Runs are subsequent to formal measurement, not same-session observations.

From repository root, with the original clean frozen checkout and original matching libraries available:

```bash
python3 -B experiments/runtime-empty/run_diagnostic.py \
  --frozen-repo "$HOME/pp-final/github/cpu-linear-parallelism" \
  --campaign-dir "$PWD/results/campaigns/pp-final-v1" \
  --out-dir "$HOME/runtime-empty-repro-$(date +%s)"
```

The script checks library and formal binary hashes, platform identity and CPU map. The archived result manifest and 6 CSV/log pairs are in `results/diagnostics/runtime-empty-v1/`. The diagnostic executable is not included. The figure uses GM of process medians and min/max process medians, not bootstrap intervals. Direct is timer-sensitive. Do not subtract these values from formal measurements.
