// tests/unit/reference_tolerance_test.cpp — WP-B4 (owner B). Self-tests of the FP32
// tolerance tool (03 §2.2, §2.2.1). Not E0 IDs: run with
//   reference_tolerance_test --list / --case <ID>.
// r and a are written by hand here, so these tests do not depend on fp64_gemm_reference.
#include <cmath>
#include <limits>

#include "fp32_tolerance.hpp"
#include "guarded_matrix.hpp"
#include "test_harness.hpp"

using namespace cpulp;
using namespace cpulp::reference;

namespace {
const float kNaN = std::numeric_limits<float>::quiet_NaN();
}

// B_SPEC §6.4 golden case: X=[[1,2,3],[-1,0.5,4]], W=[[0.5,-1],[2,0],[-3,1]], K=3.
// Every product and partial sum is exact in float, so y == r and both bounds pass.
CPULP_CASE("SELF-TOL-GOLDEN-01") {
  const float y[4] = {-4.5f, 2.0f, -11.5f, 5.0f};
  const double r[4] = {-4.5, 2.0, -11.5, 5.0};
  const double a[4] = {13.5, 4.0, 16.5, 5.0};  // sum |x*w|, e.g. 0.5 + 4 + 9 = 13.5
  ToleranceReport rep;
  CPULP_CHECK_OK(check_fp32_result(ConstF32View{y, 2, 2, 2}, r, a, 2, 3, true, &rep));
  CPULP_CHECK(rep.checked == 4 && rep.non_finite == 0 && rep.gamma_violations == 0 &&
              rep.fixed_violations == 0);
}

// The gamma bound and the fixed tolerance are counted separately.
CPULP_CASE("SELF-TOL-BOUNDS-01") {
  ToleranceReport rep;
  // (0,0) off by 1e-4: gamma_6 * 13.5 + 1e-5 ~ 1.48e-5 fails; fixed 1e-5 + 1e-4*4.5 = 4.6e-4
  // passes.
  const float y1[1] = {-4.4999f};
  const double r1[1] = {-4.5}, a1[1] = {13.5};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y1, 1, 1, 1}, r1, a1, 1, 3, true, &rep),
                    ErrorCode::kValidationFailed);
  CPULP_CHECK(rep.gamma_violations == 1 && rep.fixed_violations == 0);

  // Heavy cancellation: r = 0, a = 1000, K = 4. |y| = 2e-4 is inside gamma_8 * 1000 ~ 4.8e-4
  // but outside the fixed 1e-5: only the fixed tolerance fails.
  const float y2[1] = {2e-4f};
  const double r2[1] = {0.0}, a2[1] = {1000.0};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y2, 1, 1, 1}, r2, a2, 1, 4, true, &rep),
                    ErrorCode::kValidationFailed);
  CPULP_CHECK(rep.gamma_violations == 0 && rep.fixed_violations == 1);
  // Same element with the fixed tolerance off (large-K style gate): passes.
  CPULP_CHECK_OK(check_fp32_result(ConstF32View{y2, 1, 1, 1}, r2, a2, 1, 4, false, &rep));
  CPULP_CHECK(rep.fixed_violations == 0);

  // K = 8192: gamma_16384 ~ 9.78e-4 (03 §2.2). With a = 1000, r = 0 the bound is ~0.978.
  const double r3[2] = {0.0, 0.0}, a3[2] = {1000.0, 1000.0};
  const float y3[2] = {0.97f, 0.99f};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y3, 1, 2, 2}, r3, a3, 2, 8192, false, &rep),
                    ErrorCode::kValidationFailed);
  CPULP_CHECK(rep.checked == 2 && rep.gamma_violations == 1);  // only 0.99 fails
}

// Non-finite y -> kNonFiniteOutput; a NaN in r or a never passes; padding is ignored.
CPULP_CASE("SELF-TOL-NONFINITE-01") {
  ToleranceReport rep;
  const double r[2] = {1.0, 1.0}, a[2] = {1.0, 1.0};
  const float y_nan[2] = {1.0f, kNaN};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y_nan, 1, 2, 2}, r, a, 2, 3, true, &rep),
                    ErrorCode::kNonFiniteOutput);
  CPULP_CHECK(rep.non_finite == 1 && rep.checked == 2);

  const float y_ok[2] = {1.0f, 1.0f};
  // A broken reference (NaN in r or a) is rejected explicitly, never compared.
  const double r_nan[2] = {1.0, std::nan("")};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y_ok, 1, 2, 2}, r_nan, a, 2, 3, false, &rep),
                    ErrorCode::kInvalidArgument);
  const double a_nan[2] = {std::nan(""), 1.0};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y_ok, 1, 2, 2}, r, a_nan, 2, 3, false, &rep),
                    ErrorCode::kInvalidArgument);

  // Padded y with NaN padding and padded r / a (ldr = 3): only logical elements are checked.
  cpulp::test::GuardedMatrix<float> g(2, 2, 4, kNaN);
  g.at(0, 0) = 1.0f;
  g.at(0, 1) = 2.0f;
  g.at(1, 0) = 3.0f;
  g.at(1, 1) = 4.0f;
  const double rp[6] = {1.0, 2.0, -99.0, 3.0, 4.0, -99.0}, ap[6] = {1, 2, 0, 3, 4, 0};
  CPULP_CHECK_OK(check_fp32_result(g.cview(), rp, ap, 3, 2, true, &rep));
  CPULP_CHECK(rep.checked == 4 && rep.non_finite == 0);
}

// Argument and gamma-domain errors (03 §2.2: 2K*u < 1, i.e. K <= 8,388,607).
CPULP_CASE("SELF-TOL-INVALID-01") {
  ToleranceReport rep;
  const float y[1] = {1.0f};
  const double r[1] = {1.0}, a[1] = {1.0};
  const ConstF32View v{y, 1, 1, 1};
  CPULP_CHECK_OK(check_fp32_result(v, r, a, 1, 8388607, false, &rep));
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a, 1, 8388608, false, &rep),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a, 1, 0, false, &rep), ErrorCode::kInvalidArgument);
  CPULP_CHECK_OK(check_fp32_result(v, r, a, 1, 64, true, &rep));
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a, 1, 65, true, &rep), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(v, nullptr, a, 1, 3, true, &rep),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(v, r, nullptr, 1, 3, true, &rep),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a, 1, 3, true, nullptr), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y, 1, 2, 2}, r, a, 1, 3, true, &rep),
                    ErrorCode::kInvalidStride);  // ldr < cols
}

// 03 §2.2.1 / B_SPEC §6.4: K = 1, y0 = 2^20, x = 0.1f, w = 0.2f. The correct no-FMA kernel
// leaves y = 2^20 (the product is below half an ulp). The plain gate wrongly fails it; the
// from-start bound gamma_4 * (|y0| + a) + 1e-5 ~ 0.25 passes it.
CPULP_CASE("SELF-TOL-START-01") {
  const float y0[1] = {1048576.0f};
  const float y[1] = {1048576.0f};
  const double prod = static_cast<double>(0.1f) * static_cast<double>(0.2f);
  const double r[1] = {prod}, a[1] = {prod};
  ToleranceReport rep;
  CPULP_CHECK_OK(check_fp32_result_from_start(ConstF32View{y, 1, 1, 1}, ConstF32View{y0, 1, 1, 1},
                                              r, a, 1, 1, &rep));
  CPULP_CHECK(rep.checked == 1 && rep.gamma_violations == 0);

  // The old bound applied to r' would reject the correct result (why F32-04 needs this tool).
  const double r_prime[1] = {1048576.0 + prod};
  CPULP_EXPECT_CODE(check_fp32_result(ConstF32View{y, 1, 1, 1}, r_prime, a, 1, 1, false, &rep),
                    ErrorCode::kValidationFailed);

  // A wrong kernel result 1 ulp-ish away (y = 2^20 + 1) is far outside 0.25: rejected.
  const float y_bad[1] = {1048577.0f};
  CPULP_EXPECT_CODE(check_fp32_result_from_start(ConstF32View{y_bad, 1, 1, 1},
                                                 ConstF32View{y0, 1, 1, 1}, r, a, 1, 1, &rep),
                    ErrorCode::kValidationFailed);

  // Domain (2K+2)u < 1 -> K <= 8,388,606; non-finite y0 and shape mismatch are errors.
  CPULP_CHECK_OK(check_fp32_result_from_start(ConstF32View{y, 1, 1, 1}, ConstF32View{y0, 1, 1, 1},
                                              r, a, 1, 8388606, &rep));
  CPULP_EXPECT_CODE(check_fp32_result_from_start(ConstF32View{y, 1, 1, 1},
                                                 ConstF32View{y0, 1, 1, 1}, r, a, 1, 8388607, &rep),
                    ErrorCode::kInvalidArgument);
  const float y0_nan[1] = {kNaN};
  CPULP_EXPECT_CODE(check_fp32_result_from_start(ConstF32View{y, 1, 1, 1},
                                                 ConstF32View{y0_nan, 1, 1, 1}, r, a, 1, 1, &rep),
                    ErrorCode::kInvalidArgument);
  const float y0_two[2] = {1.0f, 1.0f};
  CPULP_EXPECT_CODE(check_fp32_result_from_start(ConstF32View{y, 1, 1, 1},
                                                 ConstF32View{y0_two, 1, 2, 2}, r, a, 1, 1, &rep),
                    ErrorCode::kInvalidShape);
}

// Review regressions (B4 review by A): K wrap-around, non-finite / negative references, and
// reference-buffer extent / byte-size overflow. All rejected before any element is read.
CPULP_CASE("SELF-TOL-REGRESS-01") {
  ToleranceReport rep;
  const float y[1] = {1.0f};
  const float y0[1] = {1.0f};
  const double r[1] = {1.0}, a[1] = {1.0};
  const ConstF32View v{y, 1, 1, 1}, v0{y0, 1, 1, 1};
  const std::size_t kSizeMax = std::numeric_limits<std::size_t>::max();

  // 2*K and 2*K+2 wrap around in size_t; before the fix these slipped past the domain check.
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a, 1, kSizeMax / 2 + 1, false, &rep),
                    ErrorCode::kInvalidArgument);  // 2K wraps to 0
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a, 1, kSizeMax, false, &rep),
                    ErrorCode::kInvalidArgument);  // 2K wraps to SIZE_MAX - 1
  CPULP_EXPECT_CODE(check_fp32_result_from_start(v, v0, r, a, 1, kSizeMax / 2, &rep),
                    ErrorCode::kInvalidArgument);  // 2K + 2 wraps to 0
  CPULP_EXPECT_CODE(check_fp32_result_from_start(v, v0, r, a, 1, kSizeMax, &rep),
                    ErrorCode::kInvalidArgument);

  // Infinite or negative references are rejected in both checkers (diff = bound = +Inf must
  // never count as "within").
  const double inf = std::numeric_limits<double>::infinity();
  const double r_inf[1] = {inf}, a_inf[1] = {inf}, a_neg[1] = {-1.0};
  CPULP_EXPECT_CODE(check_fp32_result(v, r_inf, a_inf, 1, 3, false, &rep),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a_inf, 1, 3, false, &rep), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result(v, r, a_neg, 1, 3, false, &rep), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result_from_start(v, v0, r_inf, a_inf, 1, 3, &rep),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(check_fp32_result_from_start(v, v0, r, a_neg, 1, 3, &rep),
                    ErrorCode::kInvalidArgument);

  // Reference buffer layout (rows x cols with stride ldr): extent overflow and byte overflow.
  const float y2[2] = {1.0f, 1.0f};
  const ConstF32View v2{y2, 2, 1, 1};
  CPULP_EXPECT_CODE(check_fp32_result(v2, r, a, kSizeMax, 3, false, &rep),
                    ErrorCode::kSizeOverflow);  // (2-1)*SIZE_MAX + 1 overflows
  CPULP_EXPECT_CODE(check_fp32_result(v2, r, a, std::size_t{1} << 61, 3, false, &rep),
                    ErrorCode::kSizeOverflow);  // extent 2^61 + 1 fits, * sizeof(double) does not
  // y view byte-size overflow: extent 2^62 + 1 fits, * sizeof(float) does not.
  CPULP_EXPECT_CODE(
      check_fp32_result(ConstF32View{y2, 2, 1, std::size_t{1} << 62}, r, a, 1, 3, false, &rep),
      ErrorCode::kSizeOverflow);
}
