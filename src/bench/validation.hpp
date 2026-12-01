// src/bench/validation.hpp — untimed correctness checks used by the runner (04 §2.4, §2.7).
// Owner: A (WP-0 Starter). The oracles themselves live in tests/reference (A4 / B4) and are
// linked into cpulp_bench because 04 §2.4 requires the runner to compute and cache them.
#pragma once

#include <cstdint>
#include <vector>

#include "cpulp/matrix.hpp"

namespace cpulp::bench {

struct ReferenceCache {
  bool fp32_ready = false;
  bool w8a8_ready = false;
  std::size_t m = 0, k = 0, n = 0;
  std::vector<double> r, a;            // FP64 reference and |.| sums, M x N, ld = N (03 §2.2)
  float scale_x = 0.0f, scale_w = 0.0f; // reference quantizer scales (03 §3.6)
  std::vector<std::int8_t> xq;         // M x K
  std::vector<std::int8_t> wq;         // K x N
  std::vector<std::int64_t> acc;       // M x N
  std::vector<float> y;                // M x N reference pipeline output
};

Status build_fp32_reference(const ConstF32View& x, const ConstF32View& w, ReferenceCache* ref);
Status build_w8a8_reference(const ConstF32View& x, const ConstF32View& w, ReferenceCache* ref);

// FP32 any scope: gamma_{2K} bound + finite (fixed tolerance only when K <= 64, D-09).
Status check_fp32_output(const ConstF32View& y, const ReferenceCache& ref);
// W8A8 operator scope: finite y and reference, then bitwise comparison.
Status check_w8a8_operator(const ConstF32View& y, float scale_x, const ReferenceCache& ref);
// W8A8 activation: scale_x bitwise equal and xq exactly equal to the reference.
Status check_quantized_input(const ConstI8View& xq, float scale_x, const ReferenceCache& ref);
// W8A8 compute scope: acc exactly equal to the INT64 reference.
Status check_w8a8_compute(const ConstI32View& acc, const ReferenceCache& ref);
// Prepared weights bitwise equal to the reference quantizer on W.
Status check_prepared_weights(const ConstI8View& wq, float scale_w, const ReferenceCache& ref);

// 04 §5.4 checksum: FNV-1a 64 over the bit patterns of the logical elements.
std::uint64_t checksum_f32(const ConstF32View& y) noexcept;
std::uint64_t checksum_i32(const ConstI32View& acc) noexcept;

}  // namespace cpulp::bench
