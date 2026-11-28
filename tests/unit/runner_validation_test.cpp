// Runner Phase 2 W3 validation regression tests (owner A).
// Synthetic reference fixtures; independent of WP-B2/B3/B4.

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>

#include "bench/json_util.hpp"
#include "bench/placement.hpp"
#include "bench/validation.hpp"
#include "test_harness.hpp"
#include "bench/scopes.hpp"
#include "bench/inputs.hpp"
#include "cpulp/affinity.hpp"

namespace {

cpulp::bench::ReferenceCache make_reference() {
  cpulp::bench::ReferenceCache ref{};

  ref.fp32_ready = true;
  ref.w8a8_ready = true;

  ref.m = 2;
  ref.k = 3;
  ref.n = 2;

  ref.scale_x = 0.5f;
  ref.scale_w = 0.25f;

  ref.xq = {
       1, 2, 3,
      -1, 0, 1
  };

  ref.wq = {
      1, 0,
      0, 1,
      1, 1
  };

  ref.acc = {
      4, 5,
      0, 1
  };

  ref.y = {
      0.5f, 0.625f,
      0.0f, 0.125f
  };

  ref.r = {
      0.5, 0.625,
      0.0, 0.125
  };

  ref.a = {
      0.5, 0.625,
      0.25, 0.125
  };

  return ref;
}

}  // namespace

CPULP_CASE("SUPPORT-RUNNER-W3-01") {
  using namespace cpulp;
  using namespace cpulp::bench;

  const float inf = std::numeric_limits<float>::infinity();
  const float nan = std::numeric_limits<float>::quiet_NaN();

  ReferenceCache ref = make_reference();

  // Logical shape 2x2, leading dimension 4.
  // Nonfinite padding must not affect validation.
  float y[] = {
      0.5f, 0.625f, nan, inf,
      0.0f, 0.125f, inf, nan
  };

  const ConstF32View yv{y, 2, 2, 4};

  // Positive control.
  CPULP_CHECK_OK(
      check_w8a8_operator(yv, ref.scale_x, ref));

  // Finite bitwise mismatch.
  y[0] = 1.0f;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  // A later nonfinite element must take precedence
  // over the earlier finite mismatch.
  y[5] = nan;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kNonFiniteOutput);

  y[0] = 0.5f;
  y[5] = inf;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kNonFiniteOutput);

  // Even identical nonfinite values must be rejected.
  ref.y[3] = inf;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kNonFiniteOutput);

  // Nonfinite reference with finite actual output.
  y[5] = 0.125f;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kNonFiniteOutput);

  ref.y[3] = 0.125f;

  // Signed zero is finite but not bitwise equal.
  y[4] = -0.0f;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  y[4] = 0.0f;

  CPULP_CHECK_OK(
      check_w8a8_operator(yv, ref.scale_x, ref));

  // Scale mismatch.
  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, 0.25f, ref),
      ErrorCode::kValidationFailed);

  // Matching but invalid scales must not pass.
  ref.scale_x = 0.0f;

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, 0.0f, ref),
      ErrorCode::kValidationFailed);

  ref.scale_x = 0.5f;

  // Invalid reference size.
  ref.y.pop_back();

  CPULP_EXPECT_CODE(
      check_w8a8_operator(yv, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  ref = make_reference();

  // Invalid leading dimension.
  CPULP_EXPECT_CODE(
      check_w8a8_operator(
          ConstF32View{y, 2, 2, 1}, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  // FP32 finite validation must work before the B4 oracle.
  y[0] = nan;

  CPULP_EXPECT_CODE(
      check_fp32_output(yv, ref),
      ErrorCode::kNonFiniteOutput);

  y[0] = 0.5f;
  ref.r[0] = std::numeric_limits<double>::infinity();

  CPULP_EXPECT_CODE(
      check_fp32_output(yv, ref),
      ErrorCode::kNonFiniteOutput);

  ref = make_reference();
  ref.a[0] = std::numeric_limits<double>::quiet_NaN();

  CPULP_EXPECT_CODE(
      check_fp32_output(yv, ref),
      ErrorCode::kNonFiniteOutput);

  ref = make_reference();

  // Valid finite output must reach the tolerance checker.
  // WP-B4 may still return kNotImplemented.
  const Status st = check_fp32_output(yv, ref);

  CPULP_CHECK(
      st.ok() || st.code == ErrorCode::kNotImplemented);

  if (st.code == ErrorCode::kNotImplemented) {
    cpulp::test::note(
        "FP32 finite checks exercised; tolerance oracle pending WP-B4");
  }
}

CPULP_CASE("SUPPORT-RUNNER-W3-02") {
  using namespace cpulp;
  using namespace cpulp::bench;

  ReferenceCache ref = make_reference();

  // Logical shape 2x3, leading dimension 5.
  std::int8_t xq[] = {
       1, 2, 3, -128, -128,
      -1, 0, 1, -128, -128
  };

  const ConstI8View xv{xq, 2, 3, 5};

  // Positive control: logical elements match.
  CPULP_CHECK_OK(
      check_quantized_input(xv, ref.scale_x, ref));

  // Padding changes must not affect the result.
  xq[3] = 100;
  xq[9] = -100;

  CPULP_CHECK_OK(
      check_quantized_input(xv, ref.scale_x, ref));

  // First-row mismatch.
  xq[0] = 2;

  Status st = check_quantized_input(xv, ref.scale_x, ref);

  CPULP_EXPECT_CODE(st, ErrorCode::kValidationFailed);
  CPULP_CHECK(
      st.site != nullptr &&
      std::strcmp(st.site, "validation.xq.exact") == 0);

  xq[0] = 1;

  // Second-row mismatch: catches incorrect stride handling.
  xq[7] = 2;

  CPULP_EXPECT_CODE(
      check_quantized_input(xv, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  xq[7] = 1;

  // Correct xq but incorrect activation scale.
  st = check_quantized_input(xv, 0.25f, ref);

  CPULP_EXPECT_CODE(st, ErrorCode::kValidationFailed);
  CPULP_CHECK(
      st.site != nullptr &&
      std::strcmp(st.site, "validation.xq.scale_x") == 0);

  // Invalid scale.
  CPULP_EXPECT_CODE(
      check_quantized_input(
          xv, std::numeric_limits<float>::infinity(), ref),
      ErrorCode::kValidationFailed);

  ref.scale_x = 0.0f;

  CPULP_EXPECT_CODE(
      check_quantized_input(xv, 0.0f, ref),
      ErrorCode::kValidationFailed);

  ref = make_reference();

  // Invalid shape.
  CPULP_EXPECT_CODE(
      check_quantized_input(
          ConstI8View{xq, 2, 2, 5}, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  // Invalid stride.
  CPULP_EXPECT_CODE(
      check_quantized_input(
          ConstI8View{xq, 2, 3, 2}, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  // Null data pointer.
  CPULP_EXPECT_CODE(
      check_quantized_input(
          ConstI8View{nullptr, 2, 3, 5}, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  // Incomplete reference.
  ref.xq.pop_back();

  CPULP_EXPECT_CODE(
      check_quantized_input(xv, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  ref = make_reference();

  // Unready reference.
  ref.w8a8_ready = false;

  CPULP_EXPECT_CODE(
      check_quantized_input(xv, ref.scale_x, ref),
      ErrorCode::kValidationFailed);

  // Restore the original fixture and verify recovery.
  ref = make_reference();

  CPULP_CHECK_OK(
      check_quantized_input(xv, ref.scale_x, ref));
}


CPULP_CASE("SUPPORT-RUNNER-W3-03") {
  using namespace cpulp;
  using namespace cpulp::bench;

  // Step 1: Find one allowed CPU.
  CpuSet original{};

  Status st = get_current_thread_affinity(&original);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  int cpu = -1;

  for (int i = 0; i < CPU_SETSIZE; ++i) {
    if (CPU_ISSET(i, &original.bits)) {
      cpu = i;
      break;
    }
  }

  CPULP_CHECK(cpu >= 0);
  if (cpu < 0) return;

  // Step 2: Configure a small real Runner workload.
  ConfigRow row{};

  row.config_id = "support-runner-w3-03";
  row.experiments = "E3";
  row.family = "q";
  row.shape = Shape{1, 2, 1};
  row.dtype = DType::kW8A8;
  row.executor = ExecutorKind::kDirect;
  row.partition = PartitionKind::kNone;
  row.requested_p = 1;
  row.scope = Scope::kOperatorPreallocatedV1;
  row.warmups = 1;
  row.timed = 2;

  SessionContext session{};

  session.mode = Mode::kE0;
  session.cpu_map.size = 1;
  session.cpu_map.cpu[0] = cpu;
  session.cpu_map_id = "w3-fixture";

  // Step 3: Prepare input matrices without calling
  // the unfinished WP-B4 reference pipeline.
  BlockInputs in{};

  in.family = row.family;
  in.shape = row.shape;

  st = Matrix<float>::allocate(1, 2, 2, &in.x);

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  st = Matrix<float>::allocate(2, 1, 1, &in.w);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  in.x.view().data[0] = 127.0f;
  in.x.view().data[1] = 1.0f;

  in.w.view().data[0] = 127.0f;
  in.w.view().data[1] = 0.0f;

  in.x_hash = fnv1a64_logical(
      in.x.view().data,
      sizeof(float),
      1, 2, 2);

  in.w_hash = fnv1a64_logical(
      in.w.view().data,
      sizeof(float),
      2, 1, 1);

  in.ready = true;

  // Independent, hand-computed reference:
  //
  // scale_x = scale_w = 127 / 127 = 1
  // xq = [127, 1]
  // wq = [127, 0]
  // acc = 127 * 127 + 1 * 0 = 16129
  // y = 16129 * 1 * 1 = 16129
  ReferenceCache good{};

  good.w8a8_ready = true;
  good.m = 1;
  good.k = 2;
  good.n = 1;

  good.scale_x = 1.0f;
  good.scale_w = 1.0f;

  good.xq = {127, 1};
  good.wq = {127, 0};
  good.acc = {16129};
  good.y = {16129.0f};

  // W5: source FP32 weights and quantized INT8 weights
  // have separate content hashes.
  const std::string expected_w_hash = hex64(in.w_hash);

  const std::string expected_wq_hash = hex64(
      fnv1a64_bytes(
          good.wq.data(),
          good.wq.size() * sizeof(std::int8_t)));

  CPULP_CHECK(expected_w_hash != expected_wq_hash);

  // Step 4: Helper to run a complete configuration
  // and check its records and cleanup behavior.
  auto run_case = [&](ErrorCode expected,
                      const char* expected_site) {
    std::vector<SampleRecord> records;

    const Status result = run_config(
        row, session, in, 0, &records);

    CPULP_REQUIRE_IMPLEMENTED(result);

    CPULP_EXPECT_CODE(result, expected);

    if (expected_site != nullptr) {
      CPULP_CHECK(
          result.site != nullptr &&
          std::strcmp(result.site, expected_site) == 0);
    }

    const bool success = expected == ErrorCode::kOk;

    int pre_count = 0;
    int post_count = 0;
    int warmup_count = 0;
    int timed_count = 0;
    int teardown_count = 0;

    int setup_component_count = 0;
    int setup_total_count = 0;

    std::int64_t setup_component_sum = 0;
    std::int64_t setup_total_ns = -1;

    const SetupComponent expected_components[] = {
        SetupComponent::kCallerAffinity,
        SetupComponent::kAllocFirstTouch,
        SetupComponent::kWeightPrep,
        SetupComponent::kPlan,
        SetupComponent::kExecutorStart
    };

    std::string pre_checksum;
    std::string post_checksum;

    CPULP_CHECK(!records.empty());

    for (const SampleRecord& r : records) {
      CPULP_CHECK(r.x_hash == hex64(in.x_hash));
      CPULP_CHECK(r.w_hash == expected_w_hash);
      CPULP_CHECK(r.wq_hash == expected_wq_hash);

      if (success) {
        CPULP_CHECK(r.status == RecordStatus::kValid);
      } else {
        CPULP_CHECK(r.status == RecordStatus::kInvalid);
      }

      switch (r.sample_kind) {
          case SampleKind::kSetupComponent:
          CPULP_CHECK(setup_component_count < 5);

          if (setup_component_count < 5) {
            CPULP_CHECK(
                r.component ==
                to_csv(expected_components[setup_component_count]));
          }

          ++setup_component_count;

          CPULP_CHECK(r.elapsed_ns >= 0);

          if (r.elapsed_ns >= 0) {
            setup_component_sum += r.elapsed_ns;
          }

          break;

        case SampleKind::kSetupTotal:
          ++setup_total_count;

          CPULP_CHECK(setup_component_count == 5);

          CPULP_CHECK(r.elapsed_ns >= 0);

          setup_total_ns = r.elapsed_ns;

          break;

        case SampleKind::kValidationPre:
          ++pre_count;

          CPULP_CHECK(r.elapsed_ns == -1);

          if (success) {
            CPULP_CHECK(
                r.correctness == Correctness::kPass);

            CPULP_CHECK(!r.checksum.empty());

            pre_checksum = r.checksum;
          } else {
            CPULP_CHECK(
                r.correctness == Correctness::kFail);

            CPULP_CHECK(r.checksum.empty());

            CPULP_CHECK(
                r.error_code == to_string(expected));

            CPULP_CHECK(
                r.error_site == expected_site);
          }

          break;

        case SampleKind::kValidationPost:
          ++post_count;

          CPULP_CHECK(r.elapsed_ns == -1);
          CPULP_CHECK(
              r.correctness == Correctness::kPass);

          post_checksum = r.checksum;

          break;

        case SampleKind::kWarmup:
          ++warmup_count;
          break;

        case SampleKind::kTimed:
          ++timed_count;
          break;

        case SampleKind::kTeardown:
          ++teardown_count;
          CPULP_CHECK(r.elapsed_ns >= 0);
          break;

        default:
          break;
      }
    }

    CPULP_CHECK(pre_count == 1);
    CPULP_CHECK(teardown_count == 1);
    CPULP_CHECK(setup_component_count == 5);
    CPULP_CHECK(setup_total_count == 1);

    CPULP_CHECK(
        setup_total_ns >= setup_component_sum);

    if (success) {
      CPULP_CHECK(post_count == 1);
      CPULP_CHECK(warmup_count == row.warmups);
      CPULP_CHECK(timed_count == row.timed);

      CPULP_CHECK(!post_checksum.empty());
      CPULP_CHECK(pre_checksum == post_checksum);
    } else {
      CPULP_CHECK(post_count == 0);
      CPULP_CHECK(warmup_count == 0);
      CPULP_CHECK(timed_count == 0);
    }

    // The Runner must restore the caller affinity
    // even if validation fails.
    CpuSet restored{};

    const Status affinity_st =
        get_current_thread_affinity(&restored);

    CPULP_CHECK_OK(affinity_st);

    CPULP_CHECK(
        affinity_st.ok() &&
        CPU_EQUAL(&original.bits, &restored.bits));

    CPULP_CHECK_OK(verify_block_inputs(in));
  };

  // Scenario 1: Valid operator output.
  in.ref = good;

  run_case(ErrorCode::kOk, nullptr);

  // Scenario 2: Incorrect xq, but Y remains identical
  // because the corresponding weight is zero.
  in.ref = good;
  in.ref.xq[1] = 2;

  run_case(
      ErrorCode::kValidationFailed,
      "validation.xq.exact");

  // Scenario 3: Nonfinite reference must take
  // precedence over xq and prepared-weight mismatch.
  in.ref = good;
  in.ref.xq[1] = 2;
  in.ref.wq[1] = 1;
  in.ref.y[0] =
      std::numeric_limits<float>::infinity();

  run_case(
      ErrorCode::kNonFiniteOutput,
      "validation.w8a8.reference_nonfinite");

  // Scenario 4: Valid compute scope.
  row.scope = Scope::kComputePrequantizedV1;

  in.ref = good;

  run_case(ErrorCode::kOk, nullptr);

  // Scenario 5: Incorrect INT64 reference accumulator.
  in.ref = good;
  in.ref.acc[0] = 16130;

  run_case(
      ErrorCode::kValidationFailed,
      "validation.acc.exact");

  // Scenario 6: Incorrect prepared weight reference.
  row.scope = Scope::kOperatorPreallocatedV1;

  in.ref = good;
  in.ref.wq[1] = 1;

  run_case(
      ErrorCode::kValidationFailed,
      "validation.wq.bitwise");

  // Final positive control: failed configurations
  // must not affect subsequent valid configurations.
  in.ref = good;

  // W4: setup failure before executor creation.
  // S0..S2 succeed, S3 fails, S4 must not run.
  row.partition = static_cast<PartitionKind>(255);

  in.ref = good;

  std::vector<SampleRecord> failed_records;

  const Status failed = run_config(
      row, session, in, 0, &failed_records);

  CPULP_EXPECT_CODE(
      failed,
      ErrorCode::kInvalidArgument);

  const SetupComponent expected_failed_components[] = {
      SetupComponent::kCallerAffinity,
      SetupComponent::kAllocFirstTouch,
      SetupComponent::kWeightPrep,
      SetupComponent::kPlan
  };

  // Four attempted setup components,
  // one setup_total, and one teardown.
  CPULP_CHECK(failed_records.size() == 6);

  int failed_components = 0;
  int failed_totals = 0;
  int failed_teardowns = 0;

  for (const SampleRecord& r : failed_records) {
    CPULP_CHECK(r.status == RecordStatus::kInvalid);
    CPULP_CHECK(r.x_hash == hex64(in.x_hash));
    CPULP_CHECK(r.w_hash == expected_w_hash);
    CPULP_CHECK(r.wq_hash == expected_wq_hash);

    if (r.sample_kind == SampleKind::kSetupComponent) {
      CPULP_CHECK(failed_components < 4);

      if (failed_components < 4) {
        CPULP_CHECK(
            r.component ==
            to_csv(expected_failed_components[failed_components]));
      }

      if (failed_components == 3) {
        CPULP_CHECK(r.elapsed_ns == -1);
      } else {
        CPULP_CHECK(r.elapsed_ns >= 0);
      }

      ++failed_components;
    } else if (r.sample_kind == SampleKind::kSetupTotal) {
      ++failed_totals;

      CPULP_CHECK(failed_components == 4);
      CPULP_CHECK(r.elapsed_ns == -1);
      CPULP_CHECK(r.error_code == "invalid_argument");
    } else if (r.sample_kind == SampleKind::kTeardown) {
      ++failed_teardowns;

      CPULP_CHECK(failed_totals == 1);
      CPULP_CHECK(r.elapsed_ns >= 0);
    } else {
      // No validation, warmup, or timed calls are allowed.
      CPULP_CHECK(false);
    }
  }

  CPULP_CHECK(failed_components == 4);
  CPULP_CHECK(failed_totals == 1);
  CPULP_CHECK(failed_teardowns == 1);

  CpuSet restored{};

  st = get_current_thread_affinity(&restored);

  CPULP_CHECK_OK(st);

  CPULP_CHECK(
      st.ok() &&
      CPU_EQUAL(&original.bits, &restored.bits));

  // Recovery after a setup failure.
  row.partition = PartitionKind::kNone;

  run_case(ErrorCode::kOk, nullptr);

  // W5: FP32 has source weights but no quantized weights.
  // Stop at S3 so this test remains independent of WP-B3/B4.
  row.dtype = DType::kFp32;
  row.partition = static_cast<PartitionKind>(255);

  std::vector<SampleRecord> fp32_records;

  st = run_config(
      row, session, in, 0, &fp32_records);

  CPULP_EXPECT_CODE(
      st,
      ErrorCode::kInvalidArgument);

  CPULP_CHECK(fp32_records.size() == 6);

  for (const SampleRecord& r : fp32_records) {
    CPULP_CHECK(r.status == RecordStatus::kInvalid);

    CPULP_CHECK(r.x_hash == hex64(in.x_hash));
    CPULP_CHECK(r.w_hash == expected_w_hash);
    CPULP_CHECK(r.wq_hash.empty());
  }

  // W5: W8A8 setup fails before preparing weights.
  // No Wq hash should be fabricated.
  row.dtype = DType::kW8A8;
  row.partition = PartitionKind::kNone;

  SessionContext bad_session = session;
  bad_session.cpu_map.size = 0;

  std::vector<SampleRecord> early_failure_records;

  st = run_config(
      row, bad_session, in, 0, &early_failure_records);

  CPULP_CHECK(!st.ok());
  CPULP_CHECK(!is_not_implemented(st));

  // S0, setup_total, teardown.
  CPULP_CHECK(early_failure_records.size() == 3);

  for (const SampleRecord& r : early_failure_records) {
    CPULP_CHECK(r.status == RecordStatus::kInvalid);

    CPULP_CHECK(r.x_hash == hex64(in.x_hash));
    CPULP_CHECK(r.w_hash == expected_w_hash);
    CPULP_CHECK(r.wq_hash.empty());
  }

  // Final recovery with a valid CPU map.
  in.ref = good;

  run_case(ErrorCode::kOk, nullptr);
}

CPULP_CASE("SUPPORT-RUNNER-W7-01") {
  using namespace cpulp;
  using namespace cpulp::bench;

  CpuSet original{};

  Status st = get_current_thread_affinity(&original);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  SessionContext session{};

  session.mode = Mode::kE0;
  session.session_id = "support-w7";

  for (int cpu = 0;
       cpu < CPU_SETSIZE &&
       session.cpu_map.size < 2;
       ++cpu) {
    if (CPU_ISSET(cpu, &original.bits)) {
      session.cpu_map.cpu[
          session.cpu_map.size++] = cpu;
    }
  }

  if (session.cpu_map.size < 2) {
    CPULP_TEST_NOT_WRITTEN(
        "requires at least 2 allowed CPUs");
  }

  ConfigRow row{};

  row.config_id = "support-w7";
  row.family = "q";
  row.experiments = "E3";
  row.shape = Shape{1, 2, 2};
  row.dtype = DType::kW8A8;
  row.scope = Scope::kOperatorPreallocatedV1;
  row.warmups = 1;
  row.timed = 2;

  BlockInputs in{};

  in.shape = row.shape;
  in.family = row.family;

  st = Matrix<float>::allocate(
      1, 2, 2, &in.x);

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  st = Matrix<float>::allocate(
      2, 2, 2, &in.w);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  in.x.view().data[0] = 127.0f;
  in.x.view().data[1] = 1.0f;

  in.w.view().data[0] = 127.0f;
  in.w.view().data[1] = 0.0f;
  in.w.view().data[2] = 0.0f;
  in.w.view().data[3] = 1.0f;

  in.x_hash = fnv1a64_logical(
      in.x.view().data,
      sizeof(float),
      1, 2, 2);

  in.w_hash = fnv1a64_logical(
      in.w.view().data,
      sizeof(float),
      2, 2, 2);

  in.ready = true;

  in.ref.w8a8_ready = true;
  in.ref.m = 1;
  in.ref.k = 2;
  in.ref.n = 2;

  in.ref.scale_x = 1.0f;
  in.ref.scale_w = 1.0f;
  in.ref.xq = {127, 1};
  in.ref.wq = {127, 0, 0, 1};
  in.ref.acc = {16129, 1};
  in.ref.y = {16129.0f, 1.0f};

  auto check_report = [&](
      const std::optional<WorkerAffinityReport>& report,
      std::size_t workers) {

    CPULP_CHECK(report.has_value());

    if (!report.has_value()) return;

    CPULP_CHECK(report->workers == workers);

    for (std::size_t r = 1; r <= workers; ++r) {
      CPULP_CHECK(
          report->worker_requested_cpu[r] ==
          session.cpu_map.cpu[r]);

      CPULP_CHECK(
          report->worker_observed_cpu[r] ==
          session.cpu_map.cpu[r]);
    }
  };

  PlacementEvidence evidence{};

  auto run_case = [&](
      ExecutorKind kind,
      PartitionKind partition,
      std::size_t requested_p,
      std::size_t active_p) {

    row.executor = kind;
    row.partition = partition;
    row.requested_p = requested_p;

    std::vector<SampleRecord> records;

    const Status result = run_config(
        row,
        session,
        in,
        0,
        &records,
        &evidence);

    CPULP_REQUIRE_IMPLEMENTED(result);
    CPULP_CHECK_OK(result);
    if (!result.ok()) return;

    CPULP_CHECK(
        evidence.acquire_status.has_value() &&
        evidence.acquire_status->ok());

    CPULP_CHECK(
        evidence.original_allowed.has_value());

    if (evidence.original_allowed.has_value()) {
      CPULP_CHECK(
          CPU_EQUAL(
              &original.bits,
              &evidence.original_allowed->bits));
    }

    CPULP_CHECK(
        evidence.caller_requested_cpu ==
        session.cpu_map.cpu[0]);

    CPULP_CHECK(
        evidence.caller_observed_cpu ==
        session.cpu_map.cpu[0]);

    CPULP_CHECK(
        evidence.start_status.has_value() &&
        evidence.start_status->ok());

    const std::size_t start_workers =
        kind == ExecutorKind::kPool
            ? requested_p - 1
            : 0;

    check_report(
        evidence.start_report,
        start_workers);

    CPULP_CHECK(
        evidence.release_status.has_value() &&
        evidence.release_status->ok());

    const SampleKind expected_kinds[] = {
        SampleKind::kValidationPre,
        SampleKind::kWarmup,
        SampleKind::kTimed,
        SampleKind::kTimed,
        SampleKind::kValidationPost
    };

    const std::int64_t expected_indices[] = {
        0, 0, 0, 1, 0
    };

    if (kind == ExecutorKind::kSpawn) {
      CPULP_CHECK(
          evidence.spawn_calls.size() == 5);

      for (std::size_t i = 0;
           i < evidence.spawn_calls.size() &&
           i < 5;
           ++i) {
        const SpawnCallPlacement& call =
            evidence.spawn_calls[i];

        CPULP_CHECK(
            call.sample_kind ==
            expected_kinds[i]);

        CPULP_CHECK(
            call.sample_index ==
            expected_indices[i]);

        CPULP_CHECK(call.active_p == active_p);
        CPULP_CHECK_OK(call.status);

        check_report(
            call.report,
            active_p - 1);
      }
    } else {
      CPULP_CHECK(evidence.spawn_calls.empty());
    }

    CpuSet restored{};

    const Status affinity_st =
        get_current_thread_affinity(&restored);

    CPULP_CHECK_OK(affinity_st);

    CPULP_CHECK(
        affinity_st.ok() &&
        CPU_EQUAL(&original.bits, &restored.bits));

    // Serialize actual evidence and parse it back.
    std::unique_ptr<
        std::FILE,
        decltype(&std::fclose)
    > file(
        std::tmpfile(),
        &std::fclose);

    CPULP_CHECK(file != nullptr);
    if (!file) return;

    const Status write_st = write_placement(
        file.get(),
        row,
        session,
        0,
        evidence);

    CPULP_CHECK_OK(write_st);
    if (!write_st.ok()) return;

    std::rewind(file.get());

    std::string line;

    int ch = 0;

    while ((ch = std::fgetc(file.get())) != EOF) {
      line.push_back(static_cast<char>(ch));

      if (ch == '\n') break;
    }

    CPULP_CHECK(!line.empty());
    CPULP_CHECK(
        !line.empty() && line.back() == '\n');

    CPULP_CHECK(
        std::fgetc(file.get()) == EOF);

    JsonValue json{};
    std::string error;

    const bool parsed = parse_json(
        line, &json, &error);

    CPULP_CHECK(parsed);
    if (!parsed) return;

    const JsonValue* calls =
        json.get("spawn_calls");

    CPULP_CHECK(
        calls != nullptr &&
        calls->type == JsonValue::Type::kArray);

    if (calls != nullptr) {
      CPULP_CHECK(
          calls->items.size() ==
          evidence.spawn_calls.size());
    }

    const JsonValue* observed =
        json.path("caller.observed_cpu");

    CPULP_CHECK(
        observed != nullptr &&
        observed->type == JsonValue::Type::kNumber &&
        observed->text ==
            std::to_string(session.cpu_map.cpu[0]));

    const JsonValue* release =
        json.path(
            "caller.release_status.error_code");

    CPULP_CHECK(
        release != nullptr &&
        release->text == "ok");

    const JsonValue* start =
        json.path("start_report.workers");

    CPULP_CHECK(
        start != nullptr &&
        start->text ==
            std::to_string(start_workers));

    if (calls != nullptr) {
      for (const JsonValue& call : calls->items) {
        const JsonValue* workers =
            call.path("report.workers");

        CPULP_CHECK(
            workers != nullptr &&
            workers->text ==
                std::to_string(active_p - 1));

        const JsonValue* entries =
            call.path("report.entries");

        CPULP_CHECK(
            entries != nullptr &&
            entries->items.size() ==
                active_p - 1);

        if (entries == nullptr) continue;

        for (std::size_t i = 0;
             i < entries->items.size() &&
             i < active_p - 1;
             ++i) {
          const JsonValue* cpu =
              entries->items[i].get(
                  "observed_cpu");

          CPULP_CHECK(
              cpu != nullptr &&
              cpu->text ==
                  std::to_string(
                      session.cpu_map.cpu[i + 1]));
        }
      }
    }

    CPULP_CHECK_OK(verify_block_inputs(in));
  };

  run_case(
      ExecutorKind::kDirect,
      PartitionKind::kNone,
      1, 1);

  run_case(
      ExecutorKind::kPool,
      PartitionKind::kN,
      2, 2);

  run_case(
      ExecutorKind::kSpawn,
      PartitionKind::kN,
      2, 2);

  run_case(
      ExecutorKind::kSpawn,
      PartitionKind::kM,
      2, 1);

  // Reuse the evidence object to check stale-state removal.
  run_case(
      ExecutorKind::kDirect,
      PartitionKind::kNone,
      1, 1);
}