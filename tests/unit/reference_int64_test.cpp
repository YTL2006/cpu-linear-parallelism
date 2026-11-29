// tests/unit/reference_int64_test.cpp — WP-B4 (owner B). Self-tests of the INT64 oracle
// (03 §3.4). Not E0 IDs: run with  reference_int64_test --list / --case <ID>.
#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

#include "deterministic_rng.hpp"
#include "guarded_matrix.hpp"
#include "int64_gemm.hpp"
#include "test_harness.hpp"

using namespace cpulp;
using cpulp::reference::int64_gemm_reference;

// B_SPEC §6.5: hand-computed, with exact cancellation in (0,0).
CPULP_CASE("SELF-INT64-GOLDEN-01") {
  const std::int8_t xq[4] = {127, -127, 1, 2};
  const std::int8_t wq[4] = {127, 1, 127, -1};
  std::int64_t acc[4] = {99, 99, 99, 99};
  CPULP_CHECK_OK(int64_gemm_reference(ConstI8View{xq, 2, 2, 2}, ConstI8View{wq, 2, 2, 2}, acc, 2));
  CPULP_CHECK(acc[0] == 0);    // 127*127 + (-127)*127
  CPULP_CHECK(acc[1] == 254);  // 127*1 + (-127)*(-1)
  CPULP_CHECK(acc[2] == 381);  // 1*127 + 2*127
  CPULP_CHECK(acc[3] == -1);   // 1*1 + 2*(-1)
}

// Sums past INT32_MAX stay exact (the oracle is int64), and -128 is plain arithmetic.
CPULP_CASE("SELF-INT64-RANGE-01") {
  const std::size_t k = 133145;  // one above kMaxKForInt32 = 133144 (03 §3.4)
  std::vector<std::int8_t> x(k, 127), w(k, 127);
  std::int64_t acc = 0;
  CPULP_CHECK_OK(int64_gemm_reference(ConstI8View{x.data(), 1, k, k},
                                      ConstI8View{w.data(), k, 1, 1}, &acc, 1));
  CPULP_CHECK(acc == std::int64_t{133145} * 16129);  // 2,147,495,705 > INT32_MAX
  CPULP_CHECK(acc > INT32_MAX);

  std::fill(w.begin(), w.end(), static_cast<std::int8_t>(-127));
  CPULP_CHECK_OK(int64_gemm_reference(ConstI8View{x.data(), 1, k, k},
                                      ConstI8View{w.data(), k, 1, 1}, &acc, 1));
  CPULP_CHECK(acc == -std::int64_t{133145} * 16129);

  const std::int8_t m128[2] = {-128, -128};
  CPULP_CHECK_OK(
      int64_gemm_reference(ConstI8View{m128, 1, 2, 2}, ConstI8View{m128, 2, 1, 1}, &acc, 1));
  CPULP_CHECK(acc == 2 * 16384);
}

// Padded inputs and output: uses ld everywhere, never writes acc padding.
// Cross-check by an independent identity: sum_j acc[i][j] = sum_k xq[i][k] * (sum_j wq[k][j]).
CPULP_CASE("SELF-INT64-PADDED-01") {
  const std::size_t m = 5, k = 7, n = 6, ldx = 9, ldw = 8, lda = 10;
  test::DeterministicRng rng(20261126);
  test::GuardedMatrix<std::int8_t> x(m, k, ldx, std::int8_t{-128});
  test::GuardedMatrix<std::int8_t> w(k, n, ldw, std::int8_t{-128});
  for (std::size_t i = 0; i < m; ++i)
    for (std::size_t p = 0; p < k; ++p) x.at(i, p) = rng.next_int8_symmetric();
  for (std::size_t p = 0; p < k; ++p)
    for (std::size_t j = 0; j < n; ++j) w.at(p, j) = rng.next_int8_symmetric();

  const std::int64_t kSentinel = 0x5EED5EED5EEDLL;
  std::vector<std::int64_t> acc(m * lda, kSentinel);
  CPULP_CHECK_OK(int64_gemm_reference(x.cview(), w.cview(), acc.data(), lda));

  bool sums_match = true, padding_kept = true;
  for (std::size_t i = 0; i < m; ++i) {
    std::int64_t row_total = 0, identity = 0;
    for (std::size_t j = 0; j < n; ++j) row_total += acc[i * lda + j];
    for (std::size_t p = 0; p < k; ++p) {
      std::int64_t wsum = 0;
      for (std::size_t j = 0; j < n; ++j) wsum += w.at(p, j);
      identity += static_cast<std::int64_t>(x.at(i, p)) * wsum;
    }
    sums_match = sums_match && row_total == identity;
    for (std::size_t j = n; j < lda; ++j)
      padding_kept = padding_kept && acc[i * lda + j] == kSentinel;
  }
  CPULP_CHECK(sums_match);
  CPULP_CHECK(padding_kept);
  CPULP_CHECK(x.intact() && w.intact());  // inputs and their padding untouched
  // One element by hand, element (2,3).
  std::int64_t e23 = 0;
  for (std::size_t p = 0; p < k; ++p) e23 += static_cast<std::int64_t>(x.at(2, p)) * w.at(p, 3);
  CPULP_CHECK(acc[2 * lda + 3] == e23);
}

CPULP_CASE("SELF-INT64-INVALID-01") {
  std::int8_t buf[16] = {};
  std::int64_t acc[16] = {};
  const ConstI8View x{buf, 2, 3, 3}, w{buf, 3, 4, 4};
  CPULP_CHECK_OK(int64_gemm_reference(x, w, acc, 4));
  CPULP_EXPECT_CODE(int64_gemm_reference(x, w, nullptr, 4), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(int64_gemm_reference(ConstI8View{nullptr, 2, 3, 3}, w, acc, 4),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(int64_gemm_reference(ConstI8View{buf, 2, 2, 3}, w, acc, 4),
                    ErrorCode::kInvalidShape);  // K mismatch
  CPULP_EXPECT_CODE(int64_gemm_reference(ConstI8View{buf, 0, 3, 3}, w, acc, 4),
                    ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(int64_gemm_reference(x, w, acc, 3), ErrorCode::kInvalidStride);  // ld < N
  CPULP_EXPECT_CODE(int64_gemm_reference(ConstI8View{buf, 2, 3, 2}, w, acc, 4),
                    ErrorCode::kInvalidStride);  // xq.ld < xq.cols
}

// Review regressions (B4 review by A): int64 range guard and acc buffer size overflow.
// Every case returns before reading or writing any element, so tiny buffers are enough.
CPULP_CASE("SELF-INT64-REGRESS-01") {
  std::int8_t buf[4] = {};
  std::int64_t acc[4] = {5, 5, 5, 5};
  // K = 2^49 > INT64_MAX / 16384 = 2^49 - 1: the sum could overflow int64.
  const std::size_t k_too_big = std::size_t{1} << 49;
  CPULP_EXPECT_CODE(int64_gemm_reference(ConstI8View{buf, 1, k_too_big, k_too_big},
                                         ConstI8View{buf, k_too_big, 1, 1}, acc, 1),
                    ErrorCode::kRangeViolation);

  // acc buffer (M x N, stride ld): extent overflow and int64 byte overflow.
  const std::size_t kSizeMax = std::numeric_limits<std::size_t>::max();
  const ConstI8View x{buf, 2, 1, 1}, w{buf, 1, 1, 1};
  CPULP_EXPECT_CODE(int64_gemm_reference(x, w, acc, kSizeMax), ErrorCode::kSizeOverflow);
  CPULP_EXPECT_CODE(int64_gemm_reference(x, w, acc, std::size_t{1} << 61),
                    ErrorCode::kSizeOverflow);  // extent 2^61 + 1 fits, * 8 bytes does not
  CPULP_CHECK(acc[0] == 5 && acc[1] == 5);      // nothing written
}
