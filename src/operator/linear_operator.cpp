// src/operator/linear_operator.cpp — WP-A3 (owner A). SKELETON: every function is a stub.
// Serial order (03 §6): FP32 zero(Y) -> run; W8A8 zero(Acc) -> scan -> quantize -> run
// -> combine_scales -> dequantize. Trace points per 05 §6 are added with the implementation.
#include "cpulp/linear_operator.hpp"

namespace cpulp {

Status prepare_w8a8_weights(const ConstF32View&, W8A8PreparedWeights*) noexcept {
  CPULP_STATUS_STUB("WP-A3 prepare_w8a8_weights");
}

Status make_w8a8_workspace(const Shape&, W8A8Workspace*) noexcept {
  CPULP_STATUS_STUB("WP-A3 make_w8a8_workspace");
}

Status linear_fp32(const ConstF32View&, const ConstF32View&, const F32View&,
                   const PartitionPlan&, Executor&, OperatorCallInfo*) noexcept {
  CPULP_STATUS_STUB("WP-A3 linear_fp32");
}

Status linear_w8a8(const ConstF32View&, const W8A8PreparedWeights&, const F32View&,
                   W8A8Workspace&, const PartitionPlan&, Executor&,
                   OperatorCallInfo*) noexcept {
  CPULP_STATUS_STUB("WP-A3 linear_w8a8");
}

Status prepare_compute_fp32(const F32View&) noexcept {
  CPULP_STATUS_STUB("WP-A3 prepare_compute_fp32");
}

Status prepare_compute_w8a8(const ConstF32View&, const W8A8PreparedWeights&, W8A8Workspace&,
                            float*) noexcept {
  CPULP_STATUS_STUB("WP-A3 prepare_compute_w8a8");
}

}  // namespace cpulp
