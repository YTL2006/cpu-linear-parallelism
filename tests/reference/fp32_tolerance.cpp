// tests/reference/fp32_tolerance.cpp — WP-B4 (owner B). FP32 correctness gate (03 §2.2,
// §2.2.1). All bound arithmetic is in double.
//
// Comparisons are written as !(diff <= bound): if r, a or y0 is NaN, the comparison is
// false and the element is counted as a violation, so a broken oracle can never "pass".
#include "fp32_tolerance.hpp"

#include <cmath>

namespace cpulp::reference {

namespace {

constexpr double kUnitRoundoff = 1.0 / 16777216.0;  // u = 2^-24
constexpr double kAbsTol = 1e-5;
constexpr double kRelTol = 1e-4;
constexpr std::size_t kSmallFixtureMaxK = 64;  // D-09

// gamma_t = t*u / (1 - t*u), defined only when t*u < 1. Returns false outside the domain.
// t*u is exact in double for every t < 2^53 (u is a power of two).
bool gamma(std::size_t t, double* out) noexcept {
  const double tu = static_cast<double>(t) * kUnitRoundoff;
  if (!(tu < 1.0)) return false;
  *out = tu / (1.0 - tu);
  return true;
}

Status error(ErrorCode code, const char* site) noexcept { return Status{code, 0, site}; }

Status check_y_view(const ConstF32View& y, std::size_t ldr, const char* site) noexcept {
  if (y.data == nullptr) return error(ErrorCode::kInvalidArgument, site);
  std::size_t extent = 0;
  const Status st = required_extent(y.rows, y.cols, y.ld, &extent);
  if (!st.ok()) return st;
  if (ldr < y.cols) return error(ErrorCode::kInvalidStride, site);
  return Status{};
}

Status verdict(const ToleranceReport& rep, const char* site) noexcept {
  if (rep.non_finite > 0) return error(ErrorCode::kNonFiniteOutput, site);
  if (rep.gamma_violations > 0 || rep.fixed_violations > 0) {
    return error(ErrorCode::kValidationFailed, site);
  }
  return Status{};
}

}  // namespace

Status check_fp32_result(const ConstF32View& y, const double* r, const double* a, std::size_t ldr,
                         std::size_t k, bool small_fixture, ToleranceReport* report) noexcept {
  constexpr const char* kSite = "reference.check_fp32_result";
  if (r == nullptr || a == nullptr || report == nullptr) {
    return error(ErrorCode::kInvalidArgument, kSite);
  }
  const Status st = check_y_view(y, ldr, kSite);
  if (!st.ok()) return st;
  double g = 0.0;
  if (k == 0 || !gamma(2 * k, &g)) return error(ErrorCode::kInvalidArgument, kSite);
  if (small_fixture && k > kSmallFixtureMaxK) return error(ErrorCode::kInvalidArgument, kSite);

  ToleranceReport rep;
  for (std::size_t i = 0; i < y.rows; ++i) {
    for (std::size_t j = 0; j < y.cols; ++j) {
      ++rep.checked;
      const float yf = y.data[i * y.ld + j];
      if (!std::isfinite(yf)) {
        ++rep.non_finite;
        continue;
      }
      const double ref = r[i * ldr + j];
      const double diff = std::fabs(static_cast<double>(yf) - ref);
      if (!(diff <= g * a[i * ldr + j] + kAbsTol)) ++rep.gamma_violations;
      if (small_fixture && !(diff <= kAbsTol + kRelTol * std::fabs(ref))) ++rep.fixed_violations;
    }
  }
  *report = rep;
  return verdict(rep, kSite);
}

Status check_fp32_result_from_start(const ConstF32View& y, const ConstF32View& y0, const double* r,
                                    const double* a, std::size_t ldr, std::size_t k,
                                    ToleranceReport* report) noexcept {
  constexpr const char* kSite = "reference.check_fp32_result_from_start";
  if (r == nullptr || a == nullptr || report == nullptr || y0.data == nullptr) {
    return error(ErrorCode::kInvalidArgument, kSite);
  }
  Status st = check_y_view(y, ldr, kSite);
  if (!st.ok()) return st;
  std::size_t extent = 0;
  st = required_extent(y0.rows, y0.cols, y0.ld, &extent);
  if (!st.ok()) return st;
  if (y0.rows != y.rows || y0.cols != y.cols) return error(ErrorCode::kInvalidShape, kSite);
  double g = 0.0;
  if (k == 0 || !gamma(2 * k + 2, &g)) return error(ErrorCode::kInvalidArgument, kSite);
  for (std::size_t i = 0; i < y0.rows; ++i) {
    for (std::size_t j = 0; j < y0.cols; ++j) {
      if (!std::isfinite(y0.data[i * y0.ld + j])) return error(ErrorCode::kInvalidArgument, kSite);
    }
  }

  ToleranceReport rep;
  for (std::size_t i = 0; i < y.rows; ++i) {
    for (std::size_t j = 0; j < y.cols; ++j) {
      ++rep.checked;
      const float yf = y.data[i * y.ld + j];
      if (!std::isfinite(yf)) {
        ++rep.non_finite;
        continue;
      }
      const double start = static_cast<double>(y0.data[i * y0.ld + j]);
      const double ref = start + r[i * ldr + j];  // r' = double(y0) + r
      const double diff = std::fabs(static_cast<double>(yf) - ref);
      const double bound = g * (std::fabs(start) + a[i * ldr + j]) + kAbsTol;
      if (!(diff <= bound)) ++rep.gamma_violations;
    }
  }
  *report = rep;
  return verdict(rep, kSite);
}

}  // namespace cpulp::reference
