// include/cpulp/quantization.hpp — symmetric per-tensor quantization (02 C5.1). Owner: A.
// Signatures only; the algorithm is WP-A1 (src/quant/quantization.cpp). Formulas: 03 §3.
#pragma once

#include <cstddef>

#include "cpulp/matrix.hpp"

namespace cpulp {

inline constexpr int kInt8SymmetricMax = 127;
inline constexpr std::size_t kMaxKForInt32 = 133144;  // floor(INT32_MAX / 127^2)

// Scans max|x| over the full logical tensor: any non-finite -> kNonFiniteInput;
// all zero -> 1.0f; otherwise max/127.0f, underflow to 0 -> kInvalidScale.
Status compute_symmetric_scale(const ConstF32View& x, float* scale) noexcept;

// q = clamp(std::round(x / scale), -127, 127); scale must be finite and > 0 (else kInvalidScale).
// Precondition (03 §3.2): x already passed a finite scan and is not written during the call;
// if violated, q is unspecified and no error code is guaranteed.
Status quantize_symmetric(const ConstF32View& x, float scale, const I8View& q) noexcept;

// scale_xw = scale_x * scale_w (float multiply); result must be finite and > 0.
Status combine_scales(float scale_x, float scale_w, float* scale_xw) noexcept;

// y = float(acc) * scale_xw, element-wise. Finiteness is checked in the same pass without
// changing the multiply or the element order (03 §3.5): any non-finite result ->
// kNonFiniteOutput; y is then invalid (may be partly written), padding kept.
Status dequantize(const ConstI32View& acc, float scale_xw, const F32View& y) noexcept;

Status validate_k_bound(std::size_t k) noexcept;                 // k <= kMaxKForInt32
Status validate_symmetric_int8(const ConstI8View& q) noexcept;   // must not contain -128

}  // namespace cpulp
