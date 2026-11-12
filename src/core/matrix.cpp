// src/core/matrix.cpp — WP-B1 (owner B). SKELETON: every function is a stub.
// All templates are explicitly instantiated here (02 C1) so B never edits the header.
#include "cpulp/matrix.hpp"

namespace cpulp {

Status required_extent(std::size_t, std::size_t, std::size_t, std::size_t*) noexcept {
  CPULP_STATUS_STUB("WP-B1 required_extent");
}

template <class T>
Status validate_view(const MatrixView<T>&, std::size_t) noexcept {
  CPULP_STATUS_STUB("WP-B1 validate_view");
}

Status validate_gemm_fp32(const ConstF32View&, const ConstF32View&, const F32View&,
                          Shape*) noexcept {
  CPULP_STATUS_STUB("WP-B1 validate_gemm_fp32");
}

Status validate_gemm_i8(const ConstI8View&, const ConstI8View&, const I32View&,
                        Shape*) noexcept {
  CPULP_STATUS_STUB("WP-B1 validate_gemm_i8");
}

template <class T>
Status view_byte_range(const MatrixView<T>&, ByteRange*) noexcept {
  CPULP_STATUS_STUB("WP-B1 view_byte_range");
}

bool ranges_overlap(const ByteRange&, const ByteRange&) noexcept {
  CPULP_STUB("WP-B1 ranges_overlap");
}

template <class T>
void zero_logical(const MatrixView<T>&) noexcept {
  CPULP_STUB("WP-B1 zero_logical");
}

Status validate_finite(const ConstF32View&) noexcept {
  CPULP_STATUS_STUB("WP-B1 validate_finite");
}

template <class T>
Matrix<T>::Matrix(Matrix&&) noexcept {
  CPULP_STUB("WP-B1 Matrix::Matrix(Matrix&&)");
}

template <class T>
Matrix<T>& Matrix<T>::operator=(Matrix&&) noexcept {
  CPULP_STUB("WP-B1 Matrix::operator=(Matrix&&)");
}

template <class T>
Matrix<T>::~Matrix() {
  CPULP_STUB("WP-B1 Matrix::~Matrix");
}

template <class T>
Status Matrix<T>::allocate(std::size_t, std::size_t, std::size_t, Matrix*) noexcept {
  CPULP_STATUS_STUB("WP-B1 Matrix::allocate");
}

template <class T>
MatrixView<T> Matrix<T>::view() noexcept {
  CPULP_STUB("WP-B1 Matrix::view");
}

template <class T>
MatrixView<const T> Matrix<T>::view() const noexcept {
  CPULP_STUB("WP-B1 Matrix::view const");
}

template <class T>
std::size_t Matrix<T>::capacity_elements() const noexcept {
  CPULP_STUB("WP-B1 Matrix::capacity_elements");
}

template <class T>
bool Matrix<T>::empty() const noexcept {
  CPULP_STUB("WP-B1 Matrix::empty");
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
