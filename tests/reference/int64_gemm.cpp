// tests/reference/int64_gemm.cpp — WP-B4 (owner B). Independent INT64 oracle (03 §3.4).
//
// acc[i*ld + j] = sum_k int64(xq[i][k]) * int64(wq[k][j]), written (not accumulated) into
// the logical elements of acc; acc padding (j >= N) is never touched.
//
// Independence: plain i -> j -> k loops in int64, no cpulp kernel, no INT8 range checks.
// It is pure arithmetic, so it also accepts -128 (the kernel's callers exclude it).
// Every |product| <= 128*128 and K is a size_t, so the sum fits in int64 for any K < 2^49.
#include "int64_gemm.hpp"

namespace cpulp::reference {

Status int64_gemm_reference(const ConstI8View& xq, const ConstI8View& wq, std::int64_t* acc,
                            std::size_t ld) noexcept {
  constexpr const char* kSite = "reference.int64_gemm";
  if (acc == nullptr || xq.data == nullptr || wq.data == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, kSite};
  }
  std::size_t extent = 0;
  Status st = required_extent(xq.rows, xq.cols, xq.ld, &extent);
  if (!st.ok()) return st;
  st = required_extent(wq.rows, wq.cols, wq.ld, &extent);
  if (!st.ok()) return st;
  if (xq.cols != wq.rows) return Status{ErrorCode::kInvalidShape, 0, kSite};
  if (ld < wq.cols) return Status{ErrorCode::kInvalidStride, 0, kSite};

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
