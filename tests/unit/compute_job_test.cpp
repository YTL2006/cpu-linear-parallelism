// tests/unit/compute_job_test.cpp — E0-U-JOB-01, E0-U-JOB-02, E0-U-JOB-03 (05). Owner: A (WP-B3/WP-A2/WP-C2a factories).
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/compute_job.hpp"
#include "cpulp/kernel_fp32.hpp"
#include "cpulp/kernel_i8.hpp"

using namespace cpulp;

namespace {

// This function is only used to provide a non-null RegionFn.
// JOB-02 validates observable fields and does not execute jobs.
void validation_probe(const void*, const Region&) noexcept {}

}  // namespace

CPULP_CASE("E0-U-JOB-01") {
    CPULP_TEST_NOT_WRITTEN(
        "WP-B3/WP-A2/WP-C2a factories (owner A)"
    );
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
    CPULP_TEST_NOT_WRITTEN(
        "WP-B3/WP-A2/WP-C2a factories (owner A)"
    );
}