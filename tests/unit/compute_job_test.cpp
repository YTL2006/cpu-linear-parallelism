// tests/unit/compute_job_test.cpp — E0-U-JOB-01, E0-U-JOB-02, E0-U-JOB-03 (05). Owner: A (WP-B3/WP-A2/WP-C2a factories).
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/compute_job.hpp"
#include "cpulp/kernel_fp32.hpp"
#include "cpulp/kernel_i8.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "guarded_matrix.hpp"
#include "deterministic_rng.hpp"

using namespace cpulp;
using cpulp::test::GuardedMatrix;
using cpulp::test::DeterministicRng;

namespace {

// This function is only used to provide a non-null RegionFn.
// JOB-02 validates observable fields and does not execute jobs.
void validation_probe(const void*, const Region&) noexcept {}

bool check_job_fields(
    const ComputeJob& job,
    const void* ctx,
    const PartitionPlan* plan,
    JobKind kind
) {
    CPULP_CHECK(job.fn != nullptr);
    CPULP_CHECK(job.ctx == ctx);
    CPULP_CHECK(job.plan == plan);
    CPULP_CHECK(job.kind == kind);

    if(job.fn == nullptr ||
       job.ctx != ctx ||
       job.plan != plan ||
       job.kind != kind) {
        return false;
    }

    const Status st = validate_job(job);

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    return st.ok();
}

bool build_plan(
    const Shape& shape,
    PartitionKind kind,
    std::size_t p,
    PartitionPlan* plan
) {
    const Status st = make_plan(shape, kind, p, plan);

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    if(!st.ok()) return false;

    const Status valid = validate_plan(*plan);

    CPULP_CHECK_OK(valid);

    return valid.ok();
}

void run_serial_job(const ComputeJob& job) {
    for(std::size_t r = 0; r < job.plan->active_p; r++) {
        job.fn(job.ctx, job.plan->regions[r]);
    }
}

template <typename T>
std::vector<T> snapshot(const GuardedMatrix<T>& mat) {
    const auto v = mat.cview();

    return std::vector<T>(
        v.data,
        v.data + mat.capacity_elements()
    );
}

template <typename T>
bool unchanged(
    const GuardedMatrix<T>& mat,
    const std::vector<T>& before
) {
    return before.size() == mat.capacity_elements() &&
        std::memcmp(
            mat.cview().data,
            before.data(),
            before.size() * sizeof(T)
        ) == 0;
}

template <typename T>
bool logical_bitwise_equal(
    const GuardedMatrix<T>& a,
    const GuardedMatrix<T>& b
) {
    const auto av = a.cview();
    const auto bv = b.cview();

    if(av.rows != bv.rows || av.cols != bv.cols) {
        return false;
    }

    for(std::size_t i = 0; i < av.rows; i++) {
        if(std::memcmp(
            av.data + i * av.ld,
            bv.data + i * bv.ld,
            av.cols * sizeof(T)
        ) != 0) {
            return false;
        }
    }

    return true;
}

void check_serial_plan(
    const Shape& shape,
    std::size_t pad,
    bool dirty_start
) {
    const std::size_t m = shape.m;
    const std::size_t k = shape.k;
    const std::size_t n = shape.n;

    GuardedMatrix<float> x(
        m, k, k + pad, -1234.5f
    );

    GuardedMatrix<float> w(
        k, n, n + 2 * pad, -1234.5f
    );

    GuardedMatrix<float> whole_y(
        m, n, n + pad, -1234.5f
    );

    GuardedMatrix<float> split_y(
        m, n, n + 3 * pad, -1234.5f
    );

    GuardedMatrix<std::int8_t> xq(
        m, k, k + pad, -128
    );

    GuardedMatrix<std::int8_t> wq(
        k, n, n + 2 * pad, -128
    );

    GuardedMatrix<std::int32_t> whole_acc(
        m, n, n + pad, -123456789
    );

    GuardedMatrix<std::int32_t> split_acc(
        m, n, n + 3 * pad, -123456789
    );

    DeterministicRng rng(
        1009 + m * 31 + k * 17 + n * 7 + pad
    );

    // Dyadic FP32 inputs: exact binary fractions.
    // Small integer coefficients keep all products and
    // partial sums exactly representable in FP32.
    for(std::size_t i = 0; i < m; i++) {
        for(std::size_t p = 0; p < k; p++) {
            const int v =
                static_cast<int>(rng.next_u64() % 15) - 7;

            x.at(i, p) = static_cast<float>(v) * 0.125f;

            xq.at(i, p) = rng.next_int8_symmetric();
        }
    }

    for(std::size_t p = 0; p < k; p++) {
        for(std::size_t j = 0; j < n; j++) {
            const int v =
                static_cast<int>(rng.next_u64() % 15) - 7;

            w.at(p, j) = static_cast<float>(v) * 0.0625f;

            wq.at(p, j) = rng.next_int8_symmetric();
        }
    }

    const auto x_before = snapshot(x);
    const auto w_before = snapshot(w);

    const auto xq_before = snapshot(xq);
    const auto wq_before = snapshot(wq);

    // Reset logical elements only; never modify padding.
    auto reset_outputs = [&](
        GuardedMatrix<float>& y,
        GuardedMatrix<std::int32_t>& acc
    ) {
        for(std::size_t i = 0; i < m; i++) {
            for(std::size_t j = 0; j < n; j++) {
                y.at(i, j) = dirty_start
                    ? static_cast<float>(1 + i + j) * 0.25f
                    : 0.0f;

                acc.at(i, j) = dirty_start
                    ? static_cast<std::int32_t>(100 + i + j)
                    : 0;
            }
        }
    };

    reset_outputs(whole_y, whole_acc);

    // Independent exact reference for these bounded inputs.
    std::vector<float> expected_y(m * n);
    std::vector<std::int64_t> expected_acc(m * n);

    for(std::size_t i = 0; i < m; i++) {
        for(std::size_t j = 0; j < n; j++) {
            double sum = whole_y.at(i, j);

            std::int64_t isum = whole_acc.at(i, j);

            for(std::size_t p = 0; p < k; p++) {
                sum +=
                    static_cast<double>(x.at(i, p)) *
                    static_cast<double>(w.at(p, j));

                isum +=
                    static_cast<std::int64_t>(xq.at(i, p)) *
                    static_cast<std::int64_t>(wq.at(p, j));
            }

            expected_y[i * n + j] =
                static_cast<float>(sum);

            expected_acc[i * n + j] = isum;
        }
    }

    // Baseline: invoke the raw kernels directly.
    const Region whole{0, m, 0, n};

    fp32_region_accumulate(
        x.cview(),
        w.cview(),
        whole_y.view(),
        whole
    );

    i8_region_accumulate(
        xq.cview(),
        wq.cview(),
        whole_acc.view(),
        whole
    );

    // Check the baseline against an independent oracle.
    // A no-op kernel must not pass merely because all
    // partitioned executions also produce the same output.
    for(std::size_t i = 0; i < m; i++) {
        for(std::size_t j = 0; j < n; j++) {
            CPULP_CHECK(
                whole_y.at(i, j) == expected_y[i * n + j]
            );

            CPULP_CHECK(
                static_cast<std::int64_t>(
                    whole_acc.at(i, j)
                ) == expected_acc[i * n + j]
            );
        }
    }

    CPULP_CHECK(whole_y.intact());
    CPULP_CHECK(whole_acc.intact());

    const PartitionKind kinds[] = {
        PartitionKind::kNone,
        PartitionKind::kM,
        PartitionKind::kN
    };

    const std::size_t ps[] = {1, 2, 3, 4, 8};

    for(PartitionKind kind : kinds) {
        for(std::size_t p : ps) {
            if(kind == PartitionKind::kNone && p != 1) {
                continue;
            }

            PartitionPlan plan{};

            if(!build_plan(shape, kind, p, &plan)) {
                return;
            }

            const std::size_t expected_active =
                kind == PartitionKind::kNone
                ? 1
                : std::min(
                    p,
                    kind == PartitionKind::kM ? m : n
                );

            CPULP_CHECK(plan.active_p == expected_active);

            reset_outputs(split_y, split_acc);

            Fp32RegionArgs fargs{
                x.cview(),
                w.cview(),
                split_y.view()
            };

            I8RegionArgs iargs{
                xq.cview(),
                wq.cview(),
                split_acc.view()
            };

            const ComputeJob fjob =
                make_fp32_job(&fargs, &plan);

            const ComputeJob ijob =
                make_i8_job(&iargs, &plan);

            if(!check_job_fields(
                fjob, &fargs, &plan, JobKind::kFp32
            )) return;

            if(!check_job_fields(
                ijob, &iargs, &plan, JobKind::kI8
            )) return;

            // No executor and no threads:
            // exercise every RegionFn through its factory.
            run_serial_job(fjob);
            run_serial_job(ijob);

            CPULP_CHECK(
                logical_bitwise_equal(whole_y, split_y)
            );

            CPULP_CHECK(
                logical_bitwise_equal(whole_acc, split_acc)
            );

            CPULP_CHECK(split_y.intact());
            CPULP_CHECK(split_acc.intact());

            CPULP_CHECK(x.intact());
            CPULP_CHECK(w.intact());
            CPULP_CHECK(xq.intact());
            CPULP_CHECK(wq.intact());

            CPULP_CHECK(unchanged(x, x_before));
            CPULP_CHECK(unchanged(w, w_before));
            CPULP_CHECK(unchanged(xq, xq_before));
            CPULP_CHECK(unchanged(wq, wq_before));
        }
    }
}

}  // namespace

CPULP_CASE("E0-U-JOB-01") {
    const Shape shape{5, 3, 7};

    PartitionPlan direct{};
    PartitionPlan m_plan{};
    PartitionPlan n_plan{};

    if(!build_plan(
        shape, PartitionKind::kNone, 1, &direct
    )) return;

    if(!build_plan(
        shape, PartitionKind::kM, 3, &m_plan
    )) return;

    if(!build_plan(
        shape, PartitionKind::kN, 8, &n_plan
    )) return;

    // Valid backing storage and typed argument objects.
    GuardedMatrix<float> x(5, 3, 4, -1234.5f);
    GuardedMatrix<float> w(3, 7, 9, -1234.5f);
    GuardedMatrix<float> y1(5, 7, 10, -1234.5f);
    GuardedMatrix<float> y2(5, 7, 11, -1234.5f);

    GuardedMatrix<std::int8_t> xq(5, 3, 4, -128);
    GuardedMatrix<std::int8_t> wq(3, 7, 9, -128);

    GuardedMatrix<std::int32_t> acc1(
        5, 7, 10, -123456789
    );

    GuardedMatrix<std::int32_t> acc2(
        5, 7, 11, -123456789
    );

    Fp32RegionArgs fargs1{
        x.cview(),
        w.cview(),
        y1.view()
    };

    Fp32RegionArgs fargs2{
        x.cview(),
        w.cview(),
        y2.view()
    };

    I8RegionArgs iargs1{
        xq.cview(),
        wq.cview(),
        acc1.view()
    };

    I8RegionArgs iargs2{
        xq.cview(),
        wq.cview(),
        acc2.view()
    };

    // Establish the expected RegionFn identity for each kind.
    const ComputeJob fp32_base =
        make_fp32_job(&fargs1, &direct);

    const ComputeJob i8_base =
        make_i8_job(&iargs1, &direct);

    const ComputeJob empty_base =
        make_empty_job(&direct);

    check_job_fields(
        fp32_base, &fargs1, &direct, JobKind::kFp32
    );

    check_job_fields(
        i8_base, &iargs1, &direct, JobKind::kI8
    );

    check_job_fields(
        empty_base, nullptr, &direct, JobKind::kEmpty
    );

    // Changing arguments or partition plans must not change
    // the RegionFn returned for the same job kind.
    const PartitionPlan* plans[] = {
        &direct,
        &m_plan,
        &n_plan
    };

    Fp32RegionArgs* fp32_args[] = {
        &fargs1,
        &fargs2
    };

    I8RegionArgs* i8_args[] = {
        &iargs1,
        &iargs2
    };

    for(const PartitionPlan* plan : plans) {
        for(const Fp32RegionArgs* args : fp32_args) {
            const ComputeJob job =
                make_fp32_job(args, plan);

            check_job_fields(
                job, args, plan, JobKind::kFp32
            );

            CPULP_CHECK(job.fn == fp32_base.fn);
        }

        for(const I8RegionArgs* args : i8_args) {
            const ComputeJob job =
                make_i8_job(args, plan);

            check_job_fields(
                job, args, plan, JobKind::kI8
            );

            CPULP_CHECK(job.fn == i8_base.fn);
        }

        const ComputeJob empty = make_empty_job(plan);

        check_job_fields(
            empty, nullptr, plan, JobKind::kEmpty
        );

        CPULP_CHECK(empty.fn == empty_base.fn);
    }

    // Repeated construction must preserve function identity.
    for(int i = 0; i < 100; i++) {
        const ComputeJob fjob =
            make_fp32_job(&fargs2, &n_plan);

        const ComputeJob ijob =
            make_i8_job(&iargs2, &m_plan);

        const ComputeJob ejob =
            make_empty_job(&n_plan);

        CPULP_CHECK(fjob.fn == fp32_base.fn);
        CPULP_CHECK(ijob.fn == i8_base.fn);
        CPULP_CHECK(ejob.fn == empty_base.fn);
    }
}

CPULP_CASE("E0-U-JOB-02") {
    // Step 1: Create a valid plan using the production planner.
    PartitionPlan plan{};

    Status st = make_plan(
        Shape{5, 3, 7},
        PartitionKind::kM,
        3,
        &plan
    );

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_CHECK_OK(st);

    if(!st.ok()) return;

    st = validate_plan(plan);

    CPULP_CHECK_OK(st);

    if(!st.ok()) return;

    // These objects remain alive throughout the test.
    // No numerical computation or context dereference is performed.
    Fp32RegionArgs fargs{};
    I8RegionArgs iargs{};
    int probe_ctx = 0;

    // Step 2: Positive cases for every declared JobKind.
    const ComputeJob fp32{
        &validation_probe,
        &fargs,
        &plan,
        JobKind::kFp32
    };

    const ComputeJob i8{
        &validation_probe,
        &iargs,
        &plan,
        JobKind::kI8
    };

    const ComputeJob probe{
        &validation_probe,
        &probe_ctx,
        &plan,
        JobKind::kTestProbe
    };

    const ComputeJob empty{
        &validation_probe,
        nullptr,
        &plan,
        JobKind::kEmpty
    };

    CPULP_CHECK_OK(validate_job(fp32));
    CPULP_CHECK_OK(validate_job(i8));
    CPULP_CHECK_OK(validate_job(probe));
    CPULP_CHECK_OK(validate_job(empty));

    // kEmpty also permits a non-null ctx.
    ComputeJob job = empty;

    job.ctx = &probe_ctx;

    CPULP_CHECK_OK(validate_job(job));

    // Step 3: Null function pointer.
    job = probe;
    job.fn = nullptr;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidArgument
    );

    // Step 4: Null plan pointer.
    job = probe;
    job.plan = nullptr;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidArgument
    );

    // Step 5: Unknown JobKind.
    job = probe;
    job.kind = static_cast<JobKind>(255);

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidArgument
    );

    // Step 6: Non-empty jobs require a non-null ctx.
    job = fp32;
    job.ctx = nullptr;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidArgument
    );

    job = i8;
    job.ctx = nullptr;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidArgument
    );

    job = probe;
    job.ctx = nullptr;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidArgument
    );

    // Step 7: A malformed partition plan must be rejected.
    PartitionPlan bad_plan = plan;

    job = probe;
    job.plan = &bad_plan;

    // 7a: Incorrect active participant count.
    bad_plan.active_p = 0;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // 7b: Overlapping regions.
    bad_plan = plan;
    bad_plan.regions[1].m_begin =
        bad_plan.regions[0].m_end - 1;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // 7c: Gap between regions.
    bad_plan = plan;
    bad_plan.regions[1].m_begin =
        bad_plan.regions[0].m_end + 1;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // 7d: Out-of-bounds region.
    bad_plan = plan;
    bad_plan.regions[0].m_end = plan.shape.m + 1;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // 7e: Empty region.
    bad_plan = plan;
    bad_plan.regions[0].m_end =
        bad_plan.regions[0].m_begin;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // 7f: Invalid shape.
    bad_plan = plan;
    bad_plan.shape.k = 0;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // Step 8: Empty jobs still require a valid partition plan.
    job = empty;
    job.plan = &bad_plan;

    CPULP_EXPECT_CODE(
        validate_job(job),
        ErrorCode::kInvalidPlan
    );

    // Step 9: Restore the valid plan and verify recovery.
    bad_plan = plan;

    job = probe;
    job.plan = &bad_plan;

    CPULP_CHECK_OK(validate_job(job));

    // The original jobs must remain valid.
    CPULP_CHECK_OK(validate_job(fp32));
    CPULP_CHECK_OK(validate_job(i8));
    CPULP_CHECK_OK(validate_job(probe));
    CPULP_CHECK_OK(validate_job(empty));
}

CPULP_CASE("E0-U-JOB-03") {
    const Shape shapes[] = {
        {1, 13, 17},
        {7, 13, 11},
        {5, 9, 19},
        {3, 1, 5},
        {9, 17, 3}
    };

    const std::size_t pads[] = {0, 3};

    for(const Shape& shape : shapes) {
        for(std::size_t pad : pads) {
            check_serial_plan(shape, pad, false);
            check_serial_plan(shape, pad, true);
        }
    }
}