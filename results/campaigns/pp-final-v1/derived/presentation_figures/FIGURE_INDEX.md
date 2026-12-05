# Slide-ready figure library

Main = recommended core narrative; alternative/support = optional.

- **RQ1_01_Best_Speedup_and_Strategy_Heatmap** (main): Compact best-strategy overview; no inference that winners differ significantly.
- **RQ1_02_Best_Speedup_by_Workload_Bars** (alternative): Same best-strategy point estimates as RQ1_01, grouped by workload.
- **RQ1_03_M_vs_N_Partition_Primary_Contrast** (main): All prespecified RQ1 primary contrasts; original ratio direction retained.
- **RQ2_01_Sequence_Amortization_Spawn_and_Direct_vs_Pool** (main): Both E2a primary contrasts across all measured sequence lengths.
- **RQ2_02_Thread_Management_Overhead_Bars** (support): Independent diagnostic; lower latency is better. Direct omitted from chart because its near-timer-scale measurement is not comparable on a linear scale.
- **RQ3_01_Parallel_Benefit_Compute_vs_Operator** (main): All four primary dtype/partition absolute benefit pairs; fixed common scale.
- **RQ3_02_INT8_Acceleration_Compute_vs_Full_Operator** (support): Fixed 8T comparison; not the RQ3 primary contrast.
- **E4_01_Quantization_Error_Real_vs_Synthetic_Heatmap** (main): Fixed-input numerical error for all nine shapes; common heatmap scale.
- **E4_02_Real_Model_W8A8_Speedup_and_Error** (support): Real model fixed 8T slice; two aligned panels, no dual axis or implied causal correlation.
