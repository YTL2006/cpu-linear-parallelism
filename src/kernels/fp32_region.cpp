// src/kernels/fp32_region.cpp — WP-B3 (owner B). FP32 region kernel (02 C3.2, 03 §2.1) and
// make_fp32_job, the only way executors obtain the FP32 RegionFn.
//
// For every (i, j) in the region: y[i][j] = (...((y0 + x[i][0]*w[0][j]) + x[i][1]*w[1][j]) ...)
// + x[i][K-1]*w[K-1][j], one IEEE single multiply and one IEEE single add per step, k strictly
// increasing (loop order i -> k -> j). Accumulate semantics: the kernel never zeroes y.
//
// The innermost j loop applies the same "y[j] = y[j] + xik * w[j]" to independent elements, so
// the compiler may vectorize it without changing any element's operations or their order.
// No FMA (-ffp-contract=off, and no -mfma in any preset), no partial sums over k, no packing,
// no intrinsics. Addressing always uses the full matrices' ld, never the region width.
#include <cassert>

#include "cpulp/kernel_fp32.hpp"

namespace cpulp {

namespace {

// RegionFn trampoline: make_fp32_job always hands out this same pointer (02 C3.1).
void fp32_region_entry(const void* ctx, const Region& region) noexcept {
  const auto* args = static_cast<const Fp32RegionArgs*>(ctx);
  fp32_region_accumulate(args->x, args->w, args->y, region);
}

}  // namespace

void fp32_region_accumulate(const ConstF32View& x, const ConstF32View& w, const F32View& y,
                            const Region& region) noexcept {
  // Preconditions are guaranteed upstream (validate_gemm_fp32, validate_plan); only debug
  // builds check them, O(1), outside the loops (02 C3 "Preconditions").
  assert(x.cols == w.rows && y.rows == x.rows && y.cols == w.cols);
  assert(region.m_begin <= region.m_end && region.m_end <= y.rows);
  assert(region.n_begin <= region.n_end && region.n_end <= y.cols);

  const std::size_t k_len = x.cols;
  const std::size_t n_begin = region.n_begin;
  const std::size_t n_len = region.n_end - region.n_begin;

  for (std::size_t i = region.m_begin; i < region.m_end; ++i) {
    const float* x_row = x.data + i * x.ld;
    // y never overlaps x or w (validate_gemm_fp32 -> kAliasing), so __restrict is valid and
    // lets the compiler vectorize the j loop without runtime alias checks.
    float* __restrict y_row = y.data + i * y.ld + n_begin;
    for (std::size_t k = 0; k < k_len; ++k) {
      const float xik = x_row[k];
      const float* __restrict w_row = w.data + k * w.ld + n_begin;
      for (std::size_t j = 0; j < n_len; ++j) {
        const float product = xik * w_row[j];  // IEEE single multiply
        y_row[j] = y_row[j] + product;         // IEEE single add (separate: no FMA)
      }
    }
  }
}

ComputeJob make_fp32_job(const Fp32RegionArgs* args, const PartitionPlan* plan) noexcept {
  return ComputeJob{&fp32_region_entry, args, plan, JobKind::kFp32};
}

}  // namespace cpulp
