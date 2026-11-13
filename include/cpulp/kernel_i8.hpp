// include/cpulp/kernel_i8.hpp — INT8 x INT8 -> INT32 region kernel (02 C3.3). Owner: A.
#pragma once

#include "cpulp/compute_job.hpp"

namespace cpulp {

inline constexpr char kI8KernelId[] = "i8i8i32_ikj_unpacked_v1";

// For each (i,j) in region: acc[i][j] += sum_k int32(xq[i][k]) * int32(wq[k][j]), ikj order.
// Numerical rules: 03 §3.4. Caller preconditions (not checked here): K <= kMaxKForInt32 and no
// -128 input; if acc does not start at 0, also |acc0| + K*127*127 <= INT32_MAX per element
// (computed in int64), so that no prefix overflows.
void i8_region_accumulate(const ConstI8View& xq, const ConstI8View& wq,
                          const I32View& acc, const Region& region) noexcept;

}  // namespace cpulp
