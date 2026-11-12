// tests/reference/fp32_tolerance.hpp — fixed tolerance and gamma_{2K} bound (03 §2.2).
// Owner: B (WP-B4). PROPOSED WP-0 placeholder signature; the owner may revise it before use.
#pragma once

#include <cstddef>

#include "cpulp/matrix.hpp"

namespace cpulp::reference {

struct ToleranceReport {
  std::size_t checked = 0;
  std::size_t non_finite = 0;
  std::size_t gamma_violations = 0;
  std::size_t fixed_violations = 0;   // only when small_fixture (K <= 64, D-09)
};

// Every y element must be finite and satisfy |y - r| <= gamma_{2K} * a + 1e-5; when
// small_fixture is true it must also satisfy |y - r| <= 1e-5 + 1e-4 * |r|.
// Returns kValidationFailed (or kNonFiniteOutput) on any violation; fills *report.
Status check_fp32_result(const ConstF32View& y, const double* r, const double* a,
                         std::size_t ldr, std::size_t k, bool small_fixture,
                         ToleranceReport* report) noexcept;

}  // namespace cpulp::reference
