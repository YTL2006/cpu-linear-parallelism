// tests/reference/quant_reference.cpp — WP-B4 (owner B). Reference quantizer, written
// literally from 03 §3.1, §3.2 and §3.5 without reading the WP-A1 implementation.
//
// Choices the contract leaves to the reference (recorded in REVIEW.md):
//  * Null pointers / null view data -> kInvalidArgument; view shape / stride / extent and
//    byte-size overflow errors come from view_byte_range. The raw acc buffer of
//    reference_dequantize is checked with required_extent(rows, cols, ld_acc) plus a
//    byte-size check for int64.
//  * reference_dequantize validates scale_x and scale_w individually (finite, > 0) before
//    multiplying, so two negative scales cannot produce a "valid" positive product.
//  * reference_quantize checks every logical x is finite before writing anything and
//    returns kNonFiniteInput otherwise. The production quantizer does not have to (03 §3.2
//    makes finite x a precondition); the oracle checks so it can never produce an
//    undefined result silently.
//  * reference_dequantize rejects any acc outside int32 with kRangeViolation, then converts
//    through int32 exactly as 03 §3.5 writes it: float(int32(acc)) * (scale_x * scale_w).
//  * Outputs (*scale, q, y) are written only after all argument and scale checks pass.
//    y may be partially written when kNonFiniteOutput is returned (03 §3.5).
#include "quant_reference.hpp"

#include <cmath>
#include <limits>

namespace cpulp::reference {

namespace {

constexpr Status error(ErrorCode code, const char* site) noexcept { return Status{code, 0, site}; }

template <class T>
Status check_view(const MatrixView<T>& v, const char* site) noexcept {
  if (v.data == nullptr) return error(ErrorCode::kInvalidArgument, site);
  ByteRange range;
  return view_byte_range(v, &range);  // extent and byte-size overflow
}

bool valid_scale(float s) noexcept { return std::isfinite(s) && s > 0.0f; }

}  // namespace

// 03 §3.1: scan (finite check first), m = max|t|, s = 1 if m == 0 else m / 127.0f (float).
Status reference_symmetric_scale(const ConstF32View& x, float* scale) noexcept {
  constexpr const char* kSite = "reference.symmetric_scale";
  if (scale == nullptr) return error(ErrorCode::kInvalidArgument, kSite);
  const Status st = check_view(x, kSite);
  if (!st.ok()) return st;

  float m = 0.0f;
  for (std::size_t i = 0; i < x.rows; ++i) {
    for (std::size_t j = 0; j < x.cols; ++j) {
      const float t = x.data[i * x.ld + j];
      if (!std::isfinite(t)) return error(ErrorCode::kNonFiniteInput, kSite);  // D-11
      const float abs_t = std::fabs(t);
      if (abs_t > m) m = abs_t;
    }
  }

  float s = 1.0f;
  if (m != 0.0f) {
    s = m / 127.0f;  // float division (D-10); FLT_EVAL_METHOD == 0
    if (s == 0.0f) return error(ErrorCode::kInvalidScale, kSite);  // subnormal m underflowed
  }
  *scale = s;
  return Status{};
}

// 03 §3.2: q = clamp(round(x / s), -127, 127); division (not x * (1/s)), std::round
// (half away from zero), clamp on float before the cast to int8.
Status reference_quantize(const ConstF32View& x, float scale, const I8View& q) noexcept {
  constexpr const char* kSite = "reference.quantize";
  Status st = check_view(x, kSite);
  if (!st.ok()) return st;
  st = check_view(q, kSite);
  if (!st.ok()) return st;
  if (x.rows != q.rows || x.cols != q.cols) return error(ErrorCode::kInvalidShape, kSite);
  if (!valid_scale(scale)) return error(ErrorCode::kInvalidScale, kSite);

  for (std::size_t i = 0; i < x.rows; ++i) {
    for (std::size_t j = 0; j < x.cols; ++j) {
      if (!std::isfinite(x.data[i * x.ld + j])) return error(ErrorCode::kNonFiniteInput, kSite);
    }
  }

  for (std::size_t i = 0; i < x.rows; ++i) {
    for (std::size_t j = 0; j < x.cols; ++j) {
      const float quotient = x.data[i * x.ld + j] / scale;  // may be +-Inf; never NaN here
      float r = std::round(quotient);
      if (r > 127.0f) r = 127.0f;
      if (r < -127.0f) r = -127.0f;
      q.data[i * q.ld + j] = static_cast<std::int8_t>(r);
    }
  }
  return Status{};
}

// 03 §3.5: scale_x and scale_w each finite and > 0; scale_xw = scale_x * scale_w (float,
// finite and > 0), then y = static_cast<float>(int32 acc) * scale_xw; any non-finite y ->
// kNonFiniteOutput.
Status reference_dequantize(const std::int64_t* acc, std::size_t ld_acc, float scale_x,
                            float scale_w, const F32View& y) noexcept {
  constexpr const char* kSite = "reference.dequantize";
  if (acc == nullptr) return error(ErrorCode::kInvalidArgument, kSite);
  Status st = check_view(y, kSite);
  if (!st.ok()) return st;
  std::size_t acc_extent = 0;
  st = required_extent(y.rows, y.cols, ld_acc, &acc_extent);  // ld_acc < cols -> kInvalidStride
  if (!st.ok()) return st;
  if (acc_extent > std::numeric_limits<std::size_t>::max() / sizeof(std::int64_t)) {
    return error(ErrorCode::kSizeOverflow, kSite);
  }

  if (!valid_scale(scale_x) || !valid_scale(scale_w)) {
    return error(ErrorCode::kInvalidScale, kSite);
  }
  const float scale_xw = scale_x * scale_w;
  if (!valid_scale(scale_xw)) return error(ErrorCode::kInvalidScale, kSite);

  constexpr std::int64_t kMin = std::numeric_limits<std::int32_t>::min();
  constexpr std::int64_t kMax = std::numeric_limits<std::int32_t>::max();
  for (std::size_t i = 0; i < y.rows; ++i) {
    for (std::size_t j = 0; j < y.cols; ++j) {
      const std::int64_t a = acc[i * ld_acc + j];
      if (a < kMin || a > kMax) return error(ErrorCode::kRangeViolation, kSite);
    }
  }

  bool all_finite = true;
  for (std::size_t i = 0; i < y.rows; ++i) {
    for (std::size_t j = 0; j < y.cols; ++j) {
      const auto a32 = static_cast<std::int32_t>(acc[i * ld_acc + j]);
      const float v = static_cast<float>(a32) * scale_xw;
      y.data[i * y.ld + j] = v;
      if (!std::isfinite(v)) all_finite = false;
    }
  }
  if (!all_finite) return error(ErrorCode::kNonFiniteOutput, kSite);
  return Status{};
}

}  // namespace cpulp::reference
