# RQ2 Analysis Summary

## E2 Same-Session Lifecycle Contrasts

| Cell | Contrast | Same P | Primary | GM | 95% CI | Class | Missing |
|---|---|---:|---:|---:|---|---|---:|
| q-m1-fp32-n-p2 | T_spawn/T_pool | True | False | 1.3515 | [1.2822, 1.4246] | gain | 0 |
| q-m1-fp32-n-p2 | T_direct/T_pool | False | False | 1.0285 | [0.9355, 1.1237] | unresolved | 0 |
| q-m1-fp32-n-p2 | T_direct/T_spawn | False | False | 0.7610 | [0.6947, 0.8233] | loss | 0 |
| q-m1-fp32-n-p4 | T_spawn/T_pool | True | True | 2.2517 | [2.0681, 2.4748] | gain | 0 |
| q-m1-fp32-n-p4 | T_direct/T_pool | False | True | 1.0576 | [0.9738, 1.1484] | unresolved | 0 |
| q-m1-fp32-n-p4 | T_direct/T_spawn | False | True | 0.4697 | [0.4374, 0.5170] | loss | 0 |
| q-m1-fp32-n-p8 | T_spawn/T_pool | True | False | 3.5409 | [3.4083, 3.6865] | gain | 0 |
| q-m1-fp32-n-p8 | T_direct/T_pool | False | False | 0.9145 | [0.8318, 1.0054] | unresolved | 0 |
| q-m1-fp32-n-p8 | T_direct/T_spawn | False | False | 0.2583 | [0.2412, 0.2789] | loss | 0 |
| q-m1-w8a8-n-p2 | T_spawn/T_pool | True | False | 1.6775 | [1.6166, 1.7441] | gain | 0 |
| q-m1-w8a8-n-p2 | T_direct/T_pool | False | False | 1.1432 | [1.0690, 1.2566] | gain | 0 |
| q-m1-w8a8-n-p2 | T_direct/T_spawn | False | False | 0.6815 | [0.6165, 0.7727] | loss | 0 |
| q-m1-w8a8-n-p4 | T_spawn/T_pool | True | True | 2.4742 | [2.4216, 2.5226] | gain | 0 |
| q-m1-w8a8-n-p4 | T_direct/T_pool | False | True | 0.9106 | [0.8485, 1.0114] | unresolved | 0 |
| q-m1-w8a8-n-p4 | T_direct/T_spawn | False | True | 0.3680 | [0.3465, 0.4038] | loss | 0 |
| q-m1-w8a8-n-p8 | T_spawn/T_pool | True | False | 3.6892 | [3.6293, 3.7480] | gain | 0 |
| q-m1-w8a8-n-p8 | T_direct/T_pool | False | False | 0.6291 | [0.5896, 0.7004] | loss | 0 |
| q-m1-w8a8-n-p8 | T_direct/T_spawn | False | False | 0.1705 | [0.1602, 0.1899] | loss | 0 |
| q-m8-fp32-m-p2 | T_spawn/T_pool | True | False | 1.0938 | [1.0492, 1.1462] | unresolved | 0 |
| q-m8-fp32-m-p2 | T_direct/T_pool | False | False | 1.8834 | [1.8161, 1.9609] | gain | 0 |
| q-m8-fp32-m-p2 | T_direct/T_spawn | False | False | 1.7219 | [1.6486, 1.7991] | gain | 0 |
| q-m8-fp32-m-p4 | T_spawn/T_pool | True | False | 1.3912 | [1.3153, 1.4660] | gain | 0 |
| q-m8-fp32-m-p4 | T_direct/T_pool | False | False | 3.1193 | [2.9675, 3.2775] | gain | 0 |
| q-m8-fp32-m-p4 | T_direct/T_spawn | False | False | 2.2421 | [2.1189, 2.3763] | gain | 0 |
| q-m8-fp32-m-p8 | T_spawn/T_pool | True | False | 2.4730 | [2.3915, 2.5610] | gain | 0 |
| q-m8-fp32-m-p8 | T_direct/T_pool | False | False | 4.1782 | [3.9188, 4.3915] | gain | 0 |
| q-m8-fp32-m-p8 | T_direct/T_spawn | False | False | 1.6895 | [1.6155, 1.7648] | gain | 0 |
| q-m8-fp32-n-p2 | T_spawn/T_pool | True | False | 1.0746 | [1.0261, 1.1341] | unresolved | 0 |
| q-m8-fp32-n-p2 | T_direct/T_pool | False | False | 1.4043 | [1.3668, 1.4444] | gain | 0 |
| q-m8-fp32-n-p2 | T_direct/T_spawn | False | False | 1.3068 | [1.2239, 1.3921] | gain | 0 |
| q-m8-fp32-n-p4 | T_spawn/T_pool | True | False | 1.2814 | [1.2399, 1.3083] | gain | 0 |
| q-m8-fp32-n-p4 | T_direct/T_pool | False | False | 1.9786 | [1.9331, 2.0284] | gain | 0 |
| q-m8-fp32-n-p4 | T_direct/T_spawn | False | False | 1.5441 | [1.5125, 1.5781] | gain | 0 |
| q-m8-fp32-n-p8 | T_spawn/T_pool | True | False | 2.0092 | [1.8674, 2.1101] | gain | 0 |
| q-m8-fp32-n-p8 | T_direct/T_pool | False | False | 2.8665 | [2.7663, 2.9845] | gain | 0 |
| q-m8-fp32-n-p8 | T_direct/T_spawn | False | False | 1.4267 | [1.3538, 1.5054] | gain | 0 |
| q-m8-w8a8-m-p2 | T_spawn/T_pool | True | False | 1.1311 | [1.0831, 1.1673] | gain | 0 |
| q-m8-w8a8-m-p2 | T_direct/T_pool | False | False | 1.7448 | [1.6550, 1.8123] | gain | 0 |
| q-m8-w8a8-m-p2 | T_direct/T_spawn | False | False | 1.5425 | [1.5151, 1.5731] | gain | 0 |
| q-m8-w8a8-m-p4 | T_spawn/T_pool | True | False | 1.6415 | [1.5837, 1.7026] | gain | 0 |
| q-m8-w8a8-m-p4 | T_direct/T_pool | False | False | 2.6434 | [2.5559, 2.7340] | gain | 0 |
| q-m8-w8a8-m-p4 | T_direct/T_spawn | False | False | 1.6103 | [1.5872, 1.6373] | gain | 0 |
| q-m8-w8a8-m-p8 | T_spawn/T_pool | True | False | 2.6127 | [2.5413, 2.6992] | gain | 0 |
| q-m8-w8a8-m-p8 | T_direct/T_pool | False | False | 2.8708 | [2.7893, 2.9643] | gain | 0 |
| q-m8-w8a8-m-p8 | T_direct/T_spawn | False | False | 1.0988 | [1.0692, 1.1313] | gain | 0 |
| q-m8-w8a8-n-p2 | T_spawn/T_pool | True | False | 1.2108 | [1.0885, 1.4171] | gain | 0 |
| q-m8-w8a8-n-p2 | T_direct/T_pool | False | False | 1.5228 | [1.4927, 1.5596] | gain | 0 |
| q-m8-w8a8-n-p2 | T_direct/T_spawn | False | False | 1.2576 | [1.0683, 1.3902] | gain | 0 |
| q-m8-w8a8-n-p4 | T_spawn/T_pool | True | False | 1.4350 | [1.3893, 1.4775] | gain | 0 |
| q-m8-w8a8-n-p4 | T_direct/T_pool | False | False | 1.8384 | [1.5531, 2.0270] | gain | 0 |
| q-m8-w8a8-n-p4 | T_direct/T_spawn | False | False | 1.2811 | [1.1145, 1.3856] | gain | 0 |
| q-m8-w8a8-n-p8 | T_spawn/T_pool | True | False | 2.1464 | [1.9816, 2.2848] | gain | 0 |
| q-m8-w8a8-n-p8 | T_direct/T_pool | False | False | 2.0936 | [1.8284, 2.2680] | gain | 0 |
| q-m8-w8a8-n-p8 | T_direct/T_spawn | False | False | 0.9754 | [0.9153, 1.0313] | unresolved | 0 |
| q-m128-fp32-m-p2 | T_spawn/T_pool | True | False | 0.9988 | [0.9764, 1.0215] | equivalent | 0 |
| q-m128-fp32-m-p2 | T_direct/T_pool | False | False | 1.9436 | [1.9020, 1.9856] | gain | 0 |
| q-m128-fp32-m-p2 | T_direct/T_spawn | False | False | 1.9459 | [1.9261, 1.9664] | gain | 0 |
| q-m128-fp32-m-p4 | T_spawn/T_pool | True | False | 1.0608 | [1.0426, 1.0805] | unresolved | 0 |
| q-m128-fp32-m-p4 | T_direct/T_pool | False | False | 3.8543 | [3.7629, 3.9417] | gain | 0 |
| q-m128-fp32-m-p4 | T_direct/T_spawn | False | False | 3.6335 | [3.5348, 3.7407] | gain | 0 |
| q-m128-fp32-m-p8 | T_spawn/T_pool | True | False | 1.1740 | [1.1407, 1.2058] | gain | 0 |
| q-m128-fp32-m-p8 | T_direct/T_pool | False | False | 7.1450 | [6.8888, 7.4086] | gain | 0 |
| q-m128-fp32-m-p8 | T_direct/T_spawn | False | False | 6.0858 | [6.0188, 6.1775] | gain | 0 |
| q-m128-fp32-n-p2 | T_spawn/T_pool | True | False | 1.0250 | [1.0002, 1.0519] | unresolved | 0 |
| q-m128-fp32-n-p2 | T_direct/T_pool | False | False | 1.5701 | [1.5069, 1.6383] | gain | 0 |
| q-m128-fp32-n-p2 | T_direct/T_spawn | False | False | 1.5318 | [1.4846, 1.5976] | gain | 0 |
| q-m128-fp32-n-p4 | T_spawn/T_pool | True | False | 1.0341 | [1.0152, 1.0646] | unresolved | 0 |
| q-m128-fp32-n-p4 | T_direct/T_pool | False | False | 2.3981 | [2.2615, 2.5589] | gain | 0 |
| q-m128-fp32-n-p4 | T_direct/T_spawn | False | False | 2.3189 | [2.2194, 2.4685] | gain | 0 |
| q-m128-fp32-n-p8 | T_spawn/T_pool | True | False | 1.0927 | [1.0769, 1.1073] | gain | 0 |
| q-m128-fp32-n-p8 | T_direct/T_pool | False | False | 4.2796 | [4.0573, 4.5224] | gain | 0 |
| q-m128-fp32-n-p8 | T_direct/T_spawn | False | False | 3.9166 | [3.7526, 4.1088] | gain | 0 |
| q-m128-w8a8-m-p2 | T_spawn/T_pool | True | False | 1.0216 | [1.0144, 1.0294] | equivalent | 0 |
| q-m128-w8a8-m-p2 | T_direct/T_pool | False | False | 1.9104 | [1.8951, 1.9256] | gain | 0 |
| q-m128-w8a8-m-p2 | T_direct/T_spawn | False | False | 1.8701 | [1.8624, 1.8769] | gain | 0 |
| q-m128-w8a8-m-p4 | T_spawn/T_pool | True | False | 1.0499 | [1.0434, 1.0550] | unresolved | 0 |
| q-m128-w8a8-m-p4 | T_direct/T_pool | False | False | 3.4251 | [3.4073, 3.4451] | gain | 0 |
| q-m128-w8a8-m-p4 | T_direct/T_spawn | False | False | 3.2622 | [3.2465, 3.2780] | gain | 0 |
| q-m128-w8a8-m-p8 | T_spawn/T_pool | True | False | 1.1937 | [1.1781, 1.2101] | gain | 0 |
| q-m128-w8a8-m-p8 | T_direct/T_pool | False | False | 5.5821 | [5.5433, 5.6224] | gain | 0 |
| q-m128-w8a8-m-p8 | T_direct/T_spawn | False | False | 4.6762 | [4.6082, 4.7321] | gain | 0 |
| q-m128-w8a8-n-p2 | T_spawn/T_pool | True | False | 1.0385 | [0.9964, 1.1048] | unresolved | 0 |
| q-m128-w8a8-n-p2 | T_direct/T_pool | False | False | 1.6216 | [1.6003, 1.6454] | gain | 0 |
| q-m128-w8a8-n-p2 | T_direct/T_spawn | False | False | 1.5616 | [1.4634, 1.6233] | gain | 0 |
| q-m128-w8a8-n-p4 | T_spawn/T_pool | True | False | 0.9593 | [0.7478, 1.1616] | unresolved | 0 |
| q-m128-w8a8-n-p4 | T_direct/T_pool | False | False | 2.1648 | [1.7375, 2.4641] | gain | 0 |
| q-m128-w8a8-n-p4 | T_direct/T_spawn | False | False | 2.2567 | [2.0773, 2.3649] | gain | 0 |
| q-m128-w8a8-n-p8 | T_spawn/T_pool | True | False | 1.0641 | [1.0213, 1.1059] | unresolved | 0 |
| q-m128-w8a8-n-p8 | T_direct/T_pool | False | False | 3.4391 | [3.2854, 3.5980] | gain | 0 |
| q-m128-w8a8-n-p8 | T_direct/T_spawn | False | False | 3.2319 | [3.1785, 3.2798] | gain | 0 |

Excluded E2 timed rows: 0

## E2a Finite-Call Amortization Contrasts

Note: Direct1 comparisons (`same_p=False`) mix parallelism and lifecycle costs; no break-even R is extrapolated (C-08).

| dtype | R | Contrast | Same P | GM | 95% CI | Class | Missing |
|---|---:|---|---:|---:|---|---|---:|
| fp32 | 1 | L_spawn/L_pool | True | 0.8169 | [0.7662, 0.8751] | loss | 0 |
| fp32 | 1 | L_direct/L_pool | False | 0.3687 | [0.3358, 0.4071] | loss | 0 |
| fp32 | 16 | L_spawn/L_pool | True | 1.8695 | [1.8165, 1.9197] | gain | 0 |
| fp32 | 16 | L_direct/L_pool | False | 0.9258 | [0.9076, 0.9467] | loss | 0 |
| fp32 | 256 | L_spawn/L_pool | True | 2.1957 | [2.1766, 2.2142] | gain | 0 |
| fp32 | 256 | L_direct/L_pool | False | 1.1293 | [1.1039, 1.1541] | gain | 0 |
| w8a8 | 1 | L_spawn/L_pool | True | 0.9925 | [0.9915, 0.9936] | equivalent | 0 |
| w8a8 | 1 | L_direct/L_pool | False | 0.9544 | [0.9362, 0.9677] | unresolved | 0 |
| w8a8 | 16 | L_spawn/L_pool | True | 1.2552 | [1.2474, 1.2627] | gain | 0 |
| w8a8 | 16 | L_direct/L_pool | False | 0.9544 | [0.9503, 0.9585] | equivalent | 0 |
| w8a8 | 256 | L_spawn/L_pool | True | 2.1788 | [2.1741, 2.1842] | gain | 0 |
| w8a8 | 256 | L_direct/L_pool | False | 0.9233 | [0.9104, 0.9325] | loss | 0 |

### E2a Counterpart Estimate Pairing

| E2a Cell | Paired | Missing Counterpart | Mismatched Identity | Measured Block Medians (ns) |
|---|---:|---:|---:|---|
| q-m1-fp32-direct-none-p1-seq-r1 | 6 | 0 | 0 | 578485.0, 590086.0, 581240.0, 691418.0, 591529.0, 552915.0 |
| q-m1-fp32-direct-none-p1-seq-r16 | 6 | 0 | 0 | 8033485.0, 8470772.0, 8080915.0, 8730374.0, 9559629.0, 8289237.0 |
| q-m1-fp32-direct-none-p1-seq-r256 | 6 | 0 | 0 | 130402655.0, 140358074.0, 138248977.0, 141283375.0, 143850992.0, 127107793.0 |
| q-m1-fp32-pool-n-p4-seq-r1 | 6 | 0 | 0 | 1839019.0, 1538097.0, 1597380.0, 1514599.0, 1535503.0, 1699675.0 |
| q-m1-fp32-pool-n-p4-seq-r16 | 6 | 0 | 0 | 8684284.0, 9341829.0, 9042287.0, 9359318.0, 9828471.0, 8951349.0 |
| q-m1-fp32-pool-n-p4-seq-r256 | 6 | 0 | 0 | 116491812.0, 120330338.0, 126076190.0, 122887735.0, 123829219.0, 117165590.0 |
| q-m1-fp32-spawn-n-p4-seq-r1 | 6 | 0 | 0 | 1320548.0, 1177768.0, 1362968.0, 1279391.0, 1438331.0, 1361133.0 |
| q-m1-fp32-spawn-n-p4-seq-r16 | 6 | 0 | 0 | 16522114.0, 17046457.0, 17750080.0, 17277605.0, 17345974.0, 17213409.0 |
| q-m1-fp32-spawn-n-p4-seq-r256 | 6 | 0 | 0 | 258613605.0, 267718813.0, 273578566.0, 265976785.0, 269655853.0, 259877250.0 |
| q-m1-w8a8-direct-none-p1-seq-r1 | 6 | 0 | 0 | 26760458.0, 26930268.0, 26739387.0, 26935395.0, 26573163.0, 26685808.0 |
| q-m1-w8a8-direct-none-p1-seq-r16 | 6 | 0 | 0 | 32068948.0, 31867123.0, 31911059.0, 31909776.0, 32009277.0, 31888827.0 |
| q-m1-w8a8-direct-none-p1-seq-r256 | 6 | 0 | 0 | 115399627.0, 115013326.0, 114192534.0, 114369417.0, 115286288.0, 115315473.0 |
| q-m1-w8a8-pool-n-p4-seq-r1 | 6 | 0 | 0 | 28026392.0, 27567683.0, 27698545.0, 29500859.0, 27814451.0, 27728906.0 |
| q-m1-w8a8-pool-n-p4-seq-r16 | 6 | 0 | 0 | 33496158.0, 33166817.0, 33574453.0, 33211113.0, 33810315.0, 33551398.0 |
| q-m1-w8a8-pool-n-p4-seq-r256 | 6 | 0 | 0 | 123286381.0, 123512122.0, 123707265.0, 123998697.0, 128968632.0, 123488794.0 |
| q-m1-w8a8-spawn-n-p4-seq-r1 | 6 | 0 | 0 | 27808939.0, 27354781.0, 27515536.0, 29346509.0, 27587389.0, 27466710.0 |
| q-m1-w8a8-spawn-n-p4-seq-r16 | 6 | 0 | 0 | 41643919.0, 41916239.0, 42505539.0, 41877761.0, 42526566.0, 41599472.0 |
| q-m1-w8a8-spawn-n-p4-seq-r256 | 6 | 0 | 0 | 268901087.0, 270619457.0, 268775662.0, 270149726.0, 280860199.0, 268153836.0 |

Excluded E2a sequence rows: 0
