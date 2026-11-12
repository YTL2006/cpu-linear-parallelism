// src/quant/quantization.cpp — WP-A1 (owner A). SKELETON: every function is a stub.
// Numerical rules: 03 §3 (float division, std::round, clamp before cast, explicit finite check).
#include "cpulp/quantization.hpp"

namespace cpulp {

Status compute_symmetric_scale(const ConstF32View&, float*) noexcept {
  CPULP_STATUS_STUB("WP-A1 compute_symmetric_scale");
}

Status quantize_symmetric(const ConstF32View&, float, const I8View&) noexcept {
  CPULP_STATUS_STUB("WP-A1 quantize_symmetric");
}

Status combine_scales(float, float, float*) noexcept {
  CPULP_STATUS_STUB("WP-A1 combine_scales");
}

Status dequantize(const ConstI32View&, float, const F32View&) noexcept {
  CPULP_STATUS_STUB("WP-A1 dequantize");
}

Status validate_k_bound(std::size_t) noexcept {
  CPULP_STATUS_STUB("WP-A1 validate_k_bound");
}

Status validate_symmetric_int8(const ConstI8View&) noexcept {
  CPULP_STATUS_STUB("WP-A1 validate_symmetric_int8");
}

}  // namespace cpulp
