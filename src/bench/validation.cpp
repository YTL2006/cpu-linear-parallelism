// src/bench/validation.cpp — Starter (WP-0, owner A). Comparison logic is implemented here;
// the oracles it calls are WP-A4 / WP-B4 stubs, so at the skeleton stage every path that
// reaches an oracle returns NOT_IMPLEMENTED. UNVERIFIED: never executed beyond the first stub.
#include "bench/validation.hpp"

#include <cmath>
#include <cstring>
#include <limits>

#include "bench/inputs.hpp"
#include "fp32_tolerance.hpp"
#include "fp64_gemm.hpp"
#include "int64_gemm.hpp"
#include "quant_reference.hpp"

namespace cpulp::bench {
namespace {

constexpr Status fail(const char* site) {
  return Status{ErrorCode::kValidationFailed, 0, site};
}

constexpr Status nonfinite(const char* site) {
  return Status{ErrorCode::kNonFiniteOutput, 0, site};
}

template <typename T>
bool valid_layout(const MatrixView<const T>& v) noexcept {
  if (v.data == nullptr) return false;

  std::size_t extent = 0;
  const Status st = required_extent(v.rows, v.cols, v.ld, &extent);

  return st.ok() &&
         extent <= std::numeric_limits<std::size_t>::max() / sizeof(T);
}

template <typename T>
bool valid_reference_size(const std::vector<T>& data,
                          std::size_t rows,
                          std::size_t cols) noexcept {
  if (rows == 0 || cols == 0) return false;
  if (rows > data.size() / cols) return false;

  return data.size() == rows * cols;
}

bool valid_scale(float scale) noexcept {
  return std::isfinite(scale) && scale > 0.0f;
}

}  // namespace

Status build_fp32_reference(const ConstF32View& x, const ConstF32View& w, ReferenceCache* ref) {
  ref->m = x.rows;
  ref->k = x.cols;
  ref->n = w.cols;
  ref->r.assign(ref->m * ref->n, 0.0);
  ref->a.assign(ref->m * ref->n, 0.0);
  const Status st = reference::fp64_gemm_reference(x, w, ref->r.data(), ref->a.data(), ref->n);
  ref->fp32_ready = st.ok();
  return st;
}

Status build_w8a8_reference(const ConstF32View& x, const ConstF32View& w, ReferenceCache* ref) {
  ref->m = x.rows;
  ref->k = x.cols;
  ref->n = w.cols;
  ref->xq.assign(ref->m * ref->k, 0);
  ref->wq.assign(ref->k * ref->n, 0);
  ref->acc.assign(ref->m * ref->n, 0);
  ref->y.assign(ref->m * ref->n, 0.0f);
  Status st = reference::reference_symmetric_scale(x, &ref->scale_x);
  if (!st.ok()) return st;
  st = reference::reference_symmetric_scale(w, &ref->scale_w);
  if (!st.ok()) return st;
  st = reference::reference_quantize(x, ref->scale_x, I8View{ref->xq.data(), ref->m, ref->k, ref->k});
  if (!st.ok()) return st;
  st = reference::reference_quantize(w, ref->scale_w, I8View{ref->wq.data(), ref->k, ref->n, ref->n});
  if (!st.ok()) return st;
  st = reference::int64_gemm_reference(ConstI8View{ref->xq.data(), ref->m, ref->k, ref->k},
                                        ConstI8View{ref->wq.data(), ref->k, ref->n, ref->n},
                                        ref->acc.data(), ref->n);
  if (!st.ok()) return st;
  st = reference::reference_dequantize(ref->acc.data(), ref->n, ref->scale_x, ref->scale_w,
                                       F32View{ref->y.data(), ref->m, ref->n, ref->n});
  ref->w8a8_ready = st.ok();
  return st;
}

Status check_fp32_output(const ConstF32View& y, const ReferenceCache& ref) {
  if (!ref.fp32_ready ||
      y.rows != ref.m ||
      y.cols != ref.n ||
      !valid_layout(y) ||
      !valid_reference_size(ref.r, ref.m, ref.n) ||
      !valid_reference_size(ref.a, ref.m, ref.n)) {
    return fail("validation.fp32.ref");
  }

  // Check every logical element before tolerance comparison.
  for (std::size_t i = 0; i < y.rows; ++i) {
    for (std::size_t j = 0; j < y.cols; ++j) {
      const std::size_t idx = i * ref.n + j;

      if (!std::isfinite(y.data[i * y.ld + j])) {
        return nonfinite("validation.fp32.y_nonfinite");
      }

      if (!std::isfinite(ref.r[idx]) ||
          !std::isfinite(ref.a[idx])) {
        return nonfinite("validation.fp32.reference_nonfinite");
      }
    }
  }

  reference::ToleranceReport report;

  return reference::check_fp32_result(
      y,
      ref.r.data(),
      ref.a.data(),
      ref.n,
      ref.k,
      ref.k <= 64,
      &report);
}

Status check_w8a8_operator(const ConstF32View& y,
                           float scale_x,
                           const ReferenceCache& ref) {
  if (!ref.w8a8_ready ||
      y.rows != ref.m ||
      y.cols != ref.n ||
      !valid_layout(y) ||
      !valid_reference_size(ref.y, ref.m, ref.n)) {
    return fail("validation.w8a8.ref");
  }

  // Finite checks must precede bitwise comparison.
  for (std::size_t i = 0; i < y.rows; ++i) {
    for (std::size_t j = 0; j < y.cols; ++j) {
      if (!std::isfinite(y.data[i * y.ld + j])) {
        return nonfinite("validation.w8a8.y_nonfinite");
      }

      if (!std::isfinite(ref.y[i * ref.n + j])) {
        return nonfinite("validation.w8a8.reference_nonfinite");
      }
    }
  }

  if (!valid_scale(scale_x) || !valid_scale(ref.scale_x)) {
    return fail("validation.w8a8.invalid_scale_x");
  }

  if (std::memcmp(&scale_x, &ref.scale_x, sizeof(float)) != 0) {
    return fail("validation.w8a8.scale_x");
  }

  for (std::size_t i = 0; i < y.rows; ++i) {
    if (std::memcmp(y.data + i * y.ld,
                    ref.y.data() + i * ref.n,
                    y.cols * sizeof(float)) != 0) {
      return fail("validation.w8a8.y_bitwise");
    }
  }

  return Status{};
}

Status check_quantized_input(const ConstI8View& xq,
                             float scale_x,
                             const ReferenceCache& ref) {
  if (!ref.w8a8_ready ||
      xq.rows != ref.m ||
      xq.cols != ref.k ||
      !valid_layout(xq) ||
      !valid_reference_size(ref.xq, ref.m, ref.k)) {
    return fail("validation.xq.ref");
  }

  if (!valid_scale(scale_x) || !valid_scale(ref.scale_x)) {
    return fail("validation.xq.invalid_scale_x");
  }

  if (std::memcmp(&scale_x, &ref.scale_x, sizeof(float)) != 0) {
    return fail("validation.xq.scale_x");
  }

  for (std::size_t i = 0; i < xq.rows; ++i) {
    if (std::memcmp(xq.data + i * xq.ld,
                    ref.xq.data() + i * ref.k,
                    xq.cols * sizeof(std::int8_t)) != 0) {
      return fail("validation.xq.exact");
    }
  }

  return Status{};
}

Status check_w8a8_compute(const ConstI32View& acc, const ReferenceCache& ref) {
  if (!ref.w8a8_ready || acc.rows != ref.m || acc.cols != ref.n) return fail("validation.acc.ref");
  for (std::size_t i = 0; i < acc.rows; ++i) {
    for (std::size_t j = 0; j < acc.cols; ++j) {
      if (static_cast<std::int64_t>(acc.data[i * acc.ld + j]) != ref.acc[i * ref.n + j])
        return fail("validation.acc.exact");
    }
  }
  return Status{};
}

Status check_prepared_weights(const ConstI8View& wq, float scale_w, const ReferenceCache& ref) {
  if (!ref.w8a8_ready || wq.rows != ref.k || wq.cols != ref.n) return fail("validation.wq.ref");
  if (std::memcmp(&scale_w, &ref.scale_w, sizeof(float)) != 0) return fail("validation.wq.scale_w");
  for (std::size_t i = 0; i < wq.rows; ++i) {
    if (std::memcmp(wq.data + i * wq.ld, ref.wq.data() + i * ref.n, wq.cols) != 0)
      return fail("validation.wq.bitwise");
  }
  return Status{};
}

std::uint64_t checksum_f32(const ConstF32View& y) noexcept {
  return fnv1a64_logical(y.data, sizeof(float), y.rows, y.cols, y.ld);
}

std::uint64_t checksum_i32(const ConstI32View& acc) noexcept {
  return fnv1a64_logical(acc.data, sizeof(std::int32_t), acc.rows, acc.cols, acc.ld);
}

}  // namespace cpulp::bench
