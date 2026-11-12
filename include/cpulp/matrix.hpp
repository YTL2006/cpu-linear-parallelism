// include/cpulp/matrix.hpp — MatrixView / Matrix / Shape (02 C1).
// Declaration: A (WP-0). Implementation: B (WP-B1, src/core/matrix.cpp). Changes need a CCR.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cpulp/status.hpp"

namespace cpulp {

template <class T>
struct MatrixView {
  T* data = nullptr;          // borrowed; const T for read-only inputs
  std::size_t rows = 0;
  std::size_t cols = 0;
  std::size_t ld = 0;         // leading dimension in elements; row-major
};
using F32View      = MatrixView<float>;
using ConstF32View = MatrixView<const float>;
using I8View       = MatrixView<std::int8_t>;
using ConstI8View  = MatrixView<const std::int8_t>;
using I32View      = MatrixView<std::int32_t>;
using ConstI32View = MatrixView<const std::int32_t>;

struct Shape { std::size_t m = 0, k = 0, n = 0; };

// The only function with a body in this header.
template <class T>
MatrixView<const T> as_const(const MatrixView<T>& v) noexcept {
  return MatrixView<const T>{v.data, v.rows, v.cols, v.ld};
}

// (rows-1)*ld + cols with overflow checks; rows/cols == 0 -> kInvalidShape; ld < cols -> kInvalidStride
Status required_extent(std::size_t rows, std::size_t cols, std::size_t ld,
                       std::size_t* elements) noexcept;

// The view's extent must be <= capacity_elements (counted from v.data).
template <class T>
Status validate_view(const MatrixView<T>& v, std::size_t capacity_elements) noexcept;

// GEMM consistency: x.cols == w.rows, y.rows == x.rows, y.cols == w.cols;
// output must not overlap any input; returns the shape.
Status validate_gemm_fp32(const ConstF32View& x, const ConstF32View& w,
                          const F32View& y, Shape* shape) noexcept;
Status validate_gemm_i8(const ConstI8View& xq, const ConstI8View& wq,
                        const I32View& acc, Shape* shape) noexcept;

// Byte range [begin, begin+bytes) and overlap test.
struct ByteRange { const void* begin = nullptr; std::size_t bytes = 0; };
template <class T>
Status view_byte_range(const MatrixView<T>& v, ByteRange* out) noexcept;
bool ranges_overlap(const ByteRange& a, const ByteRange& b) noexcept;

// Sets only logical elements (first cols of each row) to 0; never touches padding.
template <class T>
void zero_logical(const MatrixView<T>& v) noexcept;

// Every logical element must be finite; any NaN / +-Inf -> kNonFiniteInput. Setup only.
Status validate_finite(const ConstF32View& v) noexcept;

// Owner: 64-byte aligned; non-copyable, movable; contents uninitialized after allocate.
template <class T>
class Matrix {
 public:
  static constexpr std::size_t kAlignmentBytes = 64;
  Matrix() noexcept = default;
  Matrix(const Matrix&) = delete;
  Matrix& operator=(const Matrix&) = delete;
  Matrix(Matrix&& other) noexcept;
  Matrix& operator=(Matrix&& other) noexcept;
  ~Matrix();

  // capacity = rows * ld elements; ld >= cols. Semantics (02 C1, R1 F12):
  //  - out must be non-null and out->empty(), otherwise kInvalidArgument
  //  - rows*ld*sizeof(T) overflow -> kSizeOverflow; posix_memalign failure -> kAllocationFailed
  //  - on failure *out is unchanged; on success contents are uninitialized
  static Status allocate(std::size_t rows, std::size_t cols, std::size_t ld,
                         Matrix* out) noexcept;
  MatrixView<T> view() noexcept;
  MatrixView<const T> view() const noexcept;
  std::size_t capacity_elements() const noexcept;
  bool empty() const noexcept;

 private:
  T* data_ = nullptr;
  std::size_t rows_ = 0, cols_ = 0, ld_ = 0;
};

}  // namespace cpulp
