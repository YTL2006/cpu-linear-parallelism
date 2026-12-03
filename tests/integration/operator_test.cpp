// tests/integration/operator_test.cpp
// E0-I-OPF32-01 .. E0-I-OPW8-05
// Owner: A (WP-A3).

#include "test_harness.hpp"
#include "cpulp/linear_operator.hpp"
#include "cpulp/kernel_i8.hpp"
#include "guarded_matrix.hpp"
#include "deterministic_rng.hpp"
#include "scope_trace.hpp"
#include "int64_gemm.hpp"
#include "quant_reference.hpp"
#include "bench/cleanup_guard.hpp"
#include "fp64_gemm.hpp"
#include "fp32_tolerance.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace cpulp;
using cpulp::test::GuardedMatrix;

namespace {

// ============================================================
// Common test helpers
// ============================================================

bool checked(Status st) {
    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);
    return st.ok();
}

bool same_bits(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

template<typename T>
void fill_logical(const MatrixView<T>& v, T value) {
    for(std::size_t i = 0; i < v.rows; i++){
        for(std::size_t j = 0; j < v.cols; j++){
            v.data[i*v.ld+j] = value;
        }
    }
}

// Only used for owned buffers with rows*ld capacity.
template<typename T>
std::vector<unsigned char> snapshot(
    const MatrixView<const T>& v
) {
    std::vector<unsigned char> bytes(
        v.rows*v.ld*sizeof(T)
    );

    std::memcpy(
        bytes.data(),
        v.data,
        bytes.size()
    );

    return bytes;
}

template<typename T>
void check_unchanged(
    const MatrixView<const T>& v,
    const std::vector<unsigned char>& before
) {
    const std::size_t bytes =
        v.rows*v.ld*sizeof(T);

    CPULP_CHECK(before.size() == bytes);

    if(before.size() != bytes) return;

    CPULP_CHECK(
        std::memcmp(
            v.data,
            before.data(),
            bytes
        ) == 0
    );
}

template<typename T>
bool same_layout(
    const MatrixView<T>& a,
    const MatrixView<T>& b
) {
    return a.data == b.data &&
           a.rows == b.rows &&
           a.cols == b.cols &&
           a.ld == b.ld;
}

const char* executor_name(ExecutorKind kind) {
    switch(kind){
        case ExecutorKind::kDirect: return "Direct";
        case ExecutorKind::kSpawn: return "Spawn";
        case ExecutorKind::kPool: return "Pool";
    }

    return "Unknown";
}

const char* partition_name(PartitionKind kind) {
    switch(kind){
        case PartitionKind::kNone: return "none";
        case PartitionKind::kM: return "M";
        case PartitionKind::kN: return "N";
    }

    return "Unknown";
}

// ============================================================
// Executor lifecycle
// ============================================================

template<typename Fn>
void with_executor(
    const Shape& shape,
    ExecutorKind kind,
    PartitionKind partition,
    std::size_t p,
    Fn fn
) {
    CpuSet original{};

    if(!checked(
        get_current_thread_affinity(&original)
    )) return;

    CpuMap map{};

    for(int cpu = 0;
        cpu < CPU_SETSIZE && map.size < p;
        cpu++){
        if(CPU_ISSET(cpu, &original.bits)){
            map.cpu[map.size++] = cpu;
        }
    }

    if(map.size < p){
        test::note(
            std::string("NOT_RUN parameter: ") +
            executor_name(kind) +
            " partition=" +
            partition_name(partition) +
            " P=" + std::to_string(p) +
            " shape=(" +
            std::to_string(shape.m) + "," +
            std::to_string(shape.k) + "," +
            std::to_string(shape.n) + ")" +
            " insufficient allowed CPUs"
        );

        if(map.size == 0){
            CPULP_CHECK(false);
        }

        return;
    }

    PartitionPlan plan{};

    if(!checked(
        make_plan(shape, partition, p, &plan)
    )) return;

    if(!checked(validate_plan(plan))) return;

    std::size_t expected_active = p;

    if(partition == PartitionKind::kM){
        expected_active = std::min(p, shape.m);
    } else if(partition == PartitionKind::kN){
        expected_active = std::min(p, shape.n);
    }

    CPULP_CHECK(plan.requested_p == p);
    CPULP_CHECK(plan.active_p == expected_active);

    CallerPlacement placement{};
    std::unique_ptr<Executor> executor;

    // Test buffers are owned by the fixture.
    // CleanupGuard handles executor and caller placement.
    std::unique_ptr<int> unused;

    bench::CleanupGuard<int> cleanup{
        placement, executor, unused
    };

    if(!checked(
        placement.acquire(map, p)
    )) return;

    if(!checked(
        make_executor(
            ExecutorConfig{
                kind,
                p,
                AffinityPolicy::kPinAndVerify
            },
            &executor
        )
    )) return;

    if(!checked(
        executor->start(placement)
    )) return;

    fn(plan, *executor);

    CPULP_CHECK_OK(cleanup.finish());

    CpuSet restored{};

    Status st = get_current_thread_affinity(
        &restored
    );

    CPULP_CHECK_OK(st);

    CPULP_CHECK(
        st.ok() &&
        CPU_EQUAL(
            &original.bits,
            &restored.bits
        )
    );
}

template<typename Fn>
void for_each_treatment(
    const Shape& shape,
    Fn fn
) {
    // Direct1 baseline.
    with_executor(
        shape,
        ExecutorKind::kDirect,
        PartitionKind::kNone,
        1,
        fn
    );

    for(PartitionKind partition : {
        PartitionKind::kM,
        PartitionKind::kN
    }){
        // Direct with a single M/N region.
        with_executor(
            shape,
            ExecutorKind::kDirect,
            partition,
            1,
            fn
        );

        for(ExecutorKind kind : {
            ExecutorKind::kSpawn,
            ExecutorKind::kPool
        }){
            for(std::size_t p : {
                1u, 2u, 3u, 4u, 8u
            }){
                with_executor(
                    shape,
                    kind,
                    partition,
                    p,
                    fn
                );
            }
        }
    }
}

void check_execution_info(
    const ExecutionInfo& info,
    const PartitionPlan& plan,
    ExecutorKind kind
) {
    CPULP_CHECK(info.status.ok());
    CPULP_CHECK(info.cleanup_status.ok());

    CPULP_CHECK(
        info.requested_p == plan.requested_p
    );

    CPULP_CHECK(
        info.active_p == plan.active_p
    );

    const std::size_t expected_threads =
        kind == ExecutorKind::kSpawn
            ? plan.active_p - 1
            : 0;

    CPULP_CHECK(
        info.threads_created == expected_threads
    );

    CPULP_CHECK(
        info.threads_joined == expected_threads
    );
}

// ============================================================
// Independent W8A8 reference pipeline
// ============================================================

struct W8Reference {
    float sx = 0.0f;
    float sw = 0.0f;

    std::vector<std::int8_t> xq;
    std::vector<std::int8_t> wq;
    std::vector<std::int64_t> acc;
    std::vector<float> y;
};

bool build_w8_reference(
    const ConstF32View& x,
    const ConstF32View& w,
    W8Reference& ref
) {
    using namespace cpulp::reference;

    const std::size_t M = x.rows;
    const std::size_t K = x.cols;
    const std::size_t N = w.cols;

    ref.xq.resize(M*K);
    ref.wq.resize(K*N);
    ref.acc.resize(M*N);
    ref.y.resize(M*N);

    if(!checked(
        reference_symmetric_scale(x, &ref.sx)
    )) return false;

    if(!checked(
        reference_symmetric_scale(w, &ref.sw)
    )) return false;

    if(!checked(
        reference_quantize(
            x,
            ref.sx,
            I8View{ref.xq.data(), M, K, K}
        )
    )) return false;

    if(!checked(
        reference_quantize(
            w,
            ref.sw,
            I8View{ref.wq.data(), K, N, N}
        )
    )) return false;

    if(!checked(
        int64_gemm_reference(
            ConstI8View{
                ref.xq.data(), M, K, K
            },
            ConstI8View{
                ref.wq.data(), K, N, N
            },
            ref.acc.data(),
            N
        )
    )) return false;

    if(!checked(
        reference_dequantize(
            ref.acc.data(),
            N,
            ref.sx,
            ref.sw,
            F32View{ref.y.data(), M, N, N}
        )
    )) return false;

    return true;
}

// ============================================================
// W8A8 operator / compute correctness fixture
// ============================================================

void verify_w8_fixture(
    const Shape& shape,
    bool padded,
    bool compute_only,
    bool dirty_acc
) {
    const std::size_t M = shape.m;
    const std::size_t K = shape.k;
    const std::size_t N = shape.n;

    const std::size_t ldx = K + (padded ? 5 : 0);
    const std::size_t ldw = N + (padded ? 7 : 0);
    const std::size_t ldy = N + (padded ? 9 : 0);

    const float nan =
        std::numeric_limits<float>::quiet_NaN();

    GuardedMatrix<float> x(M, K, ldx, nan);
    GuardedMatrix<float> w(K, N, ldw, nan);
    GuardedMatrix<float> y(M, N, ldy, nan);

    test::DeterministicRng rng(20261129);

    rng.fill(x.view());
    rng.fill(w.view());

    const auto original_x = snapshot(x.cview());
    const auto original_w = snapshot(w.cview());

    // Independent reference pipeline (WP-B4).
    W8Reference ref{};

    if(!build_w8_reference(
        x.cview(), w.cview(), ref
    )) return;

    // Production weight preparation.
    W8A8PreparedWeights weights{};

    if(!checked(
        prepare_w8a8_weights(
            w.cview(), &weights
        )
    )) return;

    CPULP_CHECK(
        same_bits(weights.scale_w, ref.sw)
    );

    const auto wq = weights.wq.view();

    const bool valid_wq =
        wq.data != nullptr &&
        wq.rows == K &&
        wq.cols == N &&
        wq.ld == N;

    CPULP_CHECK(valid_wq);

    if(!valid_wq) return;

    for(std::size_t i = 0; i < K; i++){
        for(std::size_t j = 0; j < N; j++){
            CPULP_CHECK(
                wq.data[i*wq.ld+j] ==
                ref.wq[i*N+j]
            );
        }
    }

    const auto original_wq = snapshot(
        as_const(wq)
    );

    // Production reusable workspace.
    W8A8Workspace ws{};

    if(!padded){
        if(!checked(
            make_w8a8_workspace(shape, &ws)
        )) return;
    } else {
        // Manually construct padded workspace.
        if(!checked(
            Matrix<std::int8_t>::allocate(
                M, K, K+3, &ws.xq
            )
        )) return;

        if(!checked(
            Matrix<std::int32_t>::allocate(
                M, N, N+5, &ws.acc
            )
        )) return;
    }

    const auto xq = ws.xq.view();
    const auto acc = ws.acc.view();

    const bool valid_workspace =
        xq.data != nullptr &&
        acc.data != nullptr &&
        xq.rows == M &&
        xq.cols == K &&
        xq.ld == K + (padded ? 3 : 0) &&
        acc.rows == M &&
        acc.cols == N &&
        acc.ld == N + (padded ? 5 : 0);

    CPULP_CHECK(valid_workspace);

    if(!valid_workspace) return;

    constexpr std::int8_t xq_sentinel = -128;
    constexpr std::int32_t acc_sentinel =
        0x12345678;

    if(padded){
        std::fill_n(
            xq.data,
            ws.xq.capacity_elements(),
            xq_sentinel
        );

        std::fill_n(
            acc.data,
            ws.acc.capacity_elements(),
            acc_sentinel
        );
    }

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            const int repeats = dirty_acc ? 3 : 1;

            for(int rep = 0; rep < repeats; rep++){
                fill_logical(y.view(), nan);

                fill_logical(
                    xq,
                    static_cast<std::int8_t>(-99)
                );

                fill_logical(
                    acc,
                    dirty_acc
                        ? static_cast<std::int32_t>(
                              12345 + rep
                          )
                        : std::int32_t{0}
                );

                const auto before_y = snapshot(
                    y.cview()
                );

                OperatorCallInfo info{};

                if(compute_only){
                    if(!checked(
                        prepare_compute_w8a8(
                            x.cview(),
                            weights,
                            ws,
                            &info.scale_x
                        )
                    )) return;

                    // Check workspace ownership before
                    // accessing the saved views.
                    const bool stable =
                        same_layout(
                            ws.xq.view(), xq
                        ) &&
                        same_layout(
                            ws.acc.view(), acc
                        );

                    CPULP_CHECK(stable);

                    if(!stable) return;

                    // Compute preparation must clear acc.
                    for(std::size_t i = 0; i < M; i++){
                        for(std::size_t j = 0; j < N; j++){
                            CPULP_CHECK(
                                acc.data[i*acc.ld+j] == 0
                            );
                        }
                    }

                    I8RegionArgs args{
                        as_const(xq),
                        as_const(wq),
                        acc
                    };

                    const ComputeJob job =
                        make_i8_job(&args, &plan);

                    if(!checked(
                        executor.run(
                            job, &info.exec
                        )
                    )) return;

                    // Compute scope must not write Y.
                    check_unchanged(
                        y.cview(), before_y
                    );
                } else {
                    if(!checked(
                        linear_w8a8(
                            x.cview(),
                            weights,
                            y.view(),
                            ws,
                            plan,
                            executor,
                            &info
                        )
                    )) return;

                    CPULP_CHECK(
                        same_bits(
                            info.scale_xw,
                            ref.sx*ref.sw
                        )
                    );
                }

                // No workspace reallocation.
                const bool stable =
                    same_layout(ws.xq.view(), xq) &&
                    same_layout(ws.acc.view(), acc) &&
                    same_layout(weights.wq.view(), wq);

                CPULP_CHECK(stable);

                if(!stable) return;

                // Activation and weight scales.
                CPULP_CHECK(
                    same_bits(info.scale_x, ref.sx)
                );

                CPULP_CHECK(
                    same_bits(weights.scale_w, ref.sw)
                );

                check_execution_info(
                    info.exec,
                    plan,
                    executor.kind()
                );

                // Exact quantized activation.
                for(std::size_t i = 0; i < M; i++){
                    for(std::size_t k = 0; k < K; k++){
                        CPULP_CHECK(
                            xq.data[i*xq.ld+k] ==
                            ref.xq[i*K+k]
                        );
                    }
                }

                // Exact INT32 accumulator.
                // Bitwise FP32 output when applicable.
                for(std::size_t i = 0; i < M; i++){
                    for(std::size_t j = 0; j < N; j++){
                        CPULP_CHECK(
                            static_cast<std::int64_t>(
                                acc.data[i*acc.ld+j]
                            ) == ref.acc[i*N+j]
                        );

                        if(!compute_only){
                            CPULP_CHECK(
                                std::isfinite(y.at(i, j))
                            );

                            CPULP_CHECK(
                                std::isfinite(
                                    ref.y[i*N+j]
                                )
                            );

                            CPULP_CHECK(
                                same_bits(
                                    y.at(i, j),
                                    ref.y[i*N+j]
                                )
                            );
                        }
                    }
                }

                // Original inputs and prepared weights
                // must remain unchanged.
                check_unchanged(
                    x.cview(), original_x
                );

                check_unchanged(
                    w.cview(), original_w
                );

                check_unchanged(
                    as_const(weights.wq.view()),
                    original_wq
                );

                // Padded workspace sentinels.
                if(padded){
                    for(std::size_t i = 0; i < M; i++){
                        for(std::size_t j = K;
                            j < xq.ld; j++){
                            CPULP_CHECK(
                                xq.data[i*xq.ld+j] ==
                                xq_sentinel
                            );
                        }

                        for(std::size_t j = N;
                            j < acc.ld; j++){
                            CPULP_CHECK(
                                acc.data[i*acc.ld+j] ==
                                acc_sentinel
                            );
                        }
                    }
                }

                CPULP_CHECK(x.intact());
                CPULP_CHECK(w.intact());
                CPULP_CHECK(y.intact());
            }
        }
    );
}

// ============================================================
// OPW8-05: non-finite activation
// ============================================================

void verify_nonfinite_activation() {
    const Shape shape{3, 5, 7};

    const float nan =
        std::numeric_limits<float>::quiet_NaN();

    const float inf =
        std::numeric_limits<float>::infinity();

    GuardedMatrix<float> x(3, 5, 8, nan);
    GuardedMatrix<float> w(5, 7, 10, nan);
    GuardedMatrix<float> y(3, 7, 12, nan);

    test::DeterministicRng rng(20261130);

    rng.fill(w.view());

    const auto original_w = snapshot(w.cview());

    W8A8PreparedWeights weights{};
    W8A8Workspace ws{};

    if(!checked(
        prepare_w8a8_weights(
            w.cview(), &weights
        )
    )) return;

    if(!checked(
        make_w8a8_workspace(shape, &ws)
    )) return;

    const auto xq = ws.xq.view();
    const auto acc = ws.acc.view();

    const auto original_wq = snapshot(
        as_const(weights.wq.view())
    );

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            for(float bad : {nan, inf, -inf}){
                fill_logical(x.view(), 0.25f);

                // Last logical element:
                // scale scan must inspect all of X.
                x.at(2, 4) = bad;

                fill_logical(y.view(), 77.0f);

                fill_logical(
                    xq,
                    static_cast<std::int8_t>(42)
                );

                fill_logical(
                    acc,
                    static_cast<std::int32_t>(12345)
                );

                const auto before_x = snapshot(
                    x.cview()
                );

                const auto before_xq = snapshot(
                    as_const(xq)
                );

                const auto before_y = snapshot(
                    y.cview()
                );

                test::ScopeTraceRecorder trace;

                trace.reset();

                OperatorCallInfo info{};

                const Status st = linear_w8a8(
                    x.cview(),
                    weights,
                    y.view(),
                    ws,
                    plan,
                    executor,
                    &info
                );

                CPULP_EXPECT_CODE(
                    st,
                    ErrorCode::kNonFiniteInput
                );

                const bool stable =
                    same_layout(ws.xq.view(), xq) &&
                    same_layout(ws.acc.view(), acc);

                CPULP_CHECK(stable);

                if(!stable) return;

                // Quantization must not have run.
                check_unchanged(
                    as_const(xq), before_xq
                );

                // Dequantization must not have run.
                check_unchanged(
                    y.cview(), before_y
                );

                // Inputs and prepared weights unchanged.
                check_unchanged(
                    x.cview(), before_x
                );

                check_unchanged(
                    w.cview(), original_w
                );

                check_unchanged(
                    as_const(weights.wq.view()),
                    original_wq
                );

                // Acc must already have been cleared.
                for(std::size_t i = 0;
                    i < acc.rows; i++){
                    for(std::size_t j = 0;
                        j < acc.cols; j++){
                        CPULP_CHECK(
                            acc.data[i*acc.ld+j] == 0
                        );
                    }
                }

                if(trace.enabled()){
                    CPULP_CHECK(!trace.overflowed());

                    CPULP_CHECK(
                        trace.count("zero_begin") == 1
                    );

                    CPULP_CHECK(
                        trace.count("zero_end") == 1
                    );

                    CPULP_CHECK(
                        trace.count("scan_begin") == 1
                    );

                    CPULP_CHECK(
                        trace.count("scan_end") == 1
                    );

                    CPULP_CHECK(
                        trace.count("quantize_begin") == 0
                    );

                    CPULP_CHECK(
                        trace.count("dispatch") == 0
                    );

                    CPULP_CHECK(
                        trace.count("dequant_begin") == 0
                    );

                    CPULP_CHECK(
                        trace.index_of("zero_end") <
                        trace.index_of("scan_begin")
                    );
                }

                CPULP_CHECK(x.intact());
                CPULP_CHECK(w.intact());
                CPULP_CHECK(y.intact());
            }

            // Positive control:
            // recover using the same executor.
            fill_logical(x.view(), 0.25f);
            fill_logical(y.view(), nan);

            OperatorCallInfo info{};

            if(!checked(
                linear_w8a8(
                    x.cview(),
                    weights,
                    y.view(),
                    ws,
                    plan,
                    executor,
                    &info
                )
            )) return;

            check_execution_info(
                info.exec,
                plan,
                executor.kind()
            );

            for(std::size_t i = 0; i < shape.m; i++){
                for(std::size_t j = 0; j < shape.n; j++){
                    CPULP_CHECK(
                        std::isfinite(y.at(i, j))
                    );
                }
            }

            CPULP_CHECK(y.intact());
        }
    );
}

// ============================================================
// OPW8-05: finite scales but non-finite output
// ============================================================

void verify_dequant_overflow() {
    const Shape shape{1, 1, 1};

    const float nan =
        std::numeric_limits<float>::quiet_NaN();

    GuardedMatrix<float> x(1, 1, 3, nan);
    GuardedMatrix<float> w(1, 1, 3, nan);
    GuardedMatrix<float> y(1, 1, 3, nan);

    x.at(0, 0) = 0x1p+65f;
    w.at(0, 0) = 0x1p+65f;

    W8A8PreparedWeights weights{};
    W8A8Workspace ws{};

    if(!checked(
        prepare_w8a8_weights(
            w.cview(), &weights
        )
    )) return;

    if(!checked(
        make_w8a8_workspace(shape, &ws)
    )) return;

    CPULP_CHECK(
        same_bits(
            weights.scale_w,
            0x1.020408p+58f
        )
    );

    CPULP_CHECK(
        weights.wq.view().data[0] == 127
    );

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            fill_logical(y.view(), 77.0f);

            test::ScopeTraceRecorder trace;

            trace.reset();

            OperatorCallInfo info{};

            const Status st = linear_w8a8(
                x.cview(),
                weights,
                y.view(),
                ws,
                plan,
                executor,
                &info
            );

            CPULP_EXPECT_CODE(
                st,
                ErrorCode::kNonFiniteOutput
            );

            // Activation scale calculation succeeded.
            CPULP_CHECK(
                same_bits(
                    info.scale_x,
                    0x1.020408p+58f
                )
            );

            // Combined scale remains finite.
            CPULP_CHECK(
                std::isfinite(info.scale_xw)
            );

            CPULP_CHECK(info.scale_xw > 0.0f);

            CPULP_CHECK(
                same_bits(
                    info.scale_xw,
                    0x1.040c2p+116f
                )
            );

            CPULP_CHECK(
                ws.xq.view().data[0] == 127
            );

            CPULP_CHECK(
                ws.acc.view().data[0] == 16129
            );

            // GEMM itself completed successfully.
            check_execution_info(
                info.exec,
                plan,
                executor.kind()
            );

            if(trace.enabled()){
                CPULP_CHECK(!trace.overflowed());

                CPULP_CHECK(
                    trace.count("quantize_begin") == 1
                );

                CPULP_CHECK(
                    trace.count("dispatch") == 1
                );

                CPULP_CHECK(
                    trace.count("completion") == 1
                );

                CPULP_CHECK(
                    trace.count("dequant_begin") == 1
                );

                CPULP_CHECK(
                    trace.count("dequant_end") == 1
                );

                CPULP_CHECK(
                    trace.index_of("completion") <
                    trace.index_of("dequant_begin")
                );
            }

            // Logical Y is unspecified after
            // kNonFiniteOutput. Do not inspect it.
            CPULP_CHECK(x.intact());
            CPULP_CHECK(w.intact());
            CPULP_CHECK(y.intact());
        }
    );
}

// ============================================================
// Independent FP64 reference and FP32 tolerance
// ============================================================

struct Fp32Reference {
    std::vector<double> r;
    std::vector<double> a;
};

bool build_fp32_reference(
    const ConstF32View& x,
    const ConstF32View& w,
    Fp32Reference& ref
) {
    const std::size_t M = x.rows;
    const std::size_t N = w.cols;

    ref.r.resize(M*N);
    ref.a.resize(M*N);

    return checked(
        reference::fp64_gemm_reference(
            x,
            w,
            ref.r.data(),
            ref.a.data(),
            N
        )
    );
}

bool check_fp32_reference(
    const ConstF32View& y,
    const Fp32Reference& ref,
    std::size_t K
) {
    reference::ToleranceReport report{};

    const Status st =
        reference::check_fp32_result(
            y,
            ref.r.data(),
            ref.a.data(),
            y.cols,
            K,
            K <= 64,
            &report
        );

    if(!checked(st)) return false;

    CPULP_CHECK(
        report.checked == y.rows*y.cols
    );

    CPULP_CHECK(report.non_finite == 0);
    CPULP_CHECK(report.gamma_violations == 0);
    CPULP_CHECK(report.fixed_violations == 0);

    return true;
}

std::vector<float> logical_values(
    const ConstF32View& v
) {
    std::vector<float> values(v.rows*v.cols);

    for(std::size_t i = 0; i < v.rows; i++){
        std::memcpy(
            values.data() + i*v.cols,
            v.data + i*v.ld,
            v.cols*sizeof(float)
        );
    }

    return values;
}

// ============================================================
// FP32 operator correctness / parity fixture
// ============================================================

void verify_fp32_fixture(
    const Shape& shape,
    bool padded,
    bool check_parity
) {
    const std::size_t M = shape.m;
    const std::size_t K = shape.k;
    const std::size_t N = shape.n;

    const std::size_t ldx =
        K + (padded ? 5 : 0);

    const std::size_t ldw =
        N + (padded ? 7 : 0);

    const std::size_t ldy =
        N + (padded ? 9 : 0);

    const float nan =
        std::numeric_limits<float>::quiet_NaN();

    GuardedMatrix<float> x(M, K, ldx, nan);
    GuardedMatrix<float> w(K, N, ldw, nan);
    GuardedMatrix<float> y(M, N, ldy, nan);

    test::DeterministicRng rng(20261201);

    rng.fill(x.view());
    rng.fill(w.view());

    const auto original_x = snapshot(x.cview());
    const auto original_w = snapshot(w.cview());

    Fp32Reference ref{};

    if(!build_fp32_reference(
        x.cview(),
        w.cview(),
        ref
    )) return;

    std::vector<float> baseline;

    std::size_t parity_matches = 0;
    std::size_t parity_mismatches = 0;

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            fill_logical(y.view(), nan);

            OperatorCallInfo info{};

            if(!checked(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    plan,
                    executor,
                    &info
                )
            )) return;

            check_execution_info(
                info.exec,
                plan,
                executor.kind()
            );

            CPULP_CHECK(info.scale_x == 0.0f);
            CPULP_CHECK(info.scale_xw == 0.0f);

            if(!check_fp32_reference(
                y.cview(), ref, K
            )) return;

            check_unchanged(
                x.cview(), original_x
            );

            check_unchanged(
                w.cview(), original_w
            );

            CPULP_CHECK(x.intact());
            CPULP_CHECK(w.intact());
            CPULP_CHECK(y.intact());

            if(!check_parity) return;

            const auto current =
                logical_values(y.cview());

            // Direct / none / P1 is the first
            // treatment in for_each_treatment().
            if(baseline.empty()){
                baseline = current;

                CPULP_CHECK(
                    executor.kind() ==
                    ExecutorKind::kDirect
                );

                CPULP_CHECK(
                    plan.kind ==
                    PartitionKind::kNone
                );

                CPULP_CHECK(
                    plan.requested_p == 1
                );

                return;
            }

            std::size_t mismatches = 0;

            for(std::size_t i = 0;
                i < current.size(); i++){
                if(!same_bits(
                    current[i],
                    baseline[i]
                )){
                    mismatches++;
                }
            }

            const bool match = mismatches == 0;

            if(match){
                parity_matches++;
            } else {
                parity_mismatches++;
            }

            test::note(
                std::string("fp32_bitwise_parity=") +
                (match ? "match" : "mismatch") +
                " executor=" +
                executor_name(executor.kind()) +
                " partition=" +
                partition_name(plan.kind) +
                " P=" +
                std::to_string(plan.requested_p) +
                " shape=(" +
                std::to_string(M) + "," +
                std::to_string(K) + "," +
                std::to_string(N) + ")" +
                " mismatched_elements=" +
                std::to_string(mismatches)
            );

            // Parity is diagnostic only.
            // Numerical correctness was checked
            // independently against FP64.
        }
    );

    if(check_parity){
        CPULP_CHECK(!baseline.empty());

        CPULP_CHECK(
            parity_matches + parity_mismatches > 0
        );

        test::note(
            "FP32 parity summary: matches=" +
            std::to_string(parity_matches) +
            " mismatches=" +
            std::to_string(parity_mismatches)
        );

        if(parity_mismatches != 0){
            test::note(
                "INVESTIGATION_REQUIRED: "
                "FP32 bitwise parity mismatch"
            );
        }
    }
}

// ============================================================
// FP32 metadata and lifecycle errors
// ============================================================

void verify_fp32_errors() {
    const Shape shape{9, 3, 11};

    constexpr std::size_t M = 9;
    constexpr std::size_t K = 3;
    constexpr std::size_t N = 11;

    const float nan =
        std::numeric_limits<float>::quiet_NaN();

    GuardedMatrix<float> x(M, K, K+3, nan);
    GuardedMatrix<float> w(K, N, N+5, nan);
    GuardedMatrix<float> y(M, N, N+7, nan);

    test::DeterministicRng rng(20261202);

    rng.fill(x.view());
    rng.fill(w.view());

    const auto original_x = snapshot(x.cview());
    const auto original_w = snapshot(w.cview());

    Fp32Reference ref{};

    if(!build_fp32_reference(
        x.cview(), w.cview(), ref
    )) return;

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            // ----------------------------------------
            // A. Metadata error: wrong plan shape
            // ----------------------------------------

            fill_logical(y.view(), 77.0f);

            const auto before_shape_error =
                snapshot(y.cview());

            PartitionPlan wrong_shape{};

            if(!checked(
                make_plan(
                    Shape{M, K+1, N},
                    plan.kind,
                    plan.requested_p,
                    &wrong_shape
                )
            )) return;

            OperatorCallInfo info{};

            CPULP_EXPECT_CODE(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    wrong_shape,
                    executor,
                    &info
                ),
                ErrorCode::kInvalidPlan
            );

            check_unchanged(
                y.cview(),
                before_shape_error
            );

            CPULP_CHECK(y.intact());

            // ----------------------------------------
            // B. Metadata error: insufficient capacity
            // ----------------------------------------

            fill_logical(y.view(), -55.0f);

            const auto before_capacity_error =
                snapshot(y.cview());

            PartitionPlan oversized{};

            if(!checked(
                make_plan(
                    shape,
                    PartitionKind::kM,
                    executor.capacity()+1,
                    &oversized
                )
            )) return;

            CPULP_CHECK(
                oversized.active_p >
                executor.capacity()
            );

            CPULP_EXPECT_CODE(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    oversized,
                    executor,
                    &info
                ),
                ErrorCode::kInvalidPlan
            );

            check_unchanged(
                y.cview(),
                before_capacity_error
            );

            CPULP_CHECK(y.intact());

            // ----------------------------------------
            // C. Executor error: not started
            // ----------------------------------------

            std::unique_ptr<Executor> unstarted;

            if(!checked(
                make_executor(
                    ExecutorConfig{
                        executor.kind(),
                        executor.capacity(),
                        AffinityPolicy::kPinAndVerify
                    },
                    &unstarted
                )
            )) return;

            fill_logical(y.view(), 99.0f);

            CPULP_EXPECT_CODE(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    plan,
                    *unstarted,
                    &info
                ),
                ErrorCode::kExecutorNotStarted
            );

            // Logical Y is unspecified here.
            // Only padding and canary are checked.
            CPULP_CHECK(y.intact());

            CPULP_CHECK_OK(unstarted->stop());

            unstarted.reset();

            // ----------------------------------------
            // D. Ready executor: successful control
            // ----------------------------------------

            fill_logical(y.view(), nan);

            if(!checked(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    plan,
                    executor,
                    &info
                )
            )) return;

            check_execution_info(
                info.exec,
                plan,
                executor.kind()
            );

            if(!check_fp32_reference(
                y.cview(), ref, K
            )) return;

            CPULP_CHECK(y.intact());

            // ----------------------------------------
            // E. Executor error: stopped
            // ----------------------------------------

            if(!checked(
                executor.stop()
            )) return;

            fill_logical(y.view(), 33.0f);

            CPULP_EXPECT_CODE(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    plan,
                    executor,
                    &info
                ),
                ErrorCode::kExecutorStopped
            );

            // Again, logical Y is unspecified.
            CPULP_CHECK(y.intact());

            check_unchanged(
                x.cview(), original_x
            );

            check_unchanged(
                w.cview(), original_w
            );

            CPULP_CHECK(x.intact());
            CPULP_CHECK(w.intact());
        }
    );

    // --------------------------------------------
    // F. Recovery with fresh, normally started
    // executors after the lifecycle errors.
    // --------------------------------------------

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            fill_logical(y.view(), nan);

            OperatorCallInfo info{};

            if(!checked(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    plan,
                    executor,
                    &info
                )
            )) return;

            check_execution_info(
                info.exec,
                plan,
                executor.kind()
            );

            check_fp32_reference(
                y.cview(), ref, K
            );

            check_unchanged(
                x.cview(), original_x
            );

            check_unchanged(
                w.cview(), original_w
            );

            CPULP_CHECK(x.intact());
            CPULP_CHECK(w.intact());
            CPULP_CHECK(y.intact());
        }
    );
}

} // namespace

// ============================================================
// FP32 integration tests
// Pending WP-B3.
// ============================================================

CPULP_CASE("E0-I-OPF32-01") {
    const Shape shapes[] = {
        {1, 13, 17},
        {7, 13, 11},
        {5, 9, 19},
        {3, 1, 5}
    };

    for(const Shape& shape : shapes){
        verify_fp32_fixture(
            shape,
            false,
            false
        );
    }
}

CPULP_CASE("E0-I-OPF32-02") {
    const Shape shapes[] = {
        {5, 9, 19},
        {7, 13, 11}
    };

    for(const Shape& shape : shapes){
        verify_fp32_fixture(
            shape,
            true,
            false
        );
    }
}

CPULP_CASE("E0-I-OPF32-03") {
    const Shape shapes[] = {
        {1, 13, 17},
        {7, 13, 11},
        {5, 9, 19},
        {3, 1, 5}
    };

    for(const Shape& shape : shapes){
        verify_fp32_fixture(
            shape,
            false,
            true
        );

        verify_fp32_fixture(
            shape,
            true,
            true
        );
    }
}

CPULP_CASE("E0-I-OPF32-04") {
    GuardedMatrix<float> x(2, 3, 5, 999.0f);
    GuardedMatrix<float> w(3, 2, 4, 888.0f);
    GuardedMatrix<float> y(2, 2, 6, 777.0f);

    const float x_data[2][3] = {
        {1.0f, 2.0f, 3.0f},
        {4.0f, 5.0f, 6.0f}
    };

    const float w_data[3][2] = {
        {7.0f, 8.0f},
        {9.0f, 10.0f},
        {11.0f, 12.0f}
    };

    const float expected[2][2] = {
        {58.0f, 64.0f},
        {139.0f, 154.0f}
    };

    for(std::size_t i = 0; i < 2; i++){
        for(std::size_t k = 0; k < 3; k++){
            x.at(i, k) = x_data[i][k];
        }
    }

    for(std::size_t k = 0; k < 3; k++){
        for(std::size_t j = 0; j < 2; j++){
            w.at(k, j) = w_data[k][j];
        }
    }

    for(std::size_t i = 0; i < 2; i++){
        for(std::size_t j = 0; j < 2; j++){
            y.at(i, j) =
                std::numeric_limits<float>::quiet_NaN();
        }
    }

        const Shape shape{2, 3, 2};

    const float nan =
        std::numeric_limits<float>::quiet_NaN();

    const auto original_x =
        snapshot(x.cview());

    const auto original_w =
        snapshot(w.cview());

    Fp32Reference ref{};

    if(!build_fp32_reference(
        x.cview(), w.cview(), ref
    )) return;

    for_each_treatment(
        shape,
        [&](const PartitionPlan& plan,
            Executor& executor){

            // Dirty output before each call.
            fill_logical(y.view(), nan);

            OperatorCallInfo info{};

            if(!checked(
                linear_fp32(
                    x.cview(),
                    w.cview(),
                    y.view(),
                    plan,
                    executor,
                    &info
                )
            )) return;

            check_execution_info(
                info.exec,
                plan,
                executor.kind()
            );

            check_fp32_reference(
                y.cview(), ref, shape.k
            );

            // These small integer products and sums
            // are exactly representable in FP32.
            for(std::size_t i = 0; i < shape.m; i++){
                for(std::size_t j = 0;
                    j < shape.n; j++){
                    CPULP_CHECK(
                        same_bits(
                            y.at(i, j),
                            expected[i][j]
                        )
                    );
                }
            }

            check_unchanged(
                x.cview(), original_x
            );

            check_unchanged(
                w.cview(), original_w
            );

            CPULP_CHECK(x.intact());
            CPULP_CHECK(w.intact());
            CPULP_CHECK(y.intact());
        }
    );
}

CPULP_CASE("E0-I-OPF32-05") {
    verify_fp32_errors();
}

CPULP_CASE("E0-I-OPF32-06") {
    const std::string tmp =
        test::case_tmp_dir();

    const std::string build =
        test::build_dir();

    CPULP_CHECK(!tmp.empty());
    CPULP_CHECK(!build.empty());

    if(tmp.empty() || build.empty()) return;

    const std::string script =
        tmp + "/verify_nonfinite.py";

    const char* source = R"PY(
import csv
import json
import os
import subprocess
import sys
from pathlib import Path

art = Path(sys.argv[1])
build = Path(sys.argv[2])
src = Path(sys.argv[3])

bench = build / "bin" / "cpulp_bench"

allowed = sorted(os.sched_getaffinity(0))

if not allowed:
    raise RuntimeError("no allowed CPUs")

# One caller CPU suffices for the Direct fixture.
cpu_map = str(allowed[0])

# Preserve the actual config-table schema.
header = (
    src / "configs" / "generated"
    / "main_matrix_v1.tsv"
).read_text().splitlines()[0]

plan = art / "nonfinite_plan.tsv"

rows = [
    [
        "opf32-nonfinite-op", "E1", "q",
        "4", "4", "4",
        "fp32", "direct", "none", "1",
        "op", "1", "2", "0", "opf32-nonfinite"
    ],
    [
        "opf32-nonfinite-cp", "E1", "q",
        "4", "4", "4",
        "fp32", "direct", "none", "1",
        "cp", "1", "2", "0", "opf32-nonfinite"
    ],
]

plan.write_text(
    header + "\n" +
    "\n".join("\t".join(r) for r in rows) +
    "\n"
)

expected_configs = {
    "opf32-nonfinite-op",
    "opf32-nonfinite-cp",
}

for inject in (
    "x-nan",
    "x-inf",
    "w-nan",
    "w-inf",
):
    session = "opf32-" + inject
    out = art / session

    command = [
        str(bench),
        "--mode", "e0",
        "--artifacts-root", str(art),
        "--output-dir", str(out),
        "--plan", str(plan),
        "--block", "opf32-nonfinite",
        "--session-id", session,
        "--replicate-id", "r1",
        "--cpu-map", cpu_map,
        "--e0-inject-nonfinite", inject,
    ]

    result = subprocess.run(
        command,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        timeout=10,
    )

    print(result.stdout, end="")

    # Exit 1 is an invalid session, not usage
    # rejection (2) or a stub exit (77).
    assert result.returncode == 1, (
        inject, result.returncode, result.stdout
    )

    raw_path = (
        out / "raw" / (session + ".csv")
    )

    manifest_path = (
        out / "manifests" / (session + ".json")
    )

    with raw_path.open(newline="") as f:
        raw = list(csv.DictReader(f))

    # Every configuration must have an invalid row.
    assert len(raw) == 2, (inject, raw)

    assert {
        r["config_id"] for r in raw
    } == expected_configs

    for row in raw:
        assert row["status"] == "invalid", row

        assert row["error_code"] == (
            "non_finite_input"
        ), row

        assert row["error_site"] == (
            "matrix.validate_finite"
        ), row

        assert row["sample_kind"] == (
            "validation_pre"
        ), row

        assert row["sample_kind"] not in (
            "warmup",
            "timed",
        ), row

    with manifest_path.open() as f:
        manifest = json.load(f)

    assert manifest["mode"] == "e0", manifest

    assert manifest["session_id"] == (
        session
    ), manifest

    assert manifest["session_status"] == (
        "invalid"
    ), manifest

    assert manifest["exit_code"] == 1, manifest

    print("[PASS]", inject)

print("OPF32-06: all four injections passed")
)PY";

    const bool written =
        test::write_file(script, source);

    CPULP_CHECK(written);

    if(!written) return;

    const std::string command =
        test::shell_quote(test::python()) +
        " -B " +
        test::shell_quote(script) +
        " " +
        test::shell_quote(tmp) +
        " " +
        test::shell_quote(build) +
        " " +
        test::shell_quote(test::source_dir());

    std::string output;

    const int rc =
        test::run_command(command, &output);

    test::note(output);

    CPULP_CHECK(rc == 0);
}

// ============================================================
// W8A8 integration tests
// ============================================================

CPULP_CASE("E0-I-OPW8-01") {
    const Shape shapes[] = {
        {1, 13, 17},
        {7, 13, 11},
        {5, 9, 19},
        {3, 1, 5}
    };

    for(const Shape& shape : shapes){
        verify_w8_fixture(
            shape,
            false,  // contiguous
            false,  // operator
            false   // normal acc
        );
    }
}

CPULP_CASE("E0-I-OPW8-02") {
    const Shape shapes[] = {
        {5, 9, 19},
        {7, 13, 11}
    };

    for(const Shape& shape : shapes){
        verify_w8_fixture(
            shape,
            true,   // padded
            false,  // operator
            false
        );
    }
}

CPULP_CASE("E0-I-OPW8-03") {
    const Shape shapes[] = {
        {1, 13, 17},
        {5, 9, 19}
    };

    for(const Shape& shape : shapes){
        verify_w8_fixture(
            shape,
            true,   // padded
            true,   // compute only
            true    // dirty acc
        );
    }
}

CPULP_CASE("E0-I-OPW8-04") {
    verify_w8_fixture(
        Shape{5, 9, 19},
        true,   // padded
        false,  // operator
        true    // dirty acc, repeated calls
    );
}

CPULP_CASE("E0-I-OPW8-05") {
    verify_nonfinite_activation();
    verify_dequant_overflow();
}