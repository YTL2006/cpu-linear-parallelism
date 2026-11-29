// tests/reference/int64_gemm.cpp — WP-B4 (owner B). Independent INT64 oracle (03 §3.4).
//
// acc[i*ld + j] = sum_k int64(xq[i][k]) * int64(wq[k][j]), written (not accumulated) into
// the logical elements of acc; acc padding (j >= N) is never touched.
//
// Independence: plain i -> j -> k loops in int64, no cpulp kernel, no INT8 range checks.
// It is pure arithmetic, so it also accepts -128 (the kernel's callers exclude it).
//
// Range guard: every |product| <= 128 * 128 = 16384, so the sum cannot overflow int64 when
// K <= INT64_MAX / 16384 (= 2^49 - 1). Larger K returns kRangeViolation before any work.
// Layout: xq and wq are checked with view_byte_range; the raw acc buffer is checked with
// required_extent(M, N, ld) plus a byte-size check for int64, before anything is written.
#include "int64_gemm.hpp"

#include <limits>

namespace cpulp::reference {

namespace {
constexpr std::int64_t kMaxAbsProduct = 128 * 128;
constexpr std::size_t kMaxK =
    static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max() / kMaxAbsProduct);
}  // namespace

Status int64_gemm_reference(const ConstI8View& xq, const ConstI8View& wq, std::int64_t* acc,
                            std::size_t ld) noexcept {
  constexpr const char* kSite = "reference.int64_gemm";
  if (acc == nullptr || xq.data == nullptr || wq.data == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, kSite};
  }
  ByteRange range;
  Status st = view_byte_range(xq, &range);
  if (!st.ok()) return st;
  st = view_byte_range(wq, &range);
  if (!st.ok()) return st;
  if (xq.cols != wq.rows) return Status{ErrorCode::kInvalidShape, 0, kSite};

  std::size_t acc_extent = 0;
  st = required_extent(xq.rows, wq.cols, ld, &acc_extent);  // ld < N -> kInvalidStride
  if (!st.ok()) return st;
  if (acc_extent > std::numeric_limits<std::size_t>::max() / sizeof(std::int64_t)) {
    return Status{ErrorCode::kSizeOverflow, 0, kSite};
  }
  if (xq.cols > kMaxK) return Status{ErrorCode::kRangeViolation, 0, kSite};

  const std::size_t m = xq.rows, k = xq.cols, n = wq.cols;
  for (std::size_t i = 0; i < m; ++i) {
    for (std::size_t j = 0; j < n; ++j) {
      std::int64_t sum = 0;
      for (std::size_t p = 0; p < k; ++p) {
        sum += static_cast<std::int64_t>(xq.data[i * xq.ld + p]) *
               static_cast<std::int64_t>(wq.data[p * wq.ld + j]);
      }
      acc[i * ld + j] = sum;
    }
  }
  return Status{};
}

}  // namespace cpulp::reference
