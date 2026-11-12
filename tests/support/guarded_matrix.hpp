// tests/support/guarded_matrix.hpp — GuardedMatrix<T> (05 §2). Owner: A (WP-0 Starter).
// 4 KiB canary before and after the buffer; padding (ld > cols) filled with a sentinel.
// intact() proves no out-of-bounds write and no write to padding. Independent of WP-B1's Matrix.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

#include "cpulp/matrix.hpp"

namespace cpulp::test {

template <class T>
class GuardedMatrix {
 public:
  static constexpr std::size_t kCanaryBytes = 4096;
  static constexpr unsigned char kCanaryByte = 0xA5;

  GuardedMatrix(std::size_t rows, std::size_t cols, std::size_t ld, T padding_sentinel)
      : rows_(rows), cols_(cols), ld_(ld), sentinel_(padding_sentinel) {
    bytes_ = rows_ * ld_ * sizeof(T);
    const std::size_t total = kCanaryBytes + bytes_ + kCanaryBytes;
    void* p = nullptr;
    if (posix_memalign(&p, 64, total) != 0) throw std::bad_alloc();
    raw_ = static_cast<unsigned char*>(p);
    std::memset(raw_, kCanaryByte, kCanaryBytes);
    std::memset(raw_ + kCanaryBytes + bytes_, kCanaryByte, kCanaryBytes);
    data_ = reinterpret_cast<T*>(raw_ + kCanaryBytes);
    for (std::size_t i = 0; i < rows_; ++i) {
      for (std::size_t j = 0; j < ld_; ++j) data_[i * ld_ + j] = j < cols_ ? T{} : sentinel_;
    }
  }
  GuardedMatrix(const GuardedMatrix&) = delete;
  GuardedMatrix& operator=(const GuardedMatrix&) = delete;
  ~GuardedMatrix() { std::free(raw_); }

  MatrixView<T> view() noexcept { return MatrixView<T>{data_, rows_, cols_, ld_}; }
  MatrixView<const T> cview() const noexcept { return MatrixView<const T>{data_, rows_, cols_, ld_}; }
  T& at(std::size_t i, std::size_t j) noexcept { return data_[i * ld_ + j]; }
  std::size_t capacity_elements() const noexcept { return rows_ * ld_; }

  bool canaries_intact() const noexcept {
    for (std::size_t b = 0; b < kCanaryBytes; ++b) {
      if (raw_[b] != kCanaryByte || raw_[kCanaryBytes + bytes_ + b] != kCanaryByte) return false;
    }
    return true;
  }
  bool padding_intact() const noexcept {
    for (std::size_t i = 0; i < rows_; ++i) {
      for (std::size_t j = cols_; j < ld_; ++j) {
        if (std::memcmp(&data_[i * ld_ + j], &sentinel_, sizeof(T)) != 0) return false;
      }
    }
    return true;
  }
  bool intact() const noexcept { return canaries_intact() && padding_intact(); }
  // Test-only: lets the self-test corrupt a canary on purpose.
  unsigned char* raw_for_selftest() noexcept { return raw_; }

 private:
  std::size_t rows_, cols_, ld_;
  T sentinel_;
  std::size_t bytes_ = 0;
  unsigned char* raw_ = nullptr;
  T* data_ = nullptr;
};

}  // namespace cpulp::test
