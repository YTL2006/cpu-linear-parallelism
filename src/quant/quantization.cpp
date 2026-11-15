#include "cpulp/quantization.hpp"


#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace cpulp {

static_assert(FLT_EVAL_METHOD == 0, "W8A8 requires float evaluation in FP32");

namespace {

template <class T>
Status check_view(const MatrixView<T>& v, const char* site) noexcept {
    if(v.data == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, site};
    }

    if(v.rows == 0 || v.cols == 0){
        return Status{ErrorCode::kInvalidShape, 0, site};
    }

    if(v.ld < v.cols){
        return Status{ErrorCode::kInvalidStride, 0, site};
    }

    constexpr std::size_t max_size = std::numeric_limits<std::size_t>::max();

    if(v.rows - 1 > (max_size - v.cols) / v.ld) {
        return Status{ErrorCode::kSizeOverflow, 0, site};
    }

    const std::size_t extent = (v.rows - 1) * v.ld + v.cols;

    if(extent > max_size / sizeof(T)){
        return Status{ErrorCode::kSizeOverflow, 0, site};
    }

    return Status{};
}

}


Status compute_symmetric_scale(const ConstF32View& x, float* scale) noexcept {
	if(scale == nullptr){
		return Status{ErrorCode::kInvalidArgument, 0, "quant.scale.null"};
	}

	Status st = check_view(x, "quant.scale.view");

    if(!st.ok()) return st;

	float max_abs = 0.0f;

    for(std::size_t i = 0; i < x.rows; i++){
        for(std::size_t j = 0; j < x.cols; j++){
            const float value = x.data[i * x.ld + j];

            if(!std::isfinite(value)){
                return Status{ ErrorCode::kNonFiniteInput, 0, "quant.scale.nonfinite"};
            }

            const float abs_value = std::fabs(value);

            if(abs_value > max_abs){
                max_abs = abs_value;
            }
        }
    }

    if(max_abs == 0.0f){
        *scale = 1.0f;
        return Status{};
    }

    const float result = max_abs / 127.0f;

    if(!std::isfinite(result) || result <= 0.0f){
        return Status{ErrorCode::kInvalidScale, 0, "quant.scale.result"};
    }

    *scale = result;

    return Status{};
}

Status quantize_symmetric(const ConstF32View& x, float scale, const I8View& q) noexcept {
   	Status st = check_view(x, "quant.quantize.x");
    if(!st.ok()){
        return st;
    }

	st = check_view(q, "quant.quantize.q");

    if(!st.ok()){
        return st;
    }

    if(x.rows != q.rows || x.cols != q.cols){
        return Status{ErrorCode::kInvalidShape,0, "quant.quantize.shape"};
    }

    if(!std::isfinite(scale) || scale <= 0.0f){
        return Status{ErrorCode::kInvalidScale, 0, "quant.quantize.scale"};
    }

	for(std::size_t i = 0; i < x.rows; i++){
        for(std::size_t j = 0; j < x.cols; j++){
            const float value = x.data[i * x.ld + j];

            const float divided = value / scale;

            const float rounded = std::round(divided);

            const float clamped = std::clamp(rounded, -127.0f, 127.0f);

            q.data[i * q.ld + j] = static_cast<std::int8_t>(clamped);
        }
    }

    return Status{};
}

Status combine_scales(float scale_x, float scale_w, float* scale_xw) noexcept {
	if(scale_xw == nullptr){
        return Status{
            ErrorCode::kInvalidArgument,
            0,
            "quant.combine.null"
        };
    }

    if(!std::isfinite(scale_x) || !std::isfinite(scale_w) || scale_x <= 0.0f || scale_w <= 0.0f){
        return Status{
            ErrorCode::kInvalidScale,
            0,
            "quant.combine.input"
        };
    }

    const float result = scale_x * scale_w;

    if(!std::isfinite(result) || result <= 0.0f){
        return Status{
            ErrorCode::kInvalidScale,
            0,
            "quant.combine.result"
        };
    }

    *scale_xw = result;

    return Status{};
}

Status dequantize(const ConstI32View& acc, float scale_xw, const F32View& y) noexcept {
	Status st = check_view(acc, "quant.dequantize.acc");

    if(!st.ok()){
        return st;
    }

    st = check_view(y, "quant.dequantize.y");

    if(!st.ok()){
        return st;
    }

    if(acc.rows != y.rows || acc.cols != y.cols){
        return Status{
            ErrorCode::kInvalidShape,
            0,
            "quant.dequantize.shape"
        };
    }

    if(!std::isfinite(scale_xw) || scale_xw <= 0.0f){
        return Status{
            ErrorCode::kInvalidScale,
            0,
            "quant.dequantize.scale"
        };
    }

    for(std::size_t i = 0; i < acc.rows; i++){
        for(std::size_t j = 0; j < acc.cols; j++){
            const float value = static_cast<float>(acc.data[i * acc.ld + j]) * scale_xw;

            if(!std::isfinite(value)){
                return Status{
                    ErrorCode::kNonFiniteOutput,
                    0,
                    "quant.dequantize.nonfinite"
                };
            }

            y.data[i * y.ld + j] = value;
        }
    }

    return Status{};
}

Status validate_k_bound(std::size_t k) noexcept {
	if(k > kMaxKForInt32){
        return Status{
            ErrorCode::kRangeViolation,
            0,
            "quant.k.bound"
        };
    }

    return Status{};
}

Status validate_symmetric_int8(const ConstI8View& q) noexcept {
	Status st = check_view(q, "quant.validate_i8.view");

    if(!st.ok()){
        return st;
    }

    for(std::size_t i = 0; i < q.rows; i++) {
        for(std::size_t j = 0; j < q.cols; j++) {
            if(q.data[i * q.ld + j] == static_cast<std::int8_t>(-128)){
                return Status{
                    ErrorCode::kRangeViolation,
                    0,
                    "quant.validate_i8.minus128"
                };
            }
        }
    }

    return Status{};
}

}  // namespace cpulp
