// include/cpulp/linear_operator.hpp — FP32 / W8A8 operator (02 C5). Owner: A (WP-A3).
#pragma once

#include <cstdint>

#include "cpulp/executor.hpp"
#include "cpulp/quantization.hpp"

namespace cpulp {

// ---- W8A8 one-time preparation (setup) ----
struct W8A8PreparedWeights {
  Matrix<std::int8_t> wq;        // K x N, ld = N (contiguous)
  float scale_w = 0.0f;          // per-tensor scale of the full W
  std::uint64_t w_hash = 0;      // content hash of the source FP32 W
};
// Validate W finite and K bound -> compute scale_w -> allocate and quantize wq.
Status prepare_w8a8_weights(const ConstF32View& w, W8A8PreparedWeights* out) noexcept;

// ---- W8A8 reusable workspace (setup: allocate + first-touch) ----
struct W8A8Workspace {
  Matrix<std::int8_t> xq;        // M x K
  Matrix<std::int32_t> acc;      // M x N
};
Status make_w8a8_workspace(const Shape& shape, W8A8Workspace* out) noexcept;

struct OperatorCallInfo {
  float scale_x = 0.0f;          // recomputed activation scale (0 on the FP32 path)
  float scale_xw = 0.0f;         // float(scale_x * scale_w)
  ExecutionInfo exec;
};

// ---- operator_preallocated_v1 body (the benchmark wraps the timer around it) ----
// Errors (02 C5): metadata errors the operator checks itself (shape, plan, aliasing, executor
// capacity) leave y and the workspace unchanged. Any error returned by executor.run() (incl. not
// started, stopped, wrong thread, busy) leaves FP32 y / the W8A8 workspace invalid, because
// zeroing already ran. W8A8 dequantize may return kNonFiniteOutput (03 §3.5).
// FP32: zero_logical(y) -> run(make_fp32_job)
Status linear_fp32(const ConstF32View& x, const ConstF32View& w, const F32View& y,
                   const PartitionPlan& plan, Executor& executor,
                   OperatorCallInfo* info) noexcept;

// W8A8: zero(acc) -> full-X scale scan (incl. finite check) -> quantize(X->xq)
//       -> run(make_i8_job) -> combine_scales -> dequantize(acc->y)
Status linear_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights,
                   const F32View& y, W8A8Workspace& workspace,
                   const PartitionPlan& plan, Executor& executor,
                   OperatorCallInfo* info) noexcept;

// ---- untimed preparation for compute_prequantized_v1 ----
Status prepare_compute_fp32(const F32View& y) noexcept;                // zero y
Status prepare_compute_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights,
                            W8A8Workspace& workspace, float* scale_x) noexcept; // zero acc + quantize X

}  // namespace cpulp
