// src/core/matrix.cpp — WP-B1 (owner B). MatrixView helpers and owning Matrix<T> (02 C1).
// All templates are explicitly instantiated here (02 C1) so B never edits the header.
//
// Behaviour the contract leaves open (recorded in REVIEW.md):
//  * A null output pointer (elements / out / shape) or a view with data == nullptr
//    -> kInvalidArgument.
//  * ranges_overlap: a range with 0 bytes overlaps nothing.
//  * validate_gemm_*: check order is arguments -> each view (shape, stride, overflow)
//    -> M/K/N consistency (kInvalidShape) -> output/input overlap (kAliasing).
//  * Output parameters are written only on success.
#include "cpulp/matrix.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>

#if defined(CPULP_FAULT_INJECTION)
#include "core/fault_bridge.hpp"  // test-only, internal to src/core (B_SPEC §4.1)
#endif

namespace cpulp {

  namespace {

    constexpr std::size_t kSizeMax = std::numeric_limits<std::size_t>::max();

    constexpr Status ok_status() noexcept { return Status{}; }
    constexpr Status make_error(ErrorCode code, const char* site) noexcept {
      return Status{ code, 0, site };
    }

    // a * b without overflow; false if the product does not fit in size_t.
    // Checked before multiplying (never "multiply, then see if it got smaller").
    //Check first, then multiply, so the product never wraps around and is always valid.
    bool checked_mul(std::size_t a, std::size_t b, std::size_t* out) noexcept {
      if (a != 0 && b > kSizeMax / a) return false;
      *out = a * b;
      return true;
    }

    bool checked_add(std::size_t a, std::size_t b, std::size_t* out) noexcept {
      if (b > kSizeMax - a) return false;
      *out = a + b;
      return true;
    }

    // Shared body of validate_gemm_fp32 / validate_gemm_i8.
    template <class In, class Out>
    Status validate_gemm_impl(const MatrixView<const In>& x, const MatrixView<const In>& w,
      const MatrixView<Out>& y, Shape* shape, const char* site) noexcept {
      if (shape == nullptr) return make_error(ErrorCode::kInvalidArgument, site);

      ByteRange rx, rw, ry;
      Status st = view_byte_range(x, &rx);
      if (!st.ok()) return st;
      st = view_byte_range(w, &rw);
      if (!st.ok()) return st;
      st = view_byte_range(y, &ry);
      if (!st.ok()) return st;

      if (x.cols != w.rows || y.rows != x.rows || y.cols != w.cols) {
        return make_error(ErrorCode::kInvalidShape, site);
      }
      if (ranges_overlap(ry, rx) || ranges_overlap(ry, rw)) {
        return make_error(ErrorCode::kAliasing, site);
      }

      *shape = Shape{ x.rows, x.cols, w.cols };
      return ok_status();
    }

  }  // namespace

  // ---------------------------------------------------------------------------
  // Extent and view checks
  // ---------------------------------------------------------------------------

  Status required_extent(std::size_t rows, std::size_t cols, std::size_t ld,
    std::size_t* elements) noexcept {
    constexpr const char* kSite = "matrix.required_extent";
    if (elements == nullptr) return make_error(ErrorCode::kInvalidArgument, kSite);
    if (rows == 0 || cols == 0) return make_error(ErrorCode::kInvalidShape, kSite);
    if (ld < cols) return make_error(ErrorCode::kInvalidStride, kSite);

    // extent = (rows - 1) * ld + cols, every step overflow-checked.
    std::size_t row_starts = 0;
    std::size_t extent = 0;
    if (!checked_mul(rows - 1, ld, &row_starts) || !checked_add(row_starts, cols, &extent)) {
      return make_error(ErrorCode::kSizeOverflow, kSite);
    }
    *elements = extent;
    return ok_status();
  }

  template <class T>
  Status validate_view(const MatrixView<T>& v, std::size_t capacity_elements) noexcept {
    constexpr const char* kSite = "matrix.validate_view";
    if (v.data == nullptr) return make_error(ErrorCode::kInvalidArgument, kSite);
    std::size_t extent = 0;
    const Status st = required_extent(v.rows, v.cols, v.ld, &extent);
    if (!st.ok()) return st;
    if (extent > capacity_elements) return make_error(ErrorCode::kInsufficientCapacity, kSite);
    return ok_status();
  }

  Status validate_gemm_fp32(const ConstF32View& x, const ConstF32View& w, const F32View& y,
    Shape* shape) noexcept {
    return validate_gemm_impl(x, w, y, shape, "matrix.validate_gemm_fp32");
  }

  Status validate_gemm_i8(const ConstI8View& xq, const ConstI8View& wq, const I32View& acc,
    Shape* shape) noexcept {
    return validate_gemm_impl(xq, wq, acc, shape, "matrix.validate_gemm_i8");
  }

  template <class T>
  Status view_byte_range(const MatrixView<T>& v, ByteRange* out) noexcept {
    constexpr const char* kSite = "matrix.view_byte_range";
    if (out == nullptr || v.data == nullptr) return make_error(ErrorCode::kInvalidArgument, kSite);
    std::size_t extent = 0;
    const Status st = required_extent(v.rows, v.cols, v.ld, &extent);
    if (!st.ok()) return st;
    std::size_t bytes = 0;
    if (!checked_mul(extent, sizeof(T), &bytes)) return make_error(ErrorCode::kSizeOverflow, kSite);
    *out = ByteRange{ static_cast<const void*>(v.data), bytes };
    return ok_status();
  }

  bool ranges_overlap(const ByteRange& a, const ByteRange& b) noexcept {
    if (a.bytes == 0 || b.bytes == 0) return false;
    // Compare as integers: relational operators on pointers into different objects are unspecified.
    const auto a_begin = reinterpret_cast<std::uintptr_t>(a.begin);
    const auto b_begin = reinterpret_cast<std::uintptr_t>(b.begin);
    // Half-open [begin, begin + bytes): overlap iff each starts before the other ends.
    // Written as differences so begin + bytes never has to be formed (no wrap-around).
    if (a_begin <= b_begin) return b_begin - a_begin < a.bytes;
    return a_begin - b_begin < b.bytes;
  }

  // ---------------------------------------------------------------------------
  // Element-wise helpers (logical elements only; padding is never read or written)
  // ---------------------------------------------------------------------------

  template <class T>
  void zero_logical(const MatrixView<T>& v) noexcept {
    if (v.data == nullptr) return;
    for (std::size_t i = 0; i < v.rows; ++i) {
      T* row = v.data + i * v.ld;
      for (std::size_t j = 0; j < v.cols; ++j) row[j] = T{};
    }
  }

  Status validate_finite(const ConstF32View& v) noexcept {
    constexpr const char* kSite = "matrix.validate_finite";
    if (v.data == nullptr) return make_error(ErrorCode::kInvalidArgument, kSite);
    std::size_t extent = 0;
    const Status st = required_extent(v.rows, v.cols, v.ld, &extent);
    if (!st.ok()) return st;
    for (std::size_t i = 0; i < v.rows; ++i) {
      const float* row = v.data + i * v.ld;
      for (std::size_t j = 0; j < v.cols; ++j) {
        if (!std::isfinite(row[j])) return make_error(ErrorCode::kNonFiniteInput, kSite);
      }
    }
    return ok_status();
  }

  // ---------------------------------------------------------------------------
  // Matrix<T>: owning, 64-byte aligned, move-only
  // ---------------------------------------------------------------------------

  template <class T>
  Matrix<T>::Matrix(Matrix&& other) noexcept
    : data_(other.data_), rows_(other.rows_), cols_(other.cols_), ld_(other.ld_) {
    other.data_ = nullptr;
    other.rows_ = other.cols_ = other.ld_ = 0;
  }

  template <class T>
  Matrix<T>& Matrix<T>::operator=(Matrix&& other) noexcept {
    if (this != &other) {
      std::free(data_);
      data_ = other.data_;
      rows_ = other.rows_;
      cols_ = other.cols_;
      ld_ = other.ld_;
      other.data_ = nullptr;
      other.rows_ = other.cols_ = other.ld_ = 0;
    }
    return *this;
  }

  template <class T>
  Matrix<T>::~Matrix() {
    std::free(data_);  // free(nullptr) is a no-op
  }

  template <class T>
  Status Matrix<T>::allocate(std::size_t rows, std::size_t cols, std::size_t ld,
    Matrix* out) noexcept {
    constexpr const char* kSite = "matrix.allocate";
    // Never silently release existing storage: a non-empty *out is a caller error.
    if (out == nullptr || !out->empty()) return make_error(ErrorCode::kInvalidArgument, kSite);

    std::size_t extent = 0;
    Status st = required_extent(rows, cols, ld, &extent);  // shape / stride / extent overflow
    if (!st.ok()) return st;

    // Capacity rows*ld can overflow even when the extent fits (E0-U-MAT-04 (b)),
    // and bytes = capacity*sizeof(T) can overflow even when capacity fits (E0-U-MAT-10 (b)).
    std::size_t capacity = 0;
    std::size_t bytes = 0;
    if (!checked_mul(rows, ld, &capacity) || !checked_mul(capacity, sizeof(T), &bytes)) {
      return make_error(ErrorCode::kSizeOverflow, kSite);
    }

#if defined(CPULP_FAULT_INJECTION)
    // Test-only fault hook (E0-U-MAT-10 (c), B_SPEC §4.1): set by FaultPlan::fail_aligned_alloc
    // through the Core bridge. Simulates a posix_memalign failure; *out stays unchanged.
    if (detail::aligned_alloc_fault_enabled()) {
      return make_error(ErrorCode::kAllocationFailed, kSite);
    }
#endif

    void* p = nullptr;
    const int rc = posix_memalign(&p, kAlignmentBytes, bytes);
    if (rc != 0 || p == nullptr) {
      return Status{ ErrorCode::kAllocationFailed, rc, kSite };
    }

    out->data_ = static_cast<T*>(p);
    out->rows_ = rows;
    out->cols_ = cols;
    out->ld_ = ld;
    return ok_status();
  }

  template <class T>
  MatrixView<T> Matrix<T>::view() noexcept {
    return MatrixView<T>{data_, rows_, cols_, ld_};
  }

  template <class T>
  MatrixView<const T> Matrix<T>::view() const noexcept {
    return MatrixView<const T>{data_, rows_, cols_, ld_};
  }

  template <class T>
  std::size_t Matrix<T>::capacity_elements() const noexcept {
    return rows_ * ld_;  // cannot overflow: allocate checked rows*ld*sizeof(T)
  }

  template <class T>
  bool Matrix<T>::empty() const noexcept {
    return data_ == nullptr;
  }

  // ---- explicit instantiations (02 C1) ----
  template Status validate_view<float>(const MatrixView<float>&, std::size_t) noexcept;
  template Status validate_view<const float>(const MatrixView<const float>&, std::size_t) noexcept;
  template Status validate_view<std::int8_t>(const MatrixView<std::int8_t>&, std::size_t) noexcept;
  template Status validate_view<const std::int8_t>(const MatrixView<const std::int8_t>&, std::size_t) noexcept;
  template Status validate_view<std::int32_t>(const MatrixView<std::int32_t>&, std::size_t) noexcept;
  template Status validate_view<const std::int32_t>(const MatrixView<const std::int32_t>&, std::size_t) noexcept;

  template Status view_byte_range<float>(const MatrixView<float>&, ByteRange*) noexcept;
  template Status view_byte_range<const float>(const MatrixView<const float>&, ByteRange*) noexcept;
  template Status view_byte_range<std::int8_t>(const MatrixView<std::int8_t>&, ByteRange*) noexcept;
  template Status view_byte_range<const std::int8_t>(const MatrixView<const std::int8_t>&, ByteRange*) noexcept;
  template Status view_byte_range<std::int32_t>(const MatrixView<std::int32_t>&, ByteRange*) noexcept;
  template Status view_byte_range<const std::int32_t>(const MatrixView<const std::int32_t>&, ByteRange*) noexcept;

  // zero_logical and Matrix<T> write through T, so only non-const element types are instantiated.
  template void zero_logical<float>(const MatrixView<float>&) noexcept;
  template void zero_logical<std::int8_t>(const MatrixView<std::int8_t>&) noexcept;
  template void zero_logical<std::int32_t>(const MatrixView<std::int32_t>&) noexcept;

  template class Matrix<float>;
  template class Matrix<std::int8_t>;
  template class Matrix<std::int32_t>;

}  // namespace cpulp
