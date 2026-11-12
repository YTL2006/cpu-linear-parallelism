// include/cpulp/kernel_fp32.hpp — FP32 region kernel (02 C3.2).
// Declaration: A (WP-0). Implementation: B (WP-B3, src/kernels/fp32_region.cpp). Changes need a CCR.
#pragma once

#include "cpulp/compute_job.hpp"

namespace cpulp {

inline constexpr char kFp32KernelId[] = "fp32_ikj_unpacked_v1";

// For each (i,j) in region: y[i][j] += sum_{k=0}^{K-1} x[i][k] * w[k][j],
// loop order i -> k -> j (ikj), k strictly increasing. Numerical rules: 03 §2.
void fp32_region_accumulate(const ConstF32View& x, const ConstF32View& w,
                            const F32View& y, const Region& region) noexcept;

}  // namespace cpulp
