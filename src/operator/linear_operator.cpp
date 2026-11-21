#include "cpulp/linear_operator.hpp"
#include "core/trace.hpp"

#include <utility>

namespace cpulp {

Status prepare_w8a8_weights(const ConstF32View& w, W8A8PreparedWeights* out) noexcept {
    if(out == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "prepare_weights.out"};
    }

    if(w.data == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "prepare_weights.data"};
    }

    if(w.rows == 0 || w.cols == 0){
        return Status{ErrorCode::kInvalidShape, 0, "prepare_weights.shape"};
    }

    if(w.ld < w.cols){
        return Status{ErrorCode::kInvalidStride, 0, "prepare_weights.ld"};
    }

    Status status = validate_k_bound(w.rows);
    if(!status.ok()){
        return status;
    }

    std::size_t extent = 0;
    status = required_extent(w.rows, w.cols, w.ld, &extent);
    if(!status.ok()){
        return status;
    }

    if(!out->wq.empty()){
        return Status{ErrorCode::kInvalidArgument, 0, "prepare_weights.nonempty"};
    }

    float scale_w = 0.0f;

    CPULP_TRACE("weight_prep");

    status = compute_symmetric_scale(w, &scale_w);
    if(!status.ok()){
        return status;
    }

    Matrix<std::int8_t> wq;

    status = Matrix<std::int8_t>::allocate(
        w.rows, w.cols, w.cols, &wq
    );
    if(!status.ok()){
        return status;
    }

    status = quantize_symmetric(w, scale_w, wq.view());
    if(!status.ok()){
        return status;
    }

    out->wq = std::move(wq);
    out->scale_w = scale_w;

    return Status{};
}

Status make_w8a8_workspace(const Shape& shape, W8A8Workspace* out) noexcept {
    if(out == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "make_workspace.out"};
    }

    if(shape.m == 0 || shape.k == 0 || shape.n == 0){
        return Status{ErrorCode::kInvalidShape, 0, "make_workspace.shape"};
    }

    Status status = validate_k_bound(shape.k);
    if(!status.ok()){
        return status;
    }

    if(!out->xq.empty() || !out->acc.empty()){
        return Status{ErrorCode::kInvalidArgument, 0, "make_workspace.nonempty"};
    }

    Matrix<std::int8_t> xq;
    Matrix<std::int32_t> acc;

    status = Matrix<std::int8_t>::allocate(
        shape.m, shape.k, shape.k, &xq
    );
    if(!status.ok()){
        return status;
    }

    status = Matrix<std::int32_t>::allocate(
        shape.m, shape.n, shape.n, &acc
    );
    if(!status.ok()){
        return status;
    }

    zero_logical(xq.view());
    zero_logical(acc.view());

    out->xq = std::move(xq);
    out->acc = std::move(acc);

    return Status{};
}

Status linear_fp32(const ConstF32View& x, const ConstF32View& w, const F32View& y, const PartitionPlan& plan, Executor& executor, OperatorCallInfo* info) noexcept {
    if(info == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "linear_fp32.info"};
    }

    Shape shape{};
    Status status = validate_gemm_fp32(x, w, y, &shape);
    if(!status.ok()){
        return status;
    }

    if(plan.shape.m != shape.m ||
       plan.shape.k != shape.k ||
       plan.shape.n != shape.n){
        return Status{ErrorCode::kInvalidPlan, 0, "linear_fp32.plan_shape"};
    }

    status = validate_plan(plan);
    if(!status.ok()){
        return status;
    }

    if(plan.active_p > executor.capacity()){
        return Status{ErrorCode::kInvalidPlan, 0, "linear_fp32.capacity"};
    }

    *info = OperatorCallInfo{};

    CPULP_TRACE("zero_begin");
    zero_logical(y);
    CPULP_TRACE("zero_end");

    Fp32RegionArgs args{x, w, y};
    ComputeJob job = make_fp32_job(&args, &plan);

    return executor.run(job, &info->exec);
}

Status linear_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights, const F32View& y, W8A8Workspace& workspace, const PartitionPlan& plan, Executor& executor, OperatorCallInfo* info) noexcept {
    if(info == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "linear_w8a8.info"};
    }

    const auto wq = weights.wq.view();
    const auto xq = workspace.xq.view();
    const auto acc = workspace.acc.view();

    Shape shape{};
    Status status = validate_gemm_i8(as_const(xq), wq, acc, &shape);
    if(!status.ok()){
        return status;
    }

    if(x.data == nullptr || y.data == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "linear_w8a8.data"};
    }

    if(x.rows != shape.m || x.cols != shape.k ||
       y.rows != shape.m || y.cols != shape.n){
        return Status{ErrorCode::kInvalidShape, 0, "linear_w8a8.shape"};
    }

    std::size_t extent = 0;

    status = required_extent(x.rows, x.cols, x.ld, &extent);
    if(!status.ok()){
        return status;
    }

    status = required_extent(y.rows, y.cols, y.ld, &extent);
    if(!status.ok()){
        return status;
    }

    status = validate_k_bound(shape.k);
    if(!status.ok()){
        return status;
    }

    if(plan.shape.m != shape.m ||
       plan.shape.k != shape.k ||
       plan.shape.n != shape.n){
        return Status{ErrorCode::kInvalidPlan, 0, "linear_w8a8.plan_shape"};
    }

    status = validate_plan(plan);
    if(!status.ok()){
        return status;
    }

    if(plan.active_p > executor.capacity()){
        return Status{ErrorCode::kInvalidPlan, 0, "linear_w8a8.capacity"};
    }

    ByteRange xr{};
    ByteRange yr{};
    ByteRange xqr{};
    ByteRange wqr{};
    ByteRange accr{};

    status = view_byte_range(x, &xr);
    if(!status.ok()){
        return status;
    }

    status = view_byte_range(y, &yr);
    if(!status.ok()){
        return status;
    }

    status = view_byte_range(xq, &xqr);
    if(!status.ok()){
        return status;
    }

    status = view_byte_range(wq, &wqr);
    if(!status.ok()){
        return status;
    }

    status = view_byte_range(acc, &accr);
    if(!status.ok()){
        return status;
    }

    if(ranges_overlap(xr, yr) ||
       ranges_overlap(xr, xqr) ||
       ranges_overlap(xr, accr) ||
       ranges_overlap(yr, wqr) ||
       ranges_overlap(yr, xqr) ||
       ranges_overlap(yr, accr) ||
       ranges_overlap(xqr, wqr)){
        return Status{ErrorCode::kAliasing, 0, "linear_w8a8.aliasing"};
    }

    *info = OperatorCallInfo{};

    CPULP_TRACE("zero_begin");
    zero_logical(acc);
    CPULP_TRACE("zero_end");

    float sx = 0.0f;

    CPULP_TRACE("scan_begin");
    status = compute_symmetric_scale(x, &sx);
    CPULP_TRACE("scan_end");

    if(!status.ok()){
        return status;
    }

    CPULP_TRACE("quantize_begin");
    status = quantize_symmetric(x, sx, xq);
    CPULP_TRACE("quantize_end");

    if(!status.ok()){
        return status;
    }

    info->scale_x = sx;

    I8RegionArgs args{as_const(xq), wq, acc};
    ComputeJob job = make_i8_job(&args, &plan);

    status = executor.run(job, &info->exec);
    if(!status.ok()){
        return status;
    }

    float sxw = 0.0f;

    status = combine_scales(sx, weights.scale_w, &sxw);
    if(!status.ok()){
        return status;
    }

    info->scale_xw = sxw;

    CPULP_TRACE("dequant_begin");
    status = dequantize(as_const(acc), sxw, y);
    CPULP_TRACE("dequant_end");

    return status;
}

Status prepare_compute_fp32(const F32View& y) noexcept {
    if(y.data == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "prepare_compute_fp32.data"};
    }

    if(y.rows == 0 || y.cols == 0){
        return Status{ErrorCode::kInvalidShape, 0, "prepare_compute_fp32.shape"};
    }

    if(y.ld < y.cols){
        return Status{ErrorCode::kInvalidStride, 0, "prepare_compute_fp32.ld"};
    }

    std::size_t extent = 0;
    Status status = required_extent(y.rows, y.cols, y.ld, &extent);
    if(!status.ok()){
        return status;
    }

    CPULP_TRACE("zero_begin");
    zero_logical(y);
    CPULP_TRACE("zero_end");

    return Status{};
}

Status prepare_compute_w8a8(const ConstF32View& x, const W8A8PreparedWeights& weights, W8A8Workspace& workspace, float* scale_x) noexcept {
    if(scale_x == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "prepare_compute_w8a8.scale_x"};
    }

    if(x.data == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "prepare_compute_w8a8.data"};
    }

    if(x.rows == 0 || x.cols == 0){
        return Status{ErrorCode::kInvalidShape, 0, "prepare_compute_w8a8.shape"};
    }

    if(x.ld < x.cols){
        return Status{ErrorCode::kInvalidStride, 0, "prepare_compute_w8a8.ld"};
    }

    std::size_t extent = 0;
    Status status = required_extent(x.rows, x.cols, x.ld, &extent);
    if(!status.ok()){
        return status;
    }

    const auto wq = weights.wq.view();
    const auto xq = workspace.xq.view();
    const auto acc = workspace.acc.view();

    if(xq.rows != x.rows || xq.cols != x.cols ||
       wq.rows != x.cols ||
       acc.rows != x.rows || acc.cols != wq.cols){
        return Status{ErrorCode::kInvalidShape, 0, "prepare_compute_w8a8.workspace"};
    }

    Shape shape{};
    status = validate_gemm_i8(as_const(xq), wq, acc, &shape);
    if(!status.ok()){
        return status;
    }

    status = validate_k_bound(shape.k);
    if(!status.ok()){
        return status;
    }

    CPULP_TRACE("zero_begin");
    zero_logical(acc);
    CPULP_TRACE("zero_end");

    float sx = 0.0f;

    CPULP_TRACE("scan_begin");
    status = compute_symmetric_scale(x, &sx);
    CPULP_TRACE("scan_end");

    if(!status.ok()){
        return status;
    }

    CPULP_TRACE("quantize_begin");
    status = quantize_symmetric(x, sx, xq);
    CPULP_TRACE("quantize_end");

    if(!status.ok()){
        return status;
    }

    *scale_x = sx;

    return Status{};
}

}  // namespace cpulp
