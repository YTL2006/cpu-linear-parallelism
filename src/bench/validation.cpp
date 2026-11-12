// src/bench/validation.cpp — Starter (WP-0, owner A). Comparison logic is implemented here;
// the oracles it calls are WP-A4 / WP-B4 stubs, so at the skeleton stage every path that
// reaches an oracle returns NOT_IMPLEMENTED. UNVERIFIED: never executed beyond the first stub.
#include "bench/validation.hpp"

#include <cstring>

#include "bench/inputs.hpp"
#include "fp32_tolerance.hpp"
#include "fp64_gemm.hpp"
#include "int64_gemm.hpp"
#include "quant_reference.hpp"

namespace cpulp::bench {
namespace {
constexpr Status fail(const char* site) { return Status{ErrorCode::kValidationFailed, 0, site}; }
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
  if (!ref.fp32_ready || y.rows != ref.m || y.cols != ref.n) return fail("validation.fp32.ref");
  reference::ToleranceReport report;
  return reference::check_fp32_result(y, ref.r.data(), ref.a.data(), ref.n, ref.k, ref.k <= 64, &report);
}

Status check_w8a8_operator(const ConstF32View& y, float scale_x, const ReferenceCache& ref) {
  if (!ref.w8a8_ready || y.rows != ref.m || y.cols != ref.n) return fail("validation.w8a8.ref");
  if (std::memcmp(&scale_x, &ref.scale_x, sizeof(float)) != 0) return fail("validation.w8a8.scale_x");
  for (std::size_t i = 0; i < y.rows; ++i) {
    if (std::memcmp(y.data + i * y.ld, ref.y.data() + i * ref.n, y.cols * sizeof(float)) != 0)
      return fail("validation.w8a8.y_bitwise");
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
