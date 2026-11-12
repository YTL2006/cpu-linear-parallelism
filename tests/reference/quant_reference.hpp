// tests/reference/quant_reference.hpp — reference quantizer written literally from 03 §3,
// without reading WP-A1 code. Owner: B (WP-B4). PROPOSED WP-0 placeholder signatures.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cpulp/matrix.hpp"

namespace cpulp::reference {

Status reference_symmetric_scale(const ConstF32View& x, float* scale) noexcept;   // 03 §3.1
Status reference_quantize(const ConstF32View& x, float scale, const I8View& q) noexcept;  // 03 §3.2
// y = float(acc) * (scale_x * scale_w), the 03 §3.5 order; acc must fit in int32.
Status reference_dequantize(const std::int64_t* acc, std::size_t ld_acc, float scale_x,
                            float scale_w, const F32View& y) noexcept;

}  // namespace cpulp::reference
