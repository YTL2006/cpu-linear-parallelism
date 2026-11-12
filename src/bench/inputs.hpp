// src/bench/inputs.hpp — deterministic inputs and hashes (04 §4, §5.4; D-28).
// Owner: A (WP-0 Starter). Shared with tests/support (DeterministicRng).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace cpulp::bench {

struct SplitMix64 {
  std::uint64_t state = 0;
  std::uint64_t next() noexcept;
};

// 04 §4: u = top 24 bits of the 64-bit output; x = (float)u * 2^-23 - 1.0f, in [-1, 1).
float unit_from_u64(std::uint64_t bits) noexcept;

// Sub-seed for one (family, M, stream) inside a session; stream is "X" or "W".
// Starter-defined derivation (D-28 leaves it to the lead): splitmix(input_seed ^ fnv1a64(tag)).
std::uint64_t derive_seed(std::uint64_t input_seed, const std::string& family, std::size_t m,
                          const char* stream);

// Fills the logical elements of a row-major buffer with uniform [-1, 1) values.
void fill_uniform(float* data, std::size_t rows, std::size_t cols, std::size_t ld,
                  std::uint64_t seed) noexcept;

// FNV-1a 64 over the bytes of the logical elements in row-major order (04 §4). Multi-byte
// elements are fed as their little-endian byte sequence, so float inputs give the 04 §5.4
// checksum (32-bit pattern of each float).
std::uint64_t fnv1a64_logical(const void* data, std::size_t element_bytes, std::size_t rows,
                              std::size_t cols, std::size_t ld) noexcept;
std::uint64_t fnv1a64_bytes(const void* data, std::size_t bytes) noexcept;

std::string hex64(std::uint64_t v);          // 16 lowercase hex digits
std::string hexfloat(float v);               // "%a" representation, bitwise-faithful

}  // namespace cpulp::bench
