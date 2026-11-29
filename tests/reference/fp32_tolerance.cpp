// tests/reference/fp32_tolerance.cpp — WP-B4 (owner B). FP32 correctness gate (03 §2.2,
// §2.2.1). All bound arithmetic is in double.
//
// Input checks, all before any element is compared:
//  * K is checked against its maximum BEFORE computing 2K or 2K+2 (size_t would wrap).
//  * y (and y0) are checked with view_byte_range (extent and byte size); r and a with
//    required_extent(rows, cols, ldr) plus a byte-size check for double.
//  * Every logical r and a must be finite and every a >= 0, else kInvalidArgument: a broken
//    reference is rejected explicitly, never compared.
// A non-finite diff or bound is also counted as a violation (defensive; with the checks
// above it cannot happen for finite y).
#include "fp32_tolerance.hpp"

#include <cmath>
#include <limits>

namespace cpulp::reference {

namespace {

constexpr double kUnitRoundoff = 1.0 / 16777216.0;  // u = 2^-24
constexpr double kAbsTol = 1e-5;
constexpr double kRelTol = 1e-4;
constexpr std::size_t kSmallFixtureMaxK = 64;  // D-09
// Largest K inside the gamma domain t*u < 1 (03 §2.2, §2.2.1):
//   gamma_{2K}:   2K   < 2^24  ->  K <= 8,388,607
//   gamma_{2K+2}: 2K+2 < 2^24  ->  K <= 8,388,606
constexpr std::size_t kMaxK = 8388607;
constexpr std::size_t kMaxKFromStart = 8388606;

// gamma_t = t*u / (1 - t*u). Callers guarantee t < 2^24, so t*u is exact and < 1.
double gamma(std::size_t t) noexcept {
  const double tu = static_cast<double>(t) * kUnitRoundoff;
  return tu / (1.0 - tu);
}

Status error(ErrorCode code, const char* site) noexcept { return Status{code, 0, site}; }

// y view: shape, stride, extent and byte-size overflow (view_byte_range). Reference buffers r
// and a: rows x cols with stride ldr, extent and byte size checked before any access.
Status check_layouts(const ConstF32View& y, std::size_t ldr, const char* site) noexcept {
  if (y.data == nullptr) return error(ErrorCode::kInvalidArgument, site);
  ByteRange range;
  Status st = view_byte_range(y, &range);
  if (!st.ok()) return st;
  std::size_t extent = 0;
  st = required_extent(y.rows, y.cols, ldr, &extent);  // ldr < cols -> kInvalidStride
  if (!st.ok()) return st;
  if (extent > std::numeric_limits<std::size_t>::max() / sizeof(double)) {
    return error(ErrorCode::kSizeOverflow, site);
  }
  return Status{};
}

// Every logical r and a finite, every a >= 0.
Status check_reference_values(const double* r, const double* a, std::size_t rows, std::size_t cols,
                              std::size_t ldr, const char* site) noexcept {
  for (std::size_t i = 0; i < rows; ++i) {
    for (std::size_t j = 0; j < cols; ++j) {
      const double rv = r[i * ldr + j];
      const double av = a[i * ldr + j];
      if (!std::isfinite(rv) || !std::isfinite(av) || av < 0.0) {
        return error(ErrorCode::kInvalidArgument, site);
      }
    }
  }
  return Status{};
}

bool within(double diff, double bound) noexcept {
  return std::isfinite(diff) && std::isfinite(bound) && diff <= bound;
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
  if (k == 0 || k > kMaxK) return error(ErrorCode::kInvalidArgument, kSite);  // before 2*k
  if (small_fixture && k > kSmallFixtureMaxK) return error(ErrorCode::kInvalidArgument, kSite);
  Status st = check_layouts(y, ldr, kSite);
  if (!st.ok()) return st;
  st = check_reference_values(r, a, y.rows, y.cols, ldr, kSite);
  if (!st.ok()) return st;
  const double g = gamma(2 * k);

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
      if (!within(diff, g * a[i * ldr + j] + kAbsTol)) ++rep.gamma_violations;
      if (small_fixture && !within(diff, kAbsTol + kRelTol * std::fabs(ref))) {
        ++rep.fixed_violations;
      }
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
  if (k == 0 || k > kMaxKFromStart) {  // before 2*k + 2
    return error(ErrorCode::kInvalidArgument, kSite);
  }
  Status st = check_layouts(y, ldr, kSite);
  if (!st.ok()) return st;
  ByteRange y0_range;
  st = view_byte_range(y0, &y0_range);
  if (!st.ok()) return st;
  if (y0.rows != y.rows || y0.cols != y.cols) return error(ErrorCode::kInvalidShape, kSite);
  st = check_reference_values(r, a, y.rows, y.cols, ldr, kSite);
  if (!st.ok()) return st;
  const double g = gamma(2 * k + 2);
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
      if (!within(diff, bound)) ++rep.gamma_violations;
    }
  }
  *report = rep;
  return verdict(rep, kSite);
}

}  // namespace cpulp::reference
