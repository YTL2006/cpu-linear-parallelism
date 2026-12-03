// tests/unit/matrix_test.cpp — E0-U-MAT-01 .. E0-U-MAT-10 (10 cases) (05). Owner: B (WP-B1).
// Case IDs must stay in sync with tests/e0_registry.tsv. Contract: E0_TESTS §3.1, API C1.
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

#include "test_harness.hpp"
#include "cpulp/matrix.hpp"
#include "guarded_matrix.hpp"
#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
#endif

using namespace cpulp;
using cpulp::test::GuardedMatrix;

namespace {

#if defined(CPULP_FAULT_INJECTION)
// Clears every injected fault when the scope ends (also on an early return).
struct FaultPlanGuard {
  FaultPlanGuard() = default;
  FaultPlanGuard(const FaultPlanGuard&) = delete;
  FaultPlanGuard& operator=(const FaultPlanGuard&) = delete;
  ~FaultPlanGuard() { testing::clear_fault_plan(); }
};
#endif

constexpr std::size_t kSizeMax = std::numeric_limits<std::size_t>::max();

std::size_t extent_or_max(std::size_t rows, std::size_t cols, std::size_t ld) {
  std::size_t e = kSizeMax;
  CPULP_CHECK_OK(required_extent(rows, cols, ld, &e));
  return e;
}

bool is_aligned_64(const void* p) {
  return reinterpret_cast<std::uintptr_t>(p) % 64 == 0;
}

}  // namespace

// required_extent: general values, rows = 1, ld = cols, ld > cols -> (rows-1)*ld + cols
CPULP_CASE("E0-U-MAT-01") {
  CPULP_CHECK(extent_or_max(2, 3, 4) == 7);          // B_SPEC §6.1
  CPULP_CHECK(extent_or_max(5, 7, 9) == 4 * 9 + 7);  // general
  CPULP_CHECK(extent_or_max(1, 5, 5) == 5);          // rows = 1
  CPULP_CHECK(extent_or_max(1, 5, 100) == 5);        // rows = 1: ld does not matter
  CPULP_CHECK(extent_or_max(4, 6, 6) == 24);         // ld = cols (dense)
  CPULP_CHECK(extent_or_max(4, 6, 8) == 30);         // ld > cols (padded)
  CPULP_CHECK(extent_or_max(1, 1, 1) == 1);
}

// Any dimension 0 -> kInvalidShape
CPULP_CASE("E0-U-MAT-02") {
  std::size_t e = 12345;
  CPULP_EXPECT_CODE(required_extent(0, 3, 4, &e), ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(required_extent(3, 0, 4, &e), ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(required_extent(0, 0, 0, &e), ErrorCode::kInvalidShape);
  CPULP_CHECK(e == 12345);  // output untouched on failure

  float buf[16] = {};
  CPULP_EXPECT_CODE(validate_view(F32View{buf, 0, 4, 4}, 16), ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(validate_view(F32View{buf, 4, 0, 4}, 16), ErrorCode::kInvalidShape);

  Matrix<float> m;
  CPULP_EXPECT_CODE(Matrix<float>::allocate(0, 4, 4, &m), ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(Matrix<float>::allocate(4, 0, 4, &m), ErrorCode::kInvalidShape);
  CPULP_CHECK(m.empty());
}

// ld < cols -> kInvalidStride
CPULP_CASE("E0-U-MAT-03") {
  std::size_t e = 12345;
  CPULP_EXPECT_CODE(required_extent(2, 4, 3, &e), ErrorCode::kInvalidStride);
  CPULP_EXPECT_CODE(required_extent(1, 4, 0, &e), ErrorCode::kInvalidStride);
  CPULP_CHECK(e == 12345);

  float buf[16] = {};
  CPULP_EXPECT_CODE(validate_view(F32View{buf, 2, 4, 3}, 16), ErrorCode::kInvalidStride);

  Matrix<float> m;
  CPULP_EXPECT_CODE(Matrix<float>::allocate(2, 4, 3, &m), ErrorCode::kInvalidStride);
  CPULP_CHECK(m.empty());
}

// Two distinct size_t overflows (B_SPEC §6.2)
CPULP_CASE("E0-U-MAT-04") {
  // (a) required_extent: (2-1)*SIZE_MAX + 1 overflows.
  std::size_t e = 12345;
  CPULP_EXPECT_CODE(required_extent(2, 1, kSizeMax, &e), ErrorCode::kSizeOverflow);
  CPULP_EXPECT_CODE(required_extent(kSizeMax, 2, 2, &e), ErrorCode::kSizeOverflow);
  CPULP_CHECK(e == 12345);

  // (b) allocate: extent 2^63 + 1 fits, capacity rows*ld = 2^64 does not.
  static_assert(sizeof(std::size_t) == 8, "fixture assumes 64-bit size_t");
  const std::size_t ld = std::size_t{1} << 63;
  CPULP_CHECK(extent_or_max(2, 1, ld) == ld + 1);  // proves only the capacity overflows
  Matrix<std::int8_t> m;
  CPULP_EXPECT_CODE(Matrix<std::int8_t>::allocate(2, 1, ld, &m), ErrorCode::kSizeOverflow);
  CPULP_CHECK(m.empty());
}

// View extent > capacity -> kInsufficientCapacity
CPULP_CASE("E0-U-MAT-05") {
  float buf[8] = {};
  // extent(2,3,4) = 7
  CPULP_CHECK_OK(validate_view(F32View{buf, 2, 3, 4}, 8));
  CPULP_CHECK_OK(validate_view(F32View{buf, 2, 3, 4}, 7));  // exactly fits
  CPULP_EXPECT_CODE(validate_view(F32View{buf, 2, 3, 4}, 6), ErrorCode::kInsufficientCapacity);
  CPULP_EXPECT_CODE(validate_view(ConstF32View{buf, 3, 3, 4}, 8),
                    ErrorCode::kInsufficientCapacity);  // extent 11
  std::int32_t ibuf[4] = {};
  CPULP_EXPECT_CODE(validate_view(I32View{ibuf, 1, 5, 5}, 4), ErrorCode::kInsufficientCapacity);
  CPULP_EXPECT_CODE(validate_view(F32View{nullptr, 1, 1, 1}, 8), ErrorCode::kInvalidArgument);
}

// validate_gemm_*: K mismatch, Y shape wrong -> kInvalidShape; overlap -> kAliasing
CPULP_CASE("E0-U-MAT-06") {
  // X: 2x3, W: 3x4, Y: 2x4, all dense in separate buffers.
  float xb[6] = {}, wb[12] = {}, yb[8] = {};
  const ConstF32View x{xb, 2, 3, 3};
  const ConstF32View w{wb, 3, 4, 4};
  const F32View y{yb, 2, 4, 4};

  Shape s{99, 99, 99};
  CPULP_CHECK_OK(validate_gemm_fp32(x, w, y, &s));
  CPULP_CHECK(s.m == 2 && s.k == 3 && s.n == 4);

  Shape untouched{7, 7, 7};
  // K mismatch: x.cols != w.rows
  CPULP_EXPECT_CODE(validate_gemm_fp32(ConstF32View{xb, 2, 2, 3}, w, y, &untouched),
                    ErrorCode::kInvalidShape);
  // Y rows wrong, Y cols wrong
  CPULP_EXPECT_CODE(validate_gemm_fp32(x, w, F32View{yb, 1, 4, 4}, &untouched),
                    ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(validate_gemm_fp32(x, w, F32View{yb, 2, 3, 4}, &untouched),
                    ErrorCode::kInvalidShape);
  CPULP_CHECK(untouched.m == 7 && untouched.k == 7 && untouched.n == 7);

  // Overlap: one big buffer, Y placed relative to X / W.
  float big[64] = {};
  const ConstF32View xs{big, 2, 3, 3};        // bytes [0, 24)
  const ConstF32View ws{big + 16, 3, 4, 4};   // elems [16, 28)
  const F32View y_far{big + 40, 2, 4, 4};     // elems [40, 48): no overlap
  CPULP_CHECK_OK(validate_gemm_fp32(xs, ws, y_far, &s));
  // Partial overlap with X: Y starts at elem 4, X ends at elem 6.
  CPULP_EXPECT_CODE(validate_gemm_fp32(xs, ws, F32View{big + 4, 2, 4, 4}, &s),
                    ErrorCode::kAliasing);
  // Partial overlap with W: Y ends inside W.
  CPULP_EXPECT_CODE(validate_gemm_fp32(xs, ws, F32View{big + 10, 2, 4, 4}, &s),
                    ErrorCode::kAliasing);
  // Fully identical to W (same data, W is 3x4 -> use a 3x4 problem)
  {
    float xb3[9] = {};
    CPULP_EXPECT_CODE(validate_gemm_fp32(ConstF32View{xb3, 3, 3, 3}, ws,
                                         F32View{big + 16, 3, 4, 4}, &s),
                      ErrorCode::kAliasing);
  }
  // Adjacent (Y starts exactly where X ends) is not an overlap.
  CPULP_CHECK_OK(validate_gemm_fp32(xs, ConstF32View{big + 32, 3, 4, 4},
                                    F32View{big + 6, 2, 4, 4}, &s));

  // INT8 variant: same rules.
  std::int8_t xq[6] = {}, wq[12] = {};
  std::int32_t acc[8] = {};
  CPULP_CHECK_OK(validate_gemm_i8(ConstI8View{xq, 2, 3, 3}, ConstI8View{wq, 3, 4, 4},
                                  I32View{acc, 2, 4, 4}, &s));
  CPULP_CHECK(s.m == 2 && s.k == 3 && s.n == 4);
  CPULP_EXPECT_CODE(validate_gemm_i8(ConstI8View{xq, 2, 2, 3}, ConstI8View{wq, 3, 4, 4},
                                     I32View{acc, 2, 4, 4}, &s),
                    ErrorCode::kInvalidShape);
  // acc overlapping xq: reinterpret part of one int32 buffer as int8.
  std::int32_t shared[16] = {};
  auto* shared_i8 = reinterpret_cast<std::int8_t*>(shared);
  CPULP_EXPECT_CODE(validate_gemm_i8(ConstI8View{shared_i8, 2, 3, 3}, ConstI8View{wq, 3, 4, 4},
                                     I32View{shared, 2, 4, 4}, &s),
                    ErrorCode::kAliasing);

  // ranges_overlap directly
  CPULP_CHECK(ranges_overlap(ByteRange{big, 8}, ByteRange{big + 1, 8}));
  CPULP_CHECK(!ranges_overlap(ByteRange{big, 8}, ByteRange{big + 2, 8}));  // adjacent
  CPULP_CHECK(!ranges_overlap(ByteRange{big, 0}, ByteRange{big, 8}));      // empty range
}

// Matrix::allocate: 64-byte aligned; move leaves source empty; capacity = rows*ld
CPULP_CASE("E0-U-MAT-07") {
  Matrix<float> a;
  CPULP_CHECK(a.empty());
  CPULP_CHECK_OK(Matrix<float>::allocate(3, 5, 8, &a));
  CPULP_CHECK(!a.empty());
  CPULP_CHECK(is_aligned_64(a.view().data));
  CPULP_CHECK(a.capacity_elements() == 24);
  const F32View av = a.view();
  CPULP_CHECK(av.rows == 3 && av.cols == 5 && av.ld == 8);
  CPULP_CHECK_OK(validate_view(av, a.capacity_elements()));

  float* const original = av.data;
  Matrix<float> b(std::move(a));
  CPULP_CHECK(a.empty());
  CPULP_CHECK(a.capacity_elements() == 0);
  CPULP_CHECK(b.view().data == original);
  CPULP_CHECK(b.capacity_elements() == 24);

  Matrix<float> c;
  CPULP_CHECK_OK(Matrix<float>::allocate(1, 1, 1, &c));
  c = std::move(b);  // frees c's old buffer (ASan would flag a leak otherwise)
  CPULP_CHECK(b.empty());
  CPULP_CHECK(c.view().data == original);
  const Matrix<float>& cref = c;
  CPULP_CHECK(cref.view().data == original && cref.view().ld == 8);

  // Other element types are also 64-byte aligned.
  Matrix<std::int8_t> i8;
  CPULP_CHECK_OK(Matrix<std::int8_t>::allocate(7, 3, 5, &i8));
  CPULP_CHECK(is_aligned_64(i8.view().data));
  CPULP_CHECK(i8.capacity_elements() == 35);
  Matrix<std::int32_t> i32;
  CPULP_CHECK_OK(Matrix<std::int32_t>::allocate(2, 9, 16, &i32));
  CPULP_CHECK(is_aligned_64(i32.view().data));
  CPULP_CHECK(i32.capacity_elements() == 32);
}

// zero_logical on a padded view: logical elements 0; padding sentinel and canaries unchanged
CPULP_CASE("E0-U-MAT-08") {
  {
    GuardedMatrix<float> g(3, 5, 8, -7.25f);
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t j = 0; j < 5; ++j) g.at(i, j) = 1.5f + static_cast<float>(i * 5 + j);
    zero_logical(g.view());
    bool all_zero = true;
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t j = 0; j < 5; ++j) all_zero = all_zero && g.at(i, j) == 0.0f;
    CPULP_CHECK(all_zero);
    CPULP_CHECK(g.intact());
  }
  {
    GuardedMatrix<std::int8_t> g(4, 3, 7, std::int8_t{-99});
    for (std::size_t i = 0; i < 4; ++i)
      for (std::size_t j = 0; j < 3; ++j) g.at(i, j) = 5;
    zero_logical(g.view());
    bool all_zero = true;
    for (std::size_t i = 0; i < 4; ++i)
      for (std::size_t j = 0; j < 3; ++j) all_zero = all_zero && g.at(i, j) == 0;
    CPULP_CHECK(all_zero);
    CPULP_CHECK(g.intact());
  }
  {
    GuardedMatrix<std::int32_t> g(2, 6, 9, 0x5A5A5A5A);
    for (std::size_t i = 0; i < 2; ++i)
      for (std::size_t j = 0; j < 6; ++j) g.at(i, j) = -123456;
    zero_logical(g.view());
    bool all_zero = true;
    for (std::size_t i = 0; i < 2; ++i)
      for (std::size_t j = 0; j < 6; ++j) all_zero = all_zero && g.at(i, j) == 0;
    CPULP_CHECK(all_zero);
    CPULP_CHECK(g.intact());
  }
}

// validate_finite: NaN, +Inf, -Inf at first / last / middle; NaN only in padding -> OK
CPULP_CASE("E0-U-MAT-09") {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  GuardedMatrix<float> g(3, 4, 6, nan);  // padding holds NaN
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 4; ++j) g.at(i, j) = 0.25f * static_cast<float>(i + j) - 1.0f;

  CPULP_CHECK_OK(validate_finite(g.cview()));  // only padding is NaN

  const float bad_values[3] = {nan, inf, -inf};
  const std::size_t positions[3][2] = {{0, 0}, {2, 3}, {1, 2}};  // first, last, middle
  for (float bad : bad_values) {
    for (const auto& pos : positions) {
      const float saved = g.at(pos[0], pos[1]);
      g.at(pos[0], pos[1]) = bad;
      CPULP_EXPECT_CODE(validate_finite(g.cview()), ErrorCode::kNonFiniteInput);
      g.at(pos[0], pos[1]) = saved;
    }
  }
  CPULP_CHECK_OK(validate_finite(g.cview()));
  CPULP_CHECK(g.intact());
}

// allocate: (a) out non-empty, (b) bytes overflow, (c) injected posix_memalign failure
CPULP_CASE("E0-U-MAT-10") {
  // (a) non-null, non-empty out -> kInvalidArgument, existing buffer kept
  Matrix<float> m;
  CPULP_CHECK_OK(Matrix<float>::allocate(2, 2, 2, &m));
  float* const before = m.view().data;
  CPULP_EXPECT_CODE(Matrix<float>::allocate(4, 4, 4, &m), ErrorCode::kInvalidArgument);
  CPULP_CHECK(m.view().data == before && m.view().rows == 2 && m.capacity_elements() == 4);
  CPULP_EXPECT_CODE(Matrix<float>::allocate(1, 1, 1, nullptr), ErrorCode::kInvalidArgument);

  // (b) rows*ld = 2^62 fits; rows*ld*sizeof(float) = 2^64 does not.
  static_assert(sizeof(std::size_t) == 8, "fixture assumes 64-bit size_t");
  const std::size_t ld = kSizeMax / sizeof(float) + 1;
  CPULP_CHECK(ld == (std::size_t{1} << 62));
  Matrix<float> big;
  CPULP_EXPECT_CODE(Matrix<float>::allocate(1, 1, ld, &big), ErrorCode::kSizeOverflow);
  CPULP_CHECK(big.empty());

#if defined(CPULP_FAULT_INJECTION)
  // (c) simulated posix_memalign failure via FaultPlan::fail_aligned_alloc (C's set_fault_plan
  // sets the Core bridge, allocate reads it). Only fault-injection builds (dev-*) run this;
  // candidate runs (a)(b) only (E0_TESTS MAT-10).
  {
    FaultPlanGuard guard;  // the flag is sticky: always cleared, even if a check fails
    testing::FaultPlan plan;
    plan.fail_aligned_alloc = true;
    testing::set_fault_plan(plan);

    // Empty out: kAllocationFailed, nothing allocated, *out unchanged.
    Matrix<float> failed;
    CPULP_EXPECT_CODE(Matrix<float>::allocate(4, 3, 5, &failed), ErrorCode::kAllocationFailed);
    CPULP_CHECK(failed.empty() && failed.view().data == nullptr && failed.capacity_elements() == 0);
    Matrix<std::int8_t> failed_i8;
    CPULP_EXPECT_CODE(Matrix<std::int8_t>::allocate(1, 1, 1, &failed_i8),
                      ErrorCode::kAllocationFailed);
    CPULP_CHECK(failed_i8.empty());

    // The earlier argument / overflow checks still come first (order: (a), (b), then (c)).
    CPULP_EXPECT_CODE(Matrix<float>::allocate(4, 4, 4, &m), ErrorCode::kInvalidArgument);
    CPULP_CHECK(m.view().data == before && m.capacity_elements() == 4);
    CPULP_EXPECT_CODE(Matrix<float>::allocate(1, 1, ld, &big), ErrorCode::kSizeOverflow);

    // Clearing the plan restores normal allocation.
    testing::clear_fault_plan();
    Matrix<float> ok;
    CPULP_CHECK_OK(Matrix<float>::allocate(4, 3, 5, &ok));
    CPULP_CHECK(!ok.empty() && is_aligned_64(ok.view().data));
  }
#endif
}
