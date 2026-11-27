// Runner Phase 2 W3 validation regression tests (owner A).
// Synthetic reference fixtures; independent of WP-B2/B3/B4.

#include <cmath>
#include <cstring>
#include <limits>

#include "bench/validation.hpp"
#include "test_harness.hpp"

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