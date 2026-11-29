// tests/reference/fp32_tolerance.hpp — fixed tolerance and gamma_{2K} bound (03 §2.2).
// Owner: B (WP-B4).
#pragma once

#include <cstddef>

#include "cpulp/matrix.hpp"

namespace cpulp::reference {

struct ToleranceReport {
  std::size_t checked = 0;
  std::size_t non_finite = 0;
  std::size_t gamma_violations = 0;
  std::size_t fixed_violations = 0;  // only when small_fixture (K <= 64, D-09)
};

// Every y element must be finite and satisfy |y - r| <= gamma_{2K} * a + 1e-5; when
// small_fixture is true it must also satisfy |y - r| <= 1e-5 + 1e-4 * |r|.
// Returns kValidationFailed (or kNonFiniteOutput) on any violation; fills *report.
// r and a are row-major with stride ldr (as written by fp64_gemm_reference).
// Errors (checked before any element is compared): null pointer -> kInvalidArgument;
// K == 0, K > 8,388,607 (gamma domain 2K * 2^-24 < 1, checked before computing 2K), or
// small_fixture with K > 64 -> kInvalidArgument; a non-finite r or a, or a negative a ->
// kInvalidArgument; extent or byte-size overflow of y or of r / a (rows x cols, stride ldr)
// -> kSizeOverflow; ldr < cols -> kInvalidStride.
Status check_fp32_result(const ConstF32View& y, const double* r, const double* a, std::size_t ldr,
                         std::size_t k, bool small_fixture, ToleranceReport* report) noexcept;

// 03 §2.2.1 (E0-U-F32-04 only): the kernel started from y0 != 0, so the oracle is
// r' = double(y0) + r and every element must satisfy
//   |y - r'| <= gamma_{2K+2} * (|y0| + a) + 1e-5.
// No fixed tolerance. y0 is the copy of y saved BEFORE calling the kernel (same rows and
// cols as y, its own stride). Errors as above, plus a non-finite y0 -> kInvalidArgument,
// and the domain is (2K + 2) * 2^-24 < 1, i.e. K <= 8,388,606 (checked before computing
// 2K + 2). Fills report->gamma_violations / non_finite.
Status check_fp32_result_from_start(const ConstF32View& y, const ConstF32View& y0, const double* r,
                                    const double* a, std::size_t ldr, std::size_t k,
                                    ToleranceReport* report) noexcept;

}  // namespace cpulp::reference
