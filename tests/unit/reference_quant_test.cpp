// tests/unit/reference_quant_test.cpp — WP-B4 (owner B). Self-tests of the reference
// quantizer (03 §3.1, §3.2, §3.5) and of the reference pipeline (03 §3.6).
// Not E0 IDs: run with  reference_quant_test --list / --case <ID>.
//
// Golden values were derived from the contract text only: by hand where exact, otherwise
// with a separate Python model of the same formulas (float32 emulated with struct). They do
// not come from, and were not compared with, the WP-A1 implementation.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "guarded_matrix.hpp"
#include "int64_gemm.hpp"
#include "quant_reference.hpp"
#include "test_harness.hpp"

using namespace cpulp;
using namespace cpulp::reference;
using cpulp::test::GuardedMatrix;

namespace {

const float kNaN = std::numeric_limits<float>::quiet_NaN();
const float kInf = std::numeric_limits<float>::infinity();

bool same_bits(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

}  // namespace

// 03 §3.1: s = max|t| / 127.0f in float; m == 0 -> 1.0; padding ignored.
CPULP_CASE("SELF-QREF-SCALE-01") {
  float s = -1.0f;
  const float a[4] = {0.5f, -1.27f, 0.25f, 0.0f};
  CPULP_CHECK_OK(reference_symmetric_scale(ConstF32View{a, 2, 2, 2}, &s));
  CPULP_CHECK(same_bits(s, 0x1.47ae14p-7f));  // float(1.27f / 127.0f)

  const float one[3] = {-0.25f, 1.0f, 0.5f};
  CPULP_CHECK_OK(reference_symmetric_scale(ConstF32View{one, 1, 3, 3}, &s));
  CPULP_CHECK(same_bits(s, 0x1.020408p-7f));  // 1.0f / 127.0f (also the A_SPEC §6.2 value)

  const float zeros[4] = {0.0f, -0.0f, 0.0f, 0.0f};
  CPULP_CHECK_OK(reference_symmetric_scale(ConstF32View{zeros, 2, 2, 2}, &s));
  CPULP_CHECK(s == 1.0f);

  // Padding (NaN) is not scanned; logical max is 2.54 -> 2.54f / 127.
  GuardedMatrix<float> g(2, 3, 5, kNaN);
  g.at(0, 0) = 1.0f;
  g.at(0, 1) = -2.54f;
  g.at(1, 2) = 0.5f;
  CPULP_CHECK_OK(reference_symmetric_scale(g.cview(), &s));
  CPULP_CHECK(same_bits(s, -2.54f / -127.0f));
  CPULP_CHECK(g.intact());
}

// 03 §3.1 step 1: any NaN / +-Inf -> kNonFiniteInput (even if it is not the max); *scale kept.
// Step 4: a scale that underflows to 0 -> kInvalidScale.
CPULP_CASE("SELF-QREF-SCALE-02") {
  for (float bad : {kNaN, kInf, -kInf}) {
    float x[3] = {0.5f, bad, 0.25f};
    float s = 42.0f;
    CPULP_EXPECT_CODE(reference_symmetric_scale(ConstF32View{x, 1, 3, 3}, &s),
                      ErrorCode::kNonFiniteInput);
    CPULP_CHECK(s == 42.0f);
  }
  float s = 42.0f;
  const float tiny_ok[1] = {0x1p-140f};
  CPULP_CHECK_OK(reference_symmetric_scale(ConstF32View{tiny_ok, 1, 1, 1}, &s));
  CPULP_CHECK(same_bits(s, 0x1p-147f));    // subnormal but > 0
  const float tiny_bad[1] = {-0x1p-149f};  // smallest subnormal: m / 127 rounds to 0
  s = 42.0f;
  CPULP_EXPECT_CODE(reference_symmetric_scale(ConstF32View{tiny_bad, 1, 1, 1}, &s),
                    ErrorCode::kInvalidScale);
  CPULP_CHECK(s == 42.0f);

  CPULP_EXPECT_CODE(reference_symmetric_scale(ConstF32View{tiny_ok, 1, 1, 1}, nullptr),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(reference_symmetric_scale(ConstF32View{nullptr, 1, 1, 1}, &s),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(reference_symmetric_scale(ConstF32View{tiny_ok, 1, 0, 1}, &s),
                    ErrorCode::kInvalidShape);
}

// 03 §3.2: std::round (half away from zero) and clamp to [-127, 127], never -128.
CPULP_CASE("SELF-QREF-QUANT-01") {
  const float x[10] = {2.5f,   -2.5f,  0.5f,    -0.5f,  1.4999f,
                       126.6f, 127.0f, -127.4f, 300.0f, -1000.0f};
  const std::int8_t want[10] = {3, -3, 1, -1, 1, 127, 127, -127, 127, -127};
  std::int8_t q[10] = {};
  CPULP_CHECK_OK(reference_quantize(ConstF32View{x, 1, 10, 10}, 1.0f, I8View{q, 1, 10, 10}));
  CPULP_CHECK(std::memcmp(q, want, sizeof(want)) == 0);

  // x / s overflows to +-Inf for a finite x and tiny s: clamp still gives +-127.
  const float big[2] = {1e38f, -1e38f};
  CPULP_CHECK_OK(reference_quantize(ConstF32View{big, 1, 2, 2}, 1e-30f, I8View{q, 1, 2, 2}));
  CPULP_CHECK(q[0] == 127 && q[1] == -127);

  // Padded q: logical elements written, padding sentinel kept.
  GuardedMatrix<std::int8_t> gq(2, 2, 4, std::int8_t{-128});
  const float x4[4] = {0.5f, -1.0f, 0.25f, 1.0f};
  CPULP_CHECK_OK(reference_quantize(ConstF32View{x4, 2, 2, 2}, 0x1.020408p-7f, gq.view()));
  CPULP_CHECK(gq.at(0, 0) == 64 && gq.at(0, 1) == -127 && gq.at(1, 0) == 32 && gq.at(1, 1) == 127);
  CPULP_CHECK(gq.intact());
}

// 03 §3.2 / §7.2: the quotient is x / s, not x * (1/s). For this pair the true division
// rounds to 0x1.d7fffep+4 = 29.499998 -> 29, while x * (1/s) gives exactly 29.5 -> 30.
CPULP_CASE("SELF-QREF-QUANT-02") {
  const float x = 0x1.09d494p-5f, s = 0x1.205bcp-10f;
  CPULP_CHECK(same_bits(x / s, 0x1.d7fffep+4f));  // fixture really is a boundary case
  CPULP_CHECK(same_bits(x * (1.0f / s), 0x1.d8p+4f));
  std::int8_t q = 0;
  CPULP_CHECK_OK(reference_quantize(ConstF32View{&x, 1, 1, 1}, s, I8View{&q, 1, 1, 1}));
  CPULP_CHECK(q == 29);
}

// Invalid scale -> kInvalidScale; non-finite x -> kNonFiniteInput; q untouched in both.
CPULP_CASE("SELF-QREF-QUANT-03") {
  const float x[2] = {0.5f, -0.5f};
  std::int8_t q[2] = {11, 22};
  for (float bad : {0.0f, -1.0f, kNaN, kInf, -kInf}) {
    CPULP_EXPECT_CODE(reference_quantize(ConstF32View{x, 1, 2, 2}, bad, I8View{q, 1, 2, 2}),
                      ErrorCode::kInvalidScale);
  }
  const float xn[2] = {0.5f, kNaN};
  CPULP_EXPECT_CODE(reference_quantize(ConstF32View{xn, 1, 2, 2}, 1.0f, I8View{q, 1, 2, 2}),
                    ErrorCode::kNonFiniteInput);
  CPULP_CHECK(q[0] == 11 && q[1] == 22);
  CPULP_EXPECT_CODE(reference_quantize(ConstF32View{x, 1, 2, 2}, 1.0f, I8View{q, 2, 1, 1}),
                    ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(reference_quantize(ConstF32View{x, 1, 2, 2}, 1.0f, I8View{nullptr, 1, 2, 2}),
                    ErrorCode::kInvalidArgument);
}

// 03 §3.5: y = float(int32 acc) * (scale_x * scale_w).
CPULP_CASE("SELF-QREF-DEQUANT-01") {
  const std::int64_t acc[4] = {0, 254, 381, -1};
  GuardedMatrix<float> y(2, 2, 3, kNaN);
  CPULP_CHECK_OK(reference_dequantize(acc, 2, 0.5f, 0.25f, y.view()));  // scale_xw = 0.125
  CPULP_CHECK(y.at(0, 0) == 0.0f && y.at(0, 1) == 31.75f && y.at(1, 0) == 47.625f &&
              y.at(1, 1) == -0.125f);
  CPULP_CHECK(y.intact());

  // int32 -> float rounds above 2^24 (round to nearest even); the extremes of int32 are allowed.
  const std::int64_t edge[3] = {16777217, INT32_MAX, INT32_MIN};
  float out[3] = {};
  CPULP_CHECK_OK(reference_dequantize(edge, 3, 1.0f, 1.0f, F32View{out, 1, 3, 3}));
  CPULP_CHECK(out[0] == 16777216.0f && out[1] == 2147483648.0f && out[2] == -2147483648.0f);
}

CPULP_CASE("SELF-QREF-DEQUANT-02") {
  float y[2] = {7.0f, 7.0f};
  const std::int64_t ok[2] = {1, 2};
  // Contract counterexample (03 §3.5 point 3): finite scales, infinite output.
  const float huge = 0x1.020408p+58f;
  CPULP_CHECK(same_bits(huge * huge, 0x1.040c2p+116f));
  const std::int64_t acc_big[1] = {16129};
  CPULP_EXPECT_CODE(reference_dequantize(acc_big, 1, huge, huge, F32View{y, 1, 1, 1}),
                    ErrorCode::kNonFiniteOutput);

  // Outside int32 -> kRangeViolation, y untouched.
  y[0] = y[1] = 7.0f;
  const std::int64_t over[2] = {1, std::int64_t{INT32_MAX} + 1};
  CPULP_EXPECT_CODE(reference_dequantize(over, 2, 1.0f, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kRangeViolation);
  const std::int64_t under[2] = {std::int64_t{INT32_MIN} - 1, 1};
  CPULP_EXPECT_CODE(reference_dequantize(under, 2, 1.0f, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kRangeViolation);
  CPULP_CHECK(y[0] == 7.0f && y[1] == 7.0f);

  // scale_xw must be finite and > 0: underflow to 0, NaN, negative.
  CPULP_EXPECT_CODE(reference_dequantize(ok, 2, 1e-30f, 1e-30f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_EXPECT_CODE(reference_dequantize(ok, 2, kNaN, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_EXPECT_CODE(reference_dequantize(ok, 2, -1.0f, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_CHECK(y[0] == 7.0f && y[1] == 7.0f);

  CPULP_EXPECT_CODE(reference_dequantize(nullptr, 2, 1.0f, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(reference_dequantize(ok, 1, 1.0f, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidStride);  // ld_acc < cols
}

// 03 §3.6 reference pipeline end to end on a 2x3 * 3x2 problem, every stage compared bitwise
// with values derived independently from the contract.
CPULP_CASE("SELF-QREF-PIPELINE-01") {
  const float x[6] = {0.1f, -0.73f, 0.42f, 1.0f, -0.05f, 0.333f};
  const float w[6] = {0.9f, -0.2f, -0.6f, 0.15f, 0.31f, 1.2f};
  float sx = 0.0f, sw = 0.0f;
  CPULP_CHECK_OK(reference_symmetric_scale(ConstF32View{x, 2, 3, 3}, &sx));
  CPULP_CHECK_OK(reference_symmetric_scale(ConstF32View{w, 3, 2, 2}, &sw));
  CPULP_CHECK(same_bits(sx, 0x1.020408p-7f));
  CPULP_CHECK(same_bits(sw, 0x1.359e7p-7f));

  std::int8_t xq[6] = {}, wq[6] = {};
  CPULP_CHECK_OK(reference_quantize(ConstF32View{x, 2, 3, 3}, sx, I8View{xq, 2, 3, 3}));
  CPULP_CHECK_OK(reference_quantize(ConstF32View{w, 3, 2, 2}, sw, I8View{wq, 3, 2, 2}));
  const std::int8_t want_xq[6] = {13, -93, 53, 127, -6, 42};
  const std::int8_t want_wq[6] = {95, -21, -64, 16, 33, 127};
  CPULP_CHECK(std::memcmp(xq, want_xq, 6) == 0);
  CPULP_CHECK(std::memcmp(wq, want_wq, 6) == 0);

  std::int64_t acc[4] = {};
  CPULP_CHECK_OK(int64_gemm_reference(ConstI8View{xq, 2, 3, 3}, ConstI8View{wq, 3, 2, 2}, acc, 2));
  CPULP_CHECK(acc[0] == 8936 && acc[1] == 4970 && acc[2] == 13835 && acc[3] == 2571);

  float y[4] = {};
  CPULP_CHECK_OK(reference_dequantize(acc, 2, sx, sw, F32View{y, 2, 2, 2}));
  CPULP_CHECK(same_bits(y[0], 0x1.5465ep-1f));
  CPULP_CHECK(same_bits(y[1], 0x1.7aa4aap-2f));
  CPULP_CHECK(same_bits(y[2], 0x1.0781eap+0f));
  CPULP_CHECK(same_bits(y[3], 0x1.87bf46p-3f));
}

// Review regressions (B4 review by A): individual scale validation and buffer size overflow.
CPULP_CASE("SELF-QREF-REGRESS-01") {
  float y[2] = {7.0f, 7.0f};
  const std::int64_t acc[2] = {1, 2};
  // Two negative scales give a positive product; each scale must be rejected on its own.
  CPULP_CHECK(-2.0f * -0.5f == 1.0f);
  CPULP_EXPECT_CODE(reference_dequantize(acc, 2, -2.0f, -0.5f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_EXPECT_CODE(reference_dequantize(acc, 2, 1.0f, 0.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_EXPECT_CODE(reference_dequantize(acc, 2, kInf, 1.0f, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_EXPECT_CODE(reference_dequantize(acc, 2, 1.0f, kNaN, F32View{y, 1, 2, 2}),
                    ErrorCode::kInvalidScale);
  CPULP_CHECK(y[0] == 7.0f && y[1] == 7.0f);  // nothing written

  // Raw acc buffer (rows x cols, stride ld_acc): extent overflow and int64 byte overflow.
  const std::size_t kSizeMax = std::numeric_limits<std::size_t>::max();
  CPULP_EXPECT_CODE(reference_dequantize(acc, kSizeMax, 1.0f, 1.0f, F32View{y, 2, 1, 1}),
                    ErrorCode::kSizeOverflow);
  CPULP_EXPECT_CODE(
      reference_dequantize(acc, std::size_t{1} << 61, 1.0f, 1.0f, F32View{y, 2, 1, 1}),
      ErrorCode::kSizeOverflow);  // extent 2^61 + 1 fits, * 8 bytes does not

  // Float view byte-size overflow (extent 2^62 + 1 fits, * sizeof(float) does not).
  float s = 42.0f;
  const ConstF32View huge{y, 2, 1, std::size_t{1} << 62};
  CPULP_EXPECT_CODE(reference_symmetric_scale(huge, &s), ErrorCode::kSizeOverflow);
  std::int8_t q[2] = {};
  CPULP_EXPECT_CODE(reference_quantize(huge, 1.0f, I8View{q, 2, 1, 1}), ErrorCode::kSizeOverflow);
  CPULP_CHECK(s == 42.0f);
}
