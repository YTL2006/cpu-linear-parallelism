// tests/reference/fp64_gemm.hpp — independent FP64 oracle for the FP32 kernel (03 §2.2).
// Owner: A (WP-A4). PROPOSED WP-0 placeholder signature: 02 defines no oracle API; the owner
// may revise it before first use (update src/bench/validation.cpp in the same patch).
#pragma once

#include <cstddef>

#include "cpulp/matrix.hpp"

namespace cpulp::reference {

// r[i*ldr + j] = sum_k double(x[i][k]) * double(w[k][j]);
// a[i*ldr + j] = sum_k |double(x[i][k]) * double(w[k][j])|; both in double, k increasing.
// Supports padded ld on x and w. r and a must hold x.rows * ldr doubles, ldr >= w.cols.
Status fp64_gemm_reference(const ConstF32View& x, const ConstF32View& w, double* r, double* a,
                           std::size_t ldr) noexcept;

}  // namespace cpulp::reference
