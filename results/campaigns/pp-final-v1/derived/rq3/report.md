# RQ3 / E3 Analysis

- Campaign: `pp-final-v1`
- Mode: `formal`
- Bootstrap seed: 42
- Bootstrap replicates: 10000
- Independent unit: session / replicate
- Interval: descriptive percentile bootstrap, 95%

**Pilot results must not support formal conclusions.**

Signed latency differences are in ns.
Scope difference is not pure quantization cost.
Predicted speedup is descriptive, not empirical evidence.
Cross-dtype comparisons require numerical error evidence.

## Coverage

| M | Observed sessions |
|---:|---:|
| 1 | 6 |
| 8 | 6 |
| 128 | 6 |

Unobserved shapes: []
Missing formal sessions: []

## Statistical summaries

| M | dtype | strategy | cohort | metric | n | estimate | 95% interval | status / class |
|---:|---|---|---|---|---:|---:|---|---|
| 1 | fp32 | all | fit | a_hat_ns | 6 | -5893.03 | [-22457.7, 12166.9] | ok |
| 1 | fp32 | all | fit | a_plus_ns | 6 | 7342.53 | [0, 17646.1] | ok |
| 1 | fp32 | all | fit | fixed_fraction | 6 | 0.0133512 | [0, 0.0333839] | ok |
| 1 | fp32 | direct-none-p1 | contrasts | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | fp32 | direct-none-p1 | contrasts | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | fp32 | direct-none-p1 | contrasts | bc_ns | 6 | 0 | [0, 0] | ok |
| 1 | fp32 | direct-none-p1 | contrasts | bo_ns | 6 | 0 | [0, 0] | ok |
| 1 | fp32 | direct-none-p1 | contrasts | d_ns | 6 | -36915.6 | [-76486.1, 1383.33] | ok |
| 1 | fp32 | direct-none-p1 | contrasts | d_minus_d1_ns | 6 | 0 | [0, 0] | ok |
| 1 | fp32 | direct-none-p1 | complete_fit_metrics | residual_ns | 6 | -44258.1 | [-79357.3, -11021.1] | ok |
| 1 | fp32 | direct-none-p1 | complete_fit_metrics | residual_fraction | 6 | -0.0851849 | [-0.148659, -0.0240313] | ok |
| 1 | fp32 | direct-none-p1 | complete_fit_metrics | predicted_operator_speedup | 6 | 1 | [1, 1] | ok |
| 1 | fp32 | direct-none-p1 | complete_fit_metrics | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | fp32 | direct-none-p1 | transfer_cohort | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | fp32 | direct-none-p1 | transfer_cohort | bc_ns | 6 | 0 | [0, 0] | ok |
| 1 | fp32 | direct-none-p1 | transfer_cohort | bo_ns | 6 | 0 | [0, 0] | ok |
| 1 | fp32 | pool-n-p4 | contrasts | compute_speedup | 6 | 1.14781 | [1.08248, 1.21474] | gain |
| 1 | fp32 | pool-n-p4 | contrasts | operator_speedup | 6 | 1.0576 | [0.973846, 1.14842] | unresolved |
| 1 | fp32 | pool-n-p4 | contrasts | bc_ns | 6 | 76988.3 | [43013.2, 110142] | ok |
| 1 | fp32 | pool-n-p4 | contrasts | bo_ns | 6 | 31285.5 | [-13449.8, 76868] | ok |
| 1 | fp32 | pool-n-p4 | contrasts | d_ns | 6 | 8787.25 | [-11011.3, 24758.8] | ok |
| 1 | fp32 | pool-n-p4 | contrasts | d_minus_d1_ns | 6 | 45702.8 | [4819.08, 92497.9] | ok |
| 1 | fp32 | pool-n-p4 | complete_fit_metrics | residual_ns | 6 | 1444.72 | [-14728.6, 16101.8] | ok |
| 1 | fp32 | pool-n-p4 | complete_fit_metrics | residual_fraction | 6 | 0.000966411 | [-0.0322515, 0.0298364] | ok |
| 1 | fp32 | pool-n-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 1.14663 | [1.08067, 1.21255] | ok |
| 1 | fp32 | pool-n-p4 | complete_fit_metrics | operator_speedup | 6 | 1.0576 | [0.973846, 1.14842] | unresolved |
| 1 | fp32 | pool-n-p4 | transfer_cohort | compute_speedup | 6 | 1.14781 | [1.08248, 1.21474] | gain |
| 1 | fp32 | pool-n-p4 | transfer_cohort | bc_ns | 6 | 76988.3 | [43013.2, 110142] | ok |
| 1 | fp32 | pool-n-p4 | transfer_cohort | bo_ns | 6 | 31285.5 | [-13449.8, 76868] | ok |
| 1 | fp32 | pool-n-p8 | contrasts | compute_speedup | 6 | 0.993841 | [0.945903, 1.03076] | unresolved |
| 1 | fp32 | pool-n-p8 | contrasts | operator_speedup | 6 | 0.914506 | [0.831825, 1.0054] | unresolved |
| 1 | fp32 | pool-n-p8 | contrasts | bc_ns | 6 | -1486.42 | [-28396.2, 19176.2] | ok |
| 1 | fp32 | pool-n-p8 | contrasts | bo_ns | 6 | -48851.2 | [-102472, 4769.42] | ok |
| 1 | fp32 | pool-n-p8 | contrasts | d_ns | 6 | 10449.2 | [-13578.8, 35106.7] | ok |
| 1 | fp32 | pool-n-p8 | contrasts | d_minus_d1_ns | 6 | 47364.8 | [3512.83, 91216.8] | ok |
| 1 | fp32 | pool-n-p8 | complete_fit_metrics | residual_ns | 6 | 3106.72 | [-16398.9, 25540.1] | ok |
| 1 | fp32 | pool-n-p8 | complete_fit_metrics | residual_fraction | 6 | 0.00423194 | [-0.0276826, 0.0399547] | ok |
| 1 | fp32 | pool-n-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 0.994896 | [0.949249, 1.03052] | ok |
| 1 | fp32 | pool-n-p8 | complete_fit_metrics | operator_speedup | 6 | 0.914506 | [0.831825, 1.0054] | unresolved |
| 1 | fp32 | pool-n-p8 | transfer_cohort | compute_speedup | 6 | 0.993841 | [0.945903, 1.03076] | unresolved |
| 1 | fp32 | pool-n-p8 | transfer_cohort | bc_ns | 6 | -1486.42 | [-28396.2, 19176.2] | ok |
| 1 | fp32 | pool-n-p8 | transfer_cohort | bo_ns | 6 | -48851.2 | [-102472, 4769.42] | ok |
| 1 | w8a8 | all | fit | a_hat_ns | 6 | 22390.6 | [13303.9, 33737.4] | ok |
| 1 | w8a8 | all | fit | a_plus_ns | 6 | 22390.6 | [13303.9, 33737.4] | ok |
| 1 | w8a8 | all | fit | fixed_fraction | 6 | 0.0632844 | [0.038319, 0.0934072] | ok |
| 1 | w8a8 | direct-none-p1 | contrasts | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | w8a8 | direct-none-p1 | contrasts | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | w8a8 | direct-none-p1 | contrasts | bc_ns | 6 | 0 | [0, 0] | ok |
| 1 | w8a8 | direct-none-p1 | contrasts | bo_ns | 6 | 0 | [0, 0] | ok |
| 1 | w8a8 | direct-none-p1 | contrasts | d_ns | 6 | 34006 | [15062.8, 67429.1] | ok |
| 1 | w8a8 | direct-none-p1 | contrasts | d_minus_d1_ns | 6 | 0 | [0, 0] | ok |
| 1 | w8a8 | direct-none-p1 | complete_fit_metrics | residual_ns | 6 | 11615.4 | [-3351.59, 34932.9] | ok |
| 1 | w8a8 | direct-none-p1 | complete_fit_metrics | residual_fraction | 6 | 0.026754 | [-0.00994127, 0.0806181] | ok |
| 1 | w8a8 | direct-none-p1 | complete_fit_metrics | predicted_operator_speedup | 6 | 1 | [1, 1] | ok |
| 1 | w8a8 | direct-none-p1 | complete_fit_metrics | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | w8a8 | direct-none-p1 | transfer_cohort | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 1 | w8a8 | direct-none-p1 | transfer_cohort | bc_ns | 6 | 0 | [0, 0] | ok |
| 1 | w8a8 | direct-none-p1 | transfer_cohort | bo_ns | 6 | 0 | [0, 0] | ok |
| 1 | w8a8 | pool-n-p4 | contrasts | compute_speedup | 6 | 0.872511 | [0.847757, 0.900875] | loss |
| 1 | w8a8 | pool-n-p4 | contrasts | operator_speedup | 6 | 0.910613 | [0.848483, 1.01143] | unresolved |
| 1 | w8a8 | pool-n-p4 | contrasts | bc_ns | 6 | -47664 | [-58093.2, -36221.2] | ok |
| 1 | w8a8 | pool-n-p4 | contrasts | bo_ns | 6 | -33640.3 | [-60706.1, 7253.42] | ok |
| 1 | w8a8 | pool-n-p4 | contrasts | d_ns | 6 | 19982.3 | [10468.3, 27617.8] | ok |
| 1 | w8a8 | pool-n-p4 | contrasts | d_minus_d1_ns | 6 | -14023.7 | [-46023, 6506.25] | ok |
| 1 | w8a8 | pool-n-p4 | complete_fit_metrics | residual_ns | 6 | -2408.22 | [-12328.2, 6895.28] | ok |
| 1 | w8a8 | pool-n-p4 | complete_fit_metrics | residual_fraction | 6 | -0.0069437 | [-0.0326435, 0.0168617] | ok |
| 1 | w8a8 | pool-n-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 0.878804 | [0.853476, 0.907663] | ok |
| 1 | w8a8 | pool-n-p4 | complete_fit_metrics | operator_speedup | 6 | 0.910613 | [0.848483, 1.01143] | unresolved |
| 1 | w8a8 | pool-n-p4 | transfer_cohort | compute_speedup | 6 | 0.872511 | [0.847757, 0.900875] | loss |
| 1 | w8a8 | pool-n-p4 | transfer_cohort | bc_ns | 6 | -47664 | [-58093.2, -36221.2] | ok |
| 1 | w8a8 | pool-n-p4 | transfer_cohort | bo_ns | 6 | -33640.3 | [-60706.1, 7253.42] | ok |
| 1 | w8a8 | pool-n-p8 | contrasts | compute_speedup | 6 | 0.585787 | [0.562163, 0.607273] | loss |
| 1 | w8a8 | pool-n-p8 | contrasts | operator_speedup | 6 | 0.629134 | [0.5896, 0.700408] | loss |
| 1 | w8a8 | pool-n-p8 | contrasts | bc_ns | 6 | -230187 | [-251872, -213126] | ok |
| 1 | w8a8 | pool-n-p8 | contrasts | bo_ns | 6 | -209364 | [-236537, -164378] | ok |
| 1 | w8a8 | pool-n-p8 | contrasts | d_ns | 6 | 13183.3 | [1512.75, 25311.6] | ok |
| 1 | w8a8 | pool-n-p8 | contrasts | d_minus_d1_ns | 6 | -20822.7 | [-59811.2, 7837.25] | ok |
| 1 | w8a8 | pool-n-p8 | complete_fit_metrics | residual_ns | 6 | -9207.22 | [-25912, 5088.11] | ok |
| 1 | w8a8 | pool-n-p8 | complete_fit_metrics | residual_fraction | 6 | -0.0167781 | [-0.0473365, 0.00886873] | ok |
| 1 | w8a8 | pool-n-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 0.601362 | [0.573048, 0.626079] | ok |
| 1 | w8a8 | pool-n-p8 | complete_fit_metrics | operator_speedup | 6 | 0.629134 | [0.5896, 0.700408] | loss |
| 1 | w8a8 | pool-n-p8 | transfer_cohort | compute_speedup | 6 | 0.585787 | [0.562163, 0.607273] | loss |
| 1 | w8a8 | pool-n-p8 | transfer_cohort | bc_ns | 6 | -230187 | [-251872, -213126] | ok |
| 1 | w8a8 | pool-n-p8 | transfer_cohort | bo_ns | 6 | -209364 | [-236537, -164378] | ok |
| 1 | fp32/w8a8 | direct-none-p1 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.5259 | [1.36558, 1.69574] | gain |
| 1 | fp32/w8a8 | direct-none-p1 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.79166 | [1.65838, 1.9181] | gain |
| 1 | fp32/w8a8 | pool-n-p4 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.31383 | [1.23381, 1.39736] | gain |
| 1 | fp32/w8a8 | pool-n-p4 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.36193 | [1.29226, 1.42777] | gain |
| 1 | fp32/w8a8 | pool-n-p8 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.04974 | [1.01551, 1.07957] | unresolved |
| 1 | fp32/w8a8 | pool-n-p8 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.05604 | [1.00634, 1.10819] | unresolved |
| 8 | fp32 | all | fit | a_hat_ns | 6 | -26639 | [-73160.5, 9091.15] | ok |
| 8 | fp32 | all | fit | a_plus_ns | 6 | 6278.22 | [0, 18834.6] | ok |
| 8 | fp32 | all | fit | fixed_fraction | 6 | 0.00118576 | [0, 0.00355728] | ok |
| 8 | fp32 | direct-none-p1 | contrasts | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | fp32 | direct-none-p1 | contrasts | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | fp32 | direct-none-p1 | contrasts | bc_ns | 6 | 0 | [0, 0] | ok |
| 8 | fp32 | direct-none-p1 | contrasts | bo_ns | 6 | 0 | [0, 0] | ok |
| 8 | fp32 | direct-none-p1 | contrasts | d_ns | 6 | -187813 | [-356164, -36400.4] | ok |
| 8 | fp32 | direct-none-p1 | contrasts | d_minus_d1_ns | 6 | 0 | [0, 0] | ok |
| 8 | fp32 | direct-none-p1 | complete_fit_metrics | residual_ns | 6 | -194091 | [-356164, -42678.6] | ok |
| 8 | fp32 | direct-none-p1 | complete_fit_metrics | residual_fraction | 6 | -0.0465985 | [-0.0897643, -0.00863955] | ok |
| 8 | fp32 | direct-none-p1 | complete_fit_metrics | predicted_operator_speedup | 6 | 1 | [1, 1] | ok |
| 8 | fp32 | direct-none-p1 | complete_fit_metrics | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | fp32 | direct-none-p1 | transfer_cohort | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | fp32 | direct-none-p1 | transfer_cohort | bc_ns | 6 | 0 | [0, 0] | ok |
| 8 | fp32 | direct-none-p1 | transfer_cohort | bo_ns | 6 | 0 | [0, 0] | ok |
| 8 | fp32 | pool-m-p4 | contrasts | compute_speedup | 6 | 3.32165 | [3.19685, 3.4618] | gain |
| 8 | fp32 | pool-m-p4 | contrasts | operator_speedup | 6 | 3.1193 | [2.96751, 3.27755] | gain |
| 8 | fp32 | pool-m-p4 | contrasts | bc_ns | 6 | 3.20882e+06 | [2.96961e+06, 3.45069e+06] | ok |
| 8 | fp32 | pool-m-p4 | contrasts | bo_ns | 6 | 2.99412e+06 | [2.70792e+06, 3.27432e+06] | ok |
| 8 | fp32 | pool-m-p4 | contrasts | d_ns | 6 | 26888.5 | [-28364.2, 79622.2] | ok |
| 8 | fp32 | pool-m-p4 | contrasts | d_minus_d1_ns | 6 | 214701 | [73400, 364628] | ok |
| 8 | fp32 | pool-m-p4 | complete_fit_metrics | residual_ns | 6 | 20610.3 | [-38572.4, 79622.2] | ok |
| 8 | fp32 | pool-m-p4 | complete_fit_metrics | residual_fraction | 6 | 0.0143722 | [-0.0258695, 0.0546139] | ok |
| 8 | fp32 | pool-m-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 3.31307 | [3.18515, 3.4618] | ok |
| 8 | fp32 | pool-m-p4 | complete_fit_metrics | operator_speedup | 6 | 3.1193 | [2.96751, 3.27755] | gain |
| 8 | fp32 | pool-m-p4 | transfer_cohort | compute_speedup | 6 | 3.32165 | [3.19685, 3.4618] | gain |
| 8 | fp32 | pool-m-p4 | transfer_cohort | bc_ns | 6 | 3.20882e+06 | [2.96961e+06, 3.45069e+06] | ok |
| 8 | fp32 | pool-m-p4 | transfer_cohort | bo_ns | 6 | 2.99412e+06 | [2.70792e+06, 3.27432e+06] | ok |
| 8 | fp32 | pool-m-p8 | contrasts | compute_speedup | 6 | 4.35973 | [4.21223, 4.55151] | gain |
| 8 | fp32 | pool-m-p8 | contrasts | operator_speedup | 6 | 4.17816 | [3.91881, 4.39154] | gain |
| 8 | fp32 | pool-m-p8 | contrasts | bc_ns | 6 | 3.5395e+06 | [3.27816e+06, 3.81372e+06] | ok |
| 8 | fp32 | pool-m-p8 | contrasts | bo_ns | 6 | 3.35195e+06 | [3.02611e+06, 3.66297e+06] | ok |
| 8 | fp32 | pool-m-p8 | contrasts | d_ns | 6 | -269.333 | [-35433.7, 32786.8] | ok |
| 8 | fp32 | pool-m-p8 | contrasts | d_minus_d1_ns | 6 | 187543 | [33178.2, 357563] | ok |
| 8 | fp32 | pool-m-p8 | complete_fit_metrics | residual_ns | 6 | -6547.55 | [-45418.9, 31815] | ok |
| 8 | fp32 | pool-m-p8 | complete_fit_metrics | residual_fraction | 6 | -0.00677202 | [-0.0439244, 0.0295703] | ok |
| 8 | fp32 | pool-m-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 4.3429 | [4.1956, 4.54108] | ok |
| 8 | fp32 | pool-m-p8 | complete_fit_metrics | operator_speedup | 6 | 4.17816 | [3.91881, 4.39154] | gain |
| 8 | fp32 | pool-m-p8 | transfer_cohort | compute_speedup | 6 | 4.35973 | [4.21223, 4.55151] | gain |
| 8 | fp32 | pool-m-p8 | transfer_cohort | bc_ns | 6 | 3.5395e+06 | [3.27816e+06, 3.81372e+06] | ok |
| 8 | fp32 | pool-m-p8 | transfer_cohort | bo_ns | 6 | 3.35195e+06 | [3.02611e+06, 3.66297e+06] | ok |
| 8 | fp32 | pool-n-p4 | contrasts | compute_speedup | 6 | 2.06753 | [1.96139, 2.1606] | gain |
| 8 | fp32 | pool-n-p4 | contrasts | operator_speedup | 6 | 1.97865 | [1.93309, 2.02836] | gain |
| 8 | fp32 | pool-n-p4 | contrasts | bc_ns | 6 | 2.37136e+06 | [2.13943e+06, 2.59268e+06] | ok |
| 8 | fp32 | pool-n-p4 | contrasts | bo_ns | 6 | 2.17936e+06 | [1.98398e+06, 2.37352e+06] | ok |
| 8 | fp32 | pool-n-p4 | contrasts | d_ns | 6 | 4186.25 | [-67916.4, 76288.9] | ok |
| 8 | fp32 | pool-n-p4 | contrasts | d_minus_d1_ns | 6 | 191999 | [-159, 379630] | ok |
| 8 | fp32 | pool-n-p4 | complete_fit_metrics | residual_ns | 6 | -2091.97 | [-67916.4, 63732.5] | ok |
| 8 | fp32 | pool-n-p4 | complete_fit_metrics | residual_fraction | 6 | -0.00242132 | [-0.031682, 0.0268394] | ok |
| 8 | fp32 | pool-n-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 2.06486 | [1.96139, 2.15857] | ok |
| 8 | fp32 | pool-n-p4 | complete_fit_metrics | operator_speedup | 6 | 1.97865 | [1.93309, 2.02836] | gain |
| 8 | fp32 | pool-n-p4 | transfer_cohort | compute_speedup | 6 | 2.06753 | [1.96139, 2.1606] | gain |
| 8 | fp32 | pool-n-p4 | transfer_cohort | bc_ns | 6 | 2.37136e+06 | [2.13943e+06, 2.59268e+06] | ok |
| 8 | fp32 | pool-n-p4 | transfer_cohort | bo_ns | 6 | 2.17936e+06 | [1.98398e+06, 2.37352e+06] | ok |
| 8 | fp32 | pool-n-p8 | contrasts | compute_speedup | 6 | 3.02663 | [2.91862, 3.12438] | gain |
| 8 | fp32 | pool-n-p8 | contrasts | operator_speedup | 6 | 2.86646 | [2.76628, 2.98448] | gain |
| 8 | fp32 | pool-n-p8 | contrasts | bc_ns | 6 | 3.07652e+06 | [2.83764e+06, 3.3362e+06] | ok |
| 8 | fp32 | pool-n-p8 | contrasts | bo_ns | 6 | 2.86489e+06 | [2.63456e+06, 3.08399e+06] | ok |
| 8 | fp32 | pool-n-p8 | contrasts | d_ns | 6 | 23812 | [-42808.2, 119367] | ok |
| 8 | fp32 | pool-n-p8 | contrasts | d_minus_d1_ns | 6 | 211625 | [34882.2, 380225] | ok |
| 8 | fp32 | pool-n-p8 | complete_fit_metrics | residual_ns | 6 | 17533.8 | [-42808.2, 100532] | ok |
| 8 | fp32 | pool-n-p8 | complete_fit_metrics | residual_fraction | 6 | 0.00606197 | [-0.0294365, 0.0509372] | ok |
| 8 | fp32 | pool-n-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 3.01902 | [2.91721, 3.1114] | ok |
| 8 | fp32 | pool-n-p8 | complete_fit_metrics | operator_speedup | 6 | 2.86646 | [2.76628, 2.98448] | gain |
| 8 | fp32 | pool-n-p8 | transfer_cohort | compute_speedup | 6 | 3.02663 | [2.91862, 3.12438] | gain |
| 8 | fp32 | pool-n-p8 | transfer_cohort | bc_ns | 6 | 3.07652e+06 | [2.83764e+06, 3.3362e+06] | ok |
| 8 | fp32 | pool-n-p8 | transfer_cohort | bo_ns | 6 | 2.86489e+06 | [2.63456e+06, 3.08399e+06] | ok |
| 8 | w8a8 | all | fit | a_hat_ns | 6 | 124078 | [106489, 147607] | ok |
| 8 | w8a8 | all | fit | a_plus_ns | 6 | 124078 | [106489, 147607] | ok |
| 8 | w8a8 | all | fit | fixed_fraction | 6 | 0.0444648 | [0.0385207, 0.0523589] | ok |
| 8 | w8a8 | direct-none-p1 | contrasts | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | w8a8 | direct-none-p1 | contrasts | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | w8a8 | direct-none-p1 | contrasts | bc_ns | 6 | 0 | [0, 0] | ok |
| 8 | w8a8 | direct-none-p1 | contrasts | bo_ns | 6 | 0 | [0, 0] | ok |
| 8 | w8a8 | direct-none-p1 | contrasts | d_ns | 6 | 132703 | [96082.9, 177298] | ok |
| 8 | w8a8 | direct-none-p1 | contrasts | d_minus_d1_ns | 6 | 0 | [0, 0] | ok |
| 8 | w8a8 | direct-none-p1 | complete_fit_metrics | residual_ns | 6 | 8625.2 | [-15172.6, 32563.8] | ok |
| 8 | w8a8 | direct-none-p1 | complete_fit_metrics | residual_fraction | 6 | 0.00295391 | [-0.00548298, 0.0112414] | ok |
| 8 | w8a8 | direct-none-p1 | complete_fit_metrics | predicted_operator_speedup | 6 | 1 | [1, 1] | ok |
| 8 | w8a8 | direct-none-p1 | complete_fit_metrics | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | w8a8 | direct-none-p1 | transfer_cohort | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 8 | w8a8 | direct-none-p1 | transfer_cohort | bc_ns | 6 | 0 | [0, 0] | ok |
| 8 | w8a8 | direct-none-p1 | transfer_cohort | bo_ns | 6 | 0 | [0, 0] | ok |
| 8 | w8a8 | pool-m-p4 | contrasts | compute_speedup | 6 | 2.93628 | [2.90586, 2.97279] | gain |
| 8 | w8a8 | pool-m-p4 | contrasts | operator_speedup | 6 | 2.64343 | [2.55587, 2.73398] | gain |
| 8 | w8a8 | pool-m-p4 | contrasts | bc_ns | 6 | 1.75424e+06 | [1.74615e+06, 1.76199e+06] | ok |
| 8 | w8a8 | pool-m-p4 | contrasts | bo_ns | 6 | 1.73513e+06 | [1.70452e+06, 1.76607e+06] | ok |
| 8 | w8a8 | pool-m-p4 | contrasts | d_ns | 6 | 151814 | [116455, 198898] | ok |
| 8 | w8a8 | pool-m-p4 | contrasts | d_minus_d1_ns | 6 | 19110.5 | [-9768.25, 50412.3] | ok |
| 8 | w8a8 | pool-m-p4 | complete_fit_metrics | residual_ns | 6 | 27735.7 | [1436.38, 54615.8] | ok |
| 8 | w8a8 | pool-m-p4 | complete_fit_metrics | residual_fraction | 6 | 0.0248037 | [0.000790351, 0.0480609] | ok |
| 8 | w8a8 | pool-m-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 2.70376 | [2.66416, 2.74692] | ok |
| 8 | w8a8 | pool-m-p4 | complete_fit_metrics | operator_speedup | 6 | 2.64343 | [2.55587, 2.73398] | gain |
| 8 | w8a8 | pool-m-p4 | transfer_cohort | compute_speedup | 6 | 2.93628 | [2.90586, 2.97279] | gain |
| 8 | w8a8 | pool-m-p4 | transfer_cohort | bc_ns | 6 | 1.75424e+06 | [1.74615e+06, 1.76199e+06] | ok |
| 8 | w8a8 | pool-m-p4 | transfer_cohort | bo_ns | 6 | 1.73513e+06 | [1.70452e+06, 1.76607e+06] | ok |
| 8 | w8a8 | pool-m-p8 | contrasts | compute_speedup | 6 | 3.02144 | [2.94987, 3.0986] | gain |
| 8 | w8a8 | pool-m-p8 | contrasts | operator_speedup | 6 | 2.87078 | [2.78927, 2.96428] | gain |
| 8 | w8a8 | pool-m-p8 | contrasts | bc_ns | 6 | 1.7796e+06 | [1.75402e+06, 1.80562e+06] | ok |
| 8 | w8a8 | pool-m-p8 | contrasts | bo_ns | 6 | 1.81985e+06 | [1.78054e+06, 1.87409e+06] | ok |
| 8 | w8a8 | pool-m-p8 | contrasts | d_ns | 6 | 92452.3 | [61066, 124228] | ok |
| 8 | w8a8 | pool-m-p8 | contrasts | d_minus_d1_ns | 6 | -40251 | [-91462.5, 12193.6] | ok |
| 8 | w8a8 | pool-m-p8 | complete_fit_metrics | residual_ns | 6 | -31625.8 | [-64391.6, 4285.37] | ok |
| 8 | w8a8 | pool-m-p8 | complete_fit_metrics | residual_fraction | 6 | -0.0335919 | [-0.0680442, 0.00349801] | ok |
| 8 | w8a8 | pool-m-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 2.77181 | [2.71746, 2.83351] | ok |
| 8 | w8a8 | pool-m-p8 | complete_fit_metrics | operator_speedup | 6 | 2.87078 | [2.78927, 2.96428] | gain |
| 8 | w8a8 | pool-m-p8 | transfer_cohort | compute_speedup | 6 | 3.02144 | [2.94987, 3.0986] | gain |
| 8 | w8a8 | pool-m-p8 | transfer_cohort | bc_ns | 6 | 1.7796e+06 | [1.75402e+06, 1.80562e+06] | ok |
| 8 | w8a8 | pool-m-p8 | transfer_cohort | bo_ns | 6 | 1.81985e+06 | [1.78054e+06, 1.87409e+06] | ok |
| 8 | w8a8 | pool-n-p4 | contrasts | compute_speedup | 6 | 1.88916 | [1.58594, 2.09262] | gain |
| 8 | w8a8 | pool-n-p4 | contrasts | operator_speedup | 6 | 1.83839 | [1.55307, 2.02696] | gain |
| 8 | w8a8 | pool-n-p4 | contrasts | bc_ns | 6 | 1.22261e+06 | [929165, 1.38784e+06] | ok |
| 8 | w8a8 | pool-n-p4 | contrasts | bo_ns | 6 | 1.24649e+06 | [942206, 1.42351e+06] | ok |
| 8 | w8a8 | pool-n-p4 | contrasts | d_ns | 6 | 108822 | [91926.4, 126773] | ok |
| 8 | w8a8 | pool-n-p4 | contrasts | d_minus_d1_ns | 6 | -23881.8 | [-60107.5, 15408.6] | ok |
| 8 | w8a8 | pool-n-p4 | complete_fit_metrics | residual_ns | 6 | -15256.5 | [-33227.3, 2540.95] | ok |
| 8 | w8a8 | pool-n-p4 | complete_fit_metrics | residual_fraction | 6 | -0.0103557 | [-0.0231128, 0.00239802] | ok |
| 8 | w8a8 | pool-n-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 1.81432 | [1.54102, 1.99852] | ok |
| 8 | w8a8 | pool-n-p4 | complete_fit_metrics | operator_speedup | 6 | 1.83839 | [1.55307, 2.02696] | gain |
| 8 | w8a8 | pool-n-p4 | transfer_cohort | compute_speedup | 6 | 1.88916 | [1.58594, 2.09262] | gain |
| 8 | w8a8 | pool-n-p4 | transfer_cohort | bc_ns | 6 | 1.22261e+06 | [929165, 1.38784e+06] | ok |
| 8 | w8a8 | pool-n-p4 | transfer_cohort | bo_ns | 6 | 1.24649e+06 | [942206, 1.42351e+06] | ok |
| 8 | w8a8 | pool-n-p8 | contrasts | compute_speedup | 6 | 2.22281 | [1.91646, 2.41644] | gain |
| 8 | w8a8 | pool-n-p8 | contrasts | operator_speedup | 6 | 2.09364 | [1.82842, 2.26803] | gain |
| 8 | w8a8 | pool-n-p8 | contrasts | bc_ns | 6 | 1.44597e+06 | [1.24029e+06, 1.56488e+06] | ok |
| 8 | w8a8 | pool-n-p8 | contrasts | bo_ns | 6 | 1.44407e+06 | [1.22773e+06, 1.58031e+06] | ok |
| 8 | w8a8 | pool-n-p8 | contrasts | d_ns | 6 | 134600 | [106139, 166940] | ok |
| 8 | w8a8 | pool-n-p8 | contrasts | d_minus_d1_ns | 6 | 1896.25 | [-33251.7, 30583.9] | ok |
| 8 | w8a8 | pool-n-p8 | complete_fit_metrics | residual_ns | 6 | 10521.4 | [-14464.4, 37169.5] | ok |
| 8 | w8a8 | pool-n-p8 | complete_fit_metrics | residual_fraction | 6 | 0.00789595 | [-0.0117707, 0.0287658] | ok |
| 8 | w8a8 | pool-n-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 2.10465 | [1.84077, 2.26844] | ok |
| 8 | w8a8 | pool-n-p8 | complete_fit_metrics | operator_speedup | 6 | 2.09364 | [1.82842, 2.26803] | gain |
| 8 | w8a8 | pool-n-p8 | transfer_cohort | compute_speedup | 6 | 2.22281 | [1.91646, 2.41644] | gain |
| 8 | w8a8 | pool-n-p8 | transfer_cohort | bc_ns | 6 | 1.44597e+06 | [1.24029e+06, 1.56488e+06] | ok |
| 8 | w8a8 | pool-n-p8 | transfer_cohort | bo_ns | 6 | 1.44407e+06 | [1.22773e+06, 1.58031e+06] | ok |
| 8 | fp32/w8a8 | direct-none-p1 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.56851 | [1.44823, 1.68882] | gain |
| 8 | fp32/w8a8 | direct-none-p1 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.71916 | [1.61671, 1.84397] | gain |
| 8 | fp32/w8a8 | pool-m-p4 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.32922 | [1.26059, 1.40003] | gain |
| 8 | fp32/w8a8 | pool-m-p4 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.5197 | [1.42306, 1.64037] | gain |
| 8 | fp32/w8a8 | pool-m-p8 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.07771 | [1.01018, 1.16446] | unresolved |
| 8 | fp32/w8a8 | pool-m-p8 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.19144 | [1.12958, 1.28998] | gain |
| 8 | fp32/w8a8 | pool-n-p4 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.45733 | [1.22248, 1.67705] | gain |
| 8 | fp32/w8a8 | pool-n-p4 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.57084 | [1.31473, 1.80612] | gain |
| 8 | fp32/w8a8 | pool-n-p8 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.14563 | [0.969632, 1.33319] | unresolved |
| 8 | fp32/w8a8 | pool-n-p8 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.26258 | [1.09073, 1.41331] | gain |
| 128 | fp32 | all | fit | a_hat_ns | 6 | 89294.4 | [-34167.1, 202506] | ok |
| 128 | fp32 | all | fit | a_plus_ns | 6 | 124177 | [41933.1, 206420] | ok |
| 128 | fp32 | all | fit | fixed_fraction | 6 | 0.00185494 | [0.000595993, 0.00311389] | ok |
| 128 | fp32 | direct-none-p1 | contrasts | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | fp32 | direct-none-p1 | contrasts | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | fp32 | direct-none-p1 | contrasts | bc_ns | 6 | 0 | [0, 0] | ok |
| 128 | fp32 | direct-none-p1 | contrasts | bo_ns | 6 | 0 | [0, 0] | ok |
| 128 | fp32 | direct-none-p1 | contrasts | d_ns | 6 | 276211 | [-413291, 965712] | ok |
| 128 | fp32 | direct-none-p1 | contrasts | d_minus_d1_ns | 6 | 0 | [0, 0] | ok |
| 128 | fp32 | direct-none-p1 | complete_fit_metrics | residual_ns | 6 | 152034 | [-467813, 782012] | ok |
| 128 | fp32 | direct-none-p1 | complete_fit_metrics | residual_fraction | 6 | 0.00227716 | [-0.00681158, 0.011585] | ok |
| 128 | fp32 | direct-none-p1 | complete_fit_metrics | predicted_operator_speedup | 6 | 1 | [1, 1] | ok |
| 128 | fp32 | direct-none-p1 | complete_fit_metrics | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | fp32 | direct-none-p1 | transfer_cohort | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | fp32 | direct-none-p1 | transfer_cohort | bc_ns | 6 | 0 | [0, 0] | ok |
| 128 | fp32 | direct-none-p1 | transfer_cohort | bo_ns | 6 | 0 | [0, 0] | ok |
| 128 | fp32 | pool-m-p4 | contrasts | compute_speedup | 6 | 3.81366 | [3.69681, 3.93111] | gain |
| 128 | fp32 | pool-m-p4 | contrasts | operator_speedup | 6 | 3.85428 | [3.76285, 3.94167] | gain |
| 128 | fp32 | pool-m-p4 | contrasts | bc_ns | 6 | 5.0025e+07 | [4.69437e+07, 5.32517e+07] | ok |
| 128 | fp32 | pool-m-p4 | contrasts | bo_ns | 6 | 5.04238e+07 | [4.74272e+07, 5.3665e+07] | ok |
| 128 | fp32 | pool-m-p4 | contrasts | d_ns | 6 | -122587 | [-225196, -16204.2] | ok |
| 128 | fp32 | pool-m-p4 | contrasts | d_minus_d1_ns | 6 | -398798 | [-1.14228e+06, 298844] | ok |
| 128 | fp32 | pool-m-p4 | complete_fit_metrics | residual_ns | 6 | -246764 | [-376549, -125801] | ok |
| 128 | fp32 | pool-m-p4 | complete_fit_metrics | residual_fraction | 6 | -0.0135102 | [-0.0208942, -0.00726396] | ok |
| 128 | fp32 | pool-m-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 3.79411 | [3.67322, 3.91612] | ok |
| 128 | fp32 | pool-m-p4 | complete_fit_metrics | operator_speedup | 6 | 3.85428 | [3.76285, 3.94167] | gain |
| 128 | fp32 | pool-m-p4 | transfer_cohort | compute_speedup | 6 | 3.81366 | [3.69681, 3.93111] | gain |
| 128 | fp32 | pool-m-p4 | transfer_cohort | bc_ns | 6 | 5.0025e+07 | [4.69437e+07, 5.32517e+07] | ok |
| 128 | fp32 | pool-m-p4 | transfer_cohort | bo_ns | 6 | 5.04238e+07 | [4.74272e+07, 5.3665e+07] | ok |
| 128 | fp32 | pool-m-p8 | contrasts | compute_speedup | 6 | 7.18762 | [6.97438, 7.41245] | gain |
| 128 | fp32 | pool-m-p8 | contrasts | operator_speedup | 6 | 7.14503 | [6.88877, 7.40859] | gain |
| 128 | fp32 | pool-m-p8 | contrasts | bc_ns | 6 | 5.8393e+07 | [5.475e+07, 6.24843e+07] | ok |
| 128 | fp32 | pool-m-p8 | contrasts | bo_ns | 6 | 5.85503e+07 | [5.5284e+07, 6.24965e+07] | ok |
| 128 | fp32 | pool-m-p8 | contrasts | d_ns | 6 | 118919 | [-157805, 497102] | ok |
| 128 | fp32 | pool-m-p8 | contrasts | d_minus_d1_ns | 6 | -157291 | [-1.08985e+06, 835936] | ok |
| 128 | fp32 | pool-m-p8 | complete_fit_metrics | residual_ns | 6 | -5257.38 | [-352109, 430936] | ok |
| 128 | fp32 | pool-m-p8 | complete_fit_metrics | residual_fraction | 6 | -0.00407646 | [-0.0389512, 0.0381951] | ok |
| 128 | fp32 | pool-m-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 7.10814 | [6.85214, 7.3757] | ok |
| 128 | fp32 | pool-m-p8 | complete_fit_metrics | operator_speedup | 6 | 7.14503 | [6.88877, 7.40859] | gain |
| 128 | fp32 | pool-m-p8 | transfer_cohort | compute_speedup | 6 | 7.18762 | [6.97438, 7.41245] | gain |
| 128 | fp32 | pool-m-p8 | transfer_cohort | bc_ns | 6 | 5.8393e+07 | [5.475e+07, 6.24843e+07] | ok |
| 128 | fp32 | pool-m-p8 | transfer_cohort | bo_ns | 6 | 5.85503e+07 | [5.5284e+07, 6.24965e+07] | ok |
| 128 | fp32 | pool-n-p4 | contrasts | compute_speedup | 6 | 2.39338 | [2.25037, 2.57524] | gain |
| 128 | fp32 | pool-n-p4 | contrasts | operator_speedup | 6 | 2.39806 | [2.26149, 2.55887] | gain |
| 128 | fp32 | pool-n-p4 | contrasts | bc_ns | 6 | 3.92327e+07 | [3.77316e+07, 4.071e+07] | ok |
| 128 | fp32 | pool-n-p4 | contrasts | bo_ns | 6 | 3.94782e+07 | [3.80526e+07, 4.08598e+07] | ok |
| 128 | fp32 | pool-n-p4 | contrasts | d_ns | 6 | 30714.2 | [-251186, 237551] | ok |
| 128 | fp32 | pool-n-p4 | contrasts | d_minus_d1_ns | 6 | -245496 | [-859528, 343842] | ok |
| 128 | fp32 | pool-n-p4 | complete_fit_metrics | residual_ns | 6 | -93462.4 | [-321051, 108153] | ok |
| 128 | fp32 | pool-n-p4 | complete_fit_metrics | residual_fraction | 6 | -0.00223362 | [-0.0100263, 0.00518899] | ok |
| 128 | fp32 | pool-n-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 2.38721 | [2.24564, 2.56972] | ok |
| 128 | fp32 | pool-n-p4 | complete_fit_metrics | operator_speedup | 6 | 2.39806 | [2.26149, 2.55887] | gain |
| 128 | fp32 | pool-n-p4 | transfer_cohort | compute_speedup | 6 | 2.39338 | [2.25037, 2.57524] | gain |
| 128 | fp32 | pool-n-p4 | transfer_cohort | bc_ns | 6 | 3.92327e+07 | [3.77316e+07, 4.071e+07] | ok |
| 128 | fp32 | pool-n-p4 | transfer_cohort | bo_ns | 6 | 3.94782e+07 | [3.80526e+07, 4.08598e+07] | ok |
| 128 | fp32 | pool-n-p8 | contrasts | compute_speedup | 6 | 4.29946 | [4.0872, 4.54729] | gain |
| 128 | fp32 | pool-n-p8 | contrasts | operator_speedup | 6 | 4.27965 | [4.05734, 4.5224] | gain |
| 128 | fp32 | pool-n-p8 | contrasts | bc_ns | 6 | 5.19539e+07 | [4.93387e+07, 5.48664e+07] | ok |
| 128 | fp32 | pool-n-p8 | contrasts | bo_ns | 6 | 5.20869e+07 | [4.96289e+07, 5.48122e+07] | ok |
| 128 | fp32 | pool-n-p8 | contrasts | d_ns | 6 | 143215 | [-56378.8, 360497] | ok |
| 128 | fp32 | pool-n-p8 | contrasts | d_minus_d1_ns | 6 | -132995 | [-929386, 539328] | ok |
| 128 | fp32 | pool-n-p8 | complete_fit_metrics | residual_ns | 6 | 19038.8 | [-181999, 218771] | ok |
| 128 | fp32 | pool-n-p8 | complete_fit_metrics | residual_fraction | 6 | 0.000785921 | [-0.012864, 0.0137402] | ok |
| 128 | fp32 | pool-n-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 4.27358 | [4.06555, 4.52741] | ok |
| 128 | fp32 | pool-n-p8 | complete_fit_metrics | operator_speedup | 6 | 4.27965 | [4.05734, 4.5224] | gain |
| 128 | fp32 | pool-n-p8 | transfer_cohort | compute_speedup | 6 | 4.29946 | [4.0872, 4.54729] | gain |
| 128 | fp32 | pool-n-p8 | transfer_cohort | bc_ns | 6 | 5.19539e+07 | [4.93387e+07, 5.48664e+07] | ok |
| 128 | fp32 | pool-n-p8 | transfer_cohort | bo_ns | 6 | 5.20869e+07 | [4.96289e+07, 5.48122e+07] | ok |
| 128 | w8a8 | all | fit | a_hat_ns | 6 | 2.57816e+06 | [2.02406e+06, 3.50713e+06] | ok |
| 128 | w8a8 | all | fit | a_plus_ns | 6 | 2.57816e+06 | [2.02406e+06, 3.50713e+06] | ok |
| 128 | w8a8 | all | fit | fixed_fraction | 6 | 0.0569287 | [0.0454866, 0.0758334] | ok |
| 128 | w8a8 | direct-none-p1 | contrasts | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | w8a8 | direct-none-p1 | contrasts | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | w8a8 | direct-none-p1 | contrasts | bc_ns | 6 | 0 | [0, 0] | ok |
| 128 | w8a8 | direct-none-p1 | contrasts | bo_ns | 6 | 0 | [0, 0] | ok |
| 128 | w8a8 | direct-none-p1 | contrasts | d_ns | 6 | 2.00333e+06 | [1.81922e+06, 2.23342e+06] | ok |
| 128 | w8a8 | direct-none-p1 | contrasts | d_minus_d1_ns | 6 | 0 | [0, 0] | ok |
| 128 | w8a8 | direct-none-p1 | complete_fit_metrics | residual_ns | 6 | -574833 | [-1.52106e+06, 32069.7] | ok |
| 128 | w8a8 | direct-none-p1 | complete_fit_metrics | residual_fraction | 6 | -0.0130029 | [-0.0343814, 0.000718237] | ok |
| 128 | w8a8 | direct-none-p1 | complete_fit_metrics | predicted_operator_speedup | 6 | 1 | [1, 1] | ok |
| 128 | w8a8 | direct-none-p1 | complete_fit_metrics | operator_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | w8a8 | direct-none-p1 | transfer_cohort | compute_speedup | 6 | 1 | [1, 1] | equivalent |
| 128 | w8a8 | direct-none-p1 | transfer_cohort | bc_ns | 6 | 0 | [0, 0] | ok |
| 128 | w8a8 | direct-none-p1 | transfer_cohort | bo_ns | 6 | 0 | [0, 0] | ok |
| 128 | w8a8 | pool-m-p4 | contrasts | compute_speedup | 6 | 3.85616 | [3.8342, 3.87526] | gain |
| 128 | w8a8 | pool-m-p4 | contrasts | operator_speedup | 6 | 3.42509 | [3.40733, 3.44513] | gain |
| 128 | w8a8 | pool-m-p4 | contrasts | bc_ns | 6 | 3.13742e+07 | [3.12198e+07, 3.15263e+07] | ok |
| 128 | w8a8 | pool-m-p4 | contrasts | bo_ns | 6 | 3.14101e+07 | [3.12614e+07, 3.15535e+07] | ok |
| 128 | w8a8 | pool-m-p4 | contrasts | d_ns | 6 | 1.96739e+06 | [1.86533e+06, 2.05723e+06] | ok |
| 128 | w8a8 | pool-m-p4 | contrasts | d_minus_d1_ns | 6 | -35938.7 | [-207740, 135687] | ok |
| 128 | w8a8 | pool-m-p4 | complete_fit_metrics | residual_ns | 6 | -610772 | [-1.52929e+06, -57137.3] | ok |
| 128 | w8a8 | pool-m-p4 | complete_fit_metrics | residual_fraction | 6 | -0.0471128 | [-0.117941, -0.00440843] | ok |
| 128 | w8a8 | pool-m-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 3.32125 | [3.17501, 3.42068] | ok |
| 128 | w8a8 | pool-m-p4 | complete_fit_metrics | operator_speedup | 6 | 3.42509 | [3.40733, 3.44513] | gain |
| 128 | w8a8 | pool-m-p4 | transfer_cohort | compute_speedup | 6 | 3.85616 | [3.8342, 3.87526] | gain |
| 128 | w8a8 | pool-m-p4 | transfer_cohort | bc_ns | 6 | 3.13742e+07 | [3.12198e+07, 3.15263e+07] | ok |
| 128 | w8a8 | pool-m-p4 | transfer_cohort | bo_ns | 6 | 3.14101e+07 | [3.12614e+07, 3.15535e+07] | ok |
| 128 | w8a8 | pool-m-p8 | contrasts | compute_speedup | 6 | 6.96435 | [6.57605, 7.19747] | gain |
| 128 | w8a8 | pool-m-p8 | contrasts | operator_speedup | 6 | 5.58215 | [5.5433, 5.62236] | gain |
| 128 | w8a8 | pool-m-p8 | contrasts | bc_ns | 6 | 3.62635e+07 | [3.59484e+07, 3.65288e+07] | ok |
| 128 | w8a8 | pool-m-p8 | contrasts | bo_ns | 6 | 3.64149e+07 | [3.6284e+07, 3.65387e+07] | ok |
| 128 | w8a8 | pool-m-p8 | contrasts | d_ns | 6 | 1.85188e+06 | [1.48912e+06, 2.06756e+06] | ok |
| 128 | w8a8 | pool-m-p8 | contrasts | d_minus_d1_ns | 6 | -151452 | [-504683, 154297] | ok |
| 128 | w8a8 | pool-m-p8 | complete_fit_metrics | residual_ns | 6 | -726285 | [-1.67671e+06, -86519.9] | ok |
| 128 | w8a8 | pool-m-p8 | complete_fit_metrics | residual_fraction | 6 | -0.092219 | [-0.2139, -0.010798] | ok |
| 128 | w8a8 | pool-m-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 5.21109 | [4.82044, 5.53205] | ok |
| 128 | w8a8 | pool-m-p8 | complete_fit_metrics | operator_speedup | 6 | 5.58215 | [5.5433, 5.62236] | gain |
| 128 | w8a8 | pool-m-p8 | transfer_cohort | compute_speedup | 6 | 6.96435 | [6.57605, 7.19747] | gain |
| 128 | w8a8 | pool-m-p8 | transfer_cohort | bc_ns | 6 | 3.62635e+07 | [3.59484e+07, 3.65288e+07] | ok |
| 128 | w8a8 | pool-m-p8 | transfer_cohort | bo_ns | 6 | 3.64149e+07 | [3.6284e+07, 3.65387e+07] | ok |
| 128 | w8a8 | pool-n-p4 | contrasts | compute_speedup | 6 | 2.53237 | [2.3684, 2.6463] | gain |
| 128 | w8a8 | pool-n-p4 | contrasts | operator_speedup | 6 | 2.16476 | [1.73755, 2.46405] | gain |
| 128 | w8a8 | pool-n-p4 | contrasts | bc_ns | 6 | 2.55838e+07 | [2.43265e+07, 2.64016e+07] | ok |
| 128 | w8a8 | pool-n-p4 | contrasts | bo_ns | 6 | 2.31848e+07 | [1.75375e+07, 2.64257e+07] | ok |
| 128 | w8a8 | pool-n-p4 | contrasts | d_ns | 6 | 4.40228e+06 | [1.81782e+06, 8.78445e+06] | ok |
| 128 | w8a8 | pool-n-p4 | contrasts | d_minus_d1_ns | 6 | 2.39895e+06 | [-223388, 6.81435e+06] | ok |
| 128 | w8a8 | pool-n-p4 | complete_fit_metrics | residual_ns | 6 | 1.82412e+06 | [-265345, 5.32007e+06] | ok |
| 128 | w8a8 | pool-n-p4 | complete_fit_metrics | residual_fraction | 6 | 0.0538877 | [-0.0147466, 0.155607] | ok |
| 128 | w8a8 | pool-n-p4 | complete_fit_metrics | predicted_operator_speedup | 6 | 2.33635 | [2.15572, 2.45799] | ok |
| 128 | w8a8 | pool-n-p4 | complete_fit_metrics | operator_speedup | 6 | 2.16476 | [1.73755, 2.46405] | gain |
| 128 | w8a8 | pool-n-p4 | transfer_cohort | compute_speedup | 6 | 2.53237 | [2.3684, 2.6463] | gain |
| 128 | w8a8 | pool-n-p4 | transfer_cohort | bc_ns | 6 | 2.55838e+07 | [2.43265e+07, 2.64016e+07] | ok |
| 128 | w8a8 | pool-n-p4 | transfer_cohort | bo_ns | 6 | 2.31848e+07 | [1.75375e+07, 2.64257e+07] | ok |
| 128 | w8a8 | pool-n-p8 | contrasts | compute_speedup | 6 | 4.13439 | [3.99805, 4.27539] | gain |
| 128 | w8a8 | pool-n-p8 | contrasts | operator_speedup | 6 | 3.43907 | [3.28537, 3.59804] | gain |
| 128 | w8a8 | pool-n-p8 | contrasts | bc_ns | 6 | 3.21046e+07 | [3.17416e+07, 3.24971e+07] | ok |
| 128 | w8a8 | pool-n-p8 | contrasts | bo_ns | 6 | 3.1442e+07 | [3.08137e+07, 3.20577e+07] | ok |
| 128 | w8a8 | pool-n-p8 | contrasts | d_ns | 6 | 2.66594e+06 | [2.33421e+06, 2.98568e+06] | ok |
| 128 | w8a8 | pool-n-p8 | contrasts | d_minus_d1_ns | 6 | 662607 | [225080, 1.08541e+06] | ok |
| 128 | w8a8 | pool-n-p8 | complete_fit_metrics | residual_ns | 6 | 87774 | [-677982, 692673] | ok |
| 128 | w8a8 | pool-n-p8 | complete_fit_metrics | residual_fraction | 6 | 0.00794284 | [-0.0475594, 0.0524114] | ok |
| 128 | w8a8 | pool-n-p8 | complete_fit_metrics | predicted_operator_speedup | 6 | 3.51773 | [3.29404, 3.7043] | ok |
| 128 | w8a8 | pool-n-p8 | complete_fit_metrics | operator_speedup | 6 | 3.43907 | [3.28537, 3.59804] | gain |
| 128 | w8a8 | pool-n-p8 | transfer_cohort | compute_speedup | 6 | 4.13439 | [3.99805, 4.27539] | gain |
| 128 | w8a8 | pool-n-p8 | transfer_cohort | bc_ns | 6 | 3.21046e+07 | [3.17416e+07, 3.24971e+07] | ok |
| 128 | w8a8 | pool-n-p8 | transfer_cohort | bo_ns | 6 | 3.1442e+07 | [3.08137e+07, 3.20577e+07] | ok |
| 128 | fp32/w8a8 | direct-none-p1 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.53041 | [1.43872, 1.64089] | gain |
| 128 | fp32/w8a8 | direct-none-p1 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.59607 | [1.50129, 1.7094] | gain |
| 128 | fp32/w8a8 | pool-m-p4 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.35999 | [1.26837, 1.48834] | gain |
| 128 | fp32/w8a8 | pool-m-p4 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.61386 | [1.51037, 1.75904] | gain |
| 128 | fp32/w8a8 | pool-m-p8 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.19565 | [1.08523, 1.31944] | gain |
| 128 | fp32/w8a8 | pool-m-p8 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.54649 | [1.38297, 1.71709] | gain |
| 128 | fp32/w8a8 | pool-n-p4 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.38152 | [1.06826, 1.70125] | gain |
| 128 | fp32/w8a8 | pool-n-p4 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.68875 | [1.46026, 1.93701] | gain |
| 128 | fp32/w8a8 | pool-n-p8 | cross_dtype | operator_fp32_over_w8a8 | 6 | 1.22982 | [1.10445, 1.36787] | gain |
| 128 | fp32/w8a8 | pool-n-p8 | cross_dtype | compute_fp32_over_w8a8_diagnostic | 6 | 1.53479 | [1.39783, 1.68703] | gain |

## Benefit transfer

Estimator: mean BO / mean BC on the same matched cohort.
The compute interval must lie wholly outside the 5% band.

| M | dtype | strategy | n | transfer | status | reason |
|---:|---|---|---:|---:|---|---|
| 1 | fp32 | direct-none-p1 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 1 | fp32 | pool-n-p4 | 6 | 0.406367 | defined | - |
| 1 | fp32 | pool-n-p8 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 1 | w8a8 | direct-none-p1 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 1 | w8a8 | pool-n-p4 | 6 | 0.705781 | defined | - |
| 1 | w8a8 | pool-n-p8 | 6 | 0.90954 | defined | - |
| 8 | fp32 | direct-none-p1 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 8 | fp32 | pool-m-p4 | 6 | 0.93309 | defined | - |
| 8 | fp32 | pool-m-p8 | 6 | 0.947014 | defined | - |
| 8 | fp32 | pool-n-p4 | 6 | 0.919034 | defined | - |
| 8 | fp32 | pool-n-p8 | 6 | 0.931213 | defined | - |
| 8 | w8a8 | direct-none-p1 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 8 | w8a8 | pool-m-p4 | 6 | 0.989106 | defined | - |
| 8 | w8a8 | pool-m-p8 | 6 | 1.02262 | defined | - |
| 8 | w8a8 | pool-n-p4 | 6 | 1.01953 | defined | - |
| 8 | w8a8 | pool-n-p8 | 6 | 0.998689 | defined | - |
| 128 | fp32 | direct-none-p1 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 128 | fp32 | pool-m-p4 | 6 | 1.00797 | defined | - |
| 128 | fp32 | pool-m-p8 | 6 | 1.00269 | defined | - |
| 128 | fp32 | pool-n-p4 | 6 | 1.00626 | defined | - |
| 128 | fp32 | pool-n-p8 | 6 | 1.00256 | defined | - |
| 128 | w8a8 | direct-none-p1 | 6 | - | undefined/unstable | compute_interval_not_outside_band |
| 128 | w8a8 | pool-m-p4 | 6 | 1.00115 | defined | - |
| 128 | w8a8 | pool-m-p8 | 6 | 1.00418 | defined | - |
| 128 | w8a8 | pool-n-p4 | 6 | 0.906232 | defined | - |
| 128 | w8a8 | pool-n-p8 | 6 | 0.979361 | defined | - |

## Detailed evidence

- `summary.json`: collection, missing data, statistics and provenance.
- `metrics.csv`: statistical estimates and intervals.
- `session_points.csv`: all individual session-level points.
- `sensitivity.csv`: day/window groups and leave-one-day-out.
- `transfer.csv`: matched benefit-transfer estimates.

No model validation or causal attribution is implied.
Numerical evidence status: complete_for_observed_sessions


## Numerical evidence

Actual W8A8 operator output versus original-input FP64 reference.
All replayed outputs passed independent correctness checks.
One numerical observation per input session.

Verified sessions: 18
Status: complete_for_observed_sessions
Formal numerical coverage complete: True

| M | Replicate | MAE | RMSE | Max abs | Relative L2 | Cosine |
|---:|---|---:|---:|---:|---:|---:|
| 1 | r1 | 0.0681039 | 0.0849333 | 0.271271 | 0.00564403 | 0.999984 |
| 128 | r1 | 0.067088 | 0.0840921 | 0.380454 | 0.00556544 | 0.999985 |
| 8 | r1 | 0.0662529 | 0.083478 | 0.389091 | 0.00554422 | 0.999985 |
| 1 | r2 | 0.0667464 | 0.0831905 | 0.269052 | 0.00556732 | 0.999985 |
| 128 | r2 | 0.0671845 | 0.0841562 | 0.411163 | 0.00558386 | 0.999984 |
| 8 | r2 | 0.0664121 | 0.0835094 | 0.313815 | 0.00547023 | 0.999985 |
| 1 | r3 | 0.0670515 | 0.0843625 | 0.274098 | 0.00579563 | 0.999983 |
| 128 | r3 | 0.0669469 | 0.0839805 | 0.412988 | 0.00557633 | 0.999984 |
| 8 | r3 | 0.0670435 | 0.0840649 | 0.352001 | 0.00563213 | 0.999984 |
| 1 | r4 | 0.069148 | 0.0864084 | 0.293009 | 0.00566285 | 0.999984 |
| 128 | r4 | 0.0671031 | 0.0840641 | 0.387332 | 0.00556086 | 0.999985 |
| 8 | r4 | 0.0670752 | 0.0840788 | 0.343545 | 0.00555636 | 0.999985 |
| 1 | r5 | 0.0695806 | 0.0875124 | 0.305921 | 0.00565391 | 0.999984 |
| 128 | r5 | 0.0670242 | 0.083963 | 0.392426 | 0.00557314 | 0.999984 |
| 8 | r5 | 0.0670545 | 0.0842193 | 0.387855 | 0.00556167 | 0.999985 |
| 1 | r6 | 0.0662427 | 0.0837855 | 0.307893 | 0.00568373 | 0.999984 |
| 128 | r6 | 0.066953 | 0.0838613 | 0.455851 | 0.00555425 | 0.999985 |
| 8 | r6 | 0.067044 | 0.0838365 | 0.327008 | 0.00557144 | 0.999984 |

## Shape-level descriptive means

| M | Sessions | Mean MAE | Mean RMSE | Mean Max abs | Mean Relative L2 | Mean Cosine |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 6 | 0.0678122 | 0.0850321 | 0.286874 | 0.00566791 | 0.999984 |
| 8 | 6 | 0.0668137 | 0.0838645 | 0.352219 | 0.00555601 | 0.999985 |
| 128 | 6 | 0.0670499 | 0.0840195 | 0.406702 | 0.00556898 | 0.999984 |

Means above summarize session-level metrics.
They are not errors of pooled output tensors.

See summary.json for missing sessions, missing configurations,
and the number of defined observations per metric.

See numerical_tradeoffs.csv for matched latency/error pairs.
Repeated strategy rows are not independent numerical samples.

These synthetic-input errors are not LLM quality evidence.
