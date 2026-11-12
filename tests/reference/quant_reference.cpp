// tests/reference/quant_reference.cpp — WP-B4 (owner B). SKELETON: stubs.
#include "quant_reference.hpp"

namespace cpulp::reference {

Status reference_symmetric_scale(const ConstF32View&, float*) noexcept {
  CPULP_STATUS_STUB("WP-B4 reference_symmetric_scale");
}

Status reference_quantize(const ConstF32View&, float, const I8View&) noexcept {
  CPULP_STATUS_STUB("WP-B4 reference_quantize");
}

Status reference_dequantize(const std::int64_t*, std::size_t, float, float,
                            const F32View&) noexcept {
  CPULP_STATUS_STUB("WP-B4 reference_dequantize");
}

}  // namespace cpulp::reference
