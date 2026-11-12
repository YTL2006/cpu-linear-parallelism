// src/bench/inputs.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "bench/inputs.hpp"

#include <cstdio>
#include <cstring>

namespace cpulp::bench {

std::uint64_t SplitMix64::next() noexcept {
  std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31);
}

float unit_from_u64(std::uint64_t bits) noexcept {
  const auto u = static_cast<std::uint32_t>(bits >> 40);         // top 24 bits
  return static_cast<float>(u) * 0x1p-23f - 1.0f;               // exact in float
}

std::uint64_t fnv1a64_bytes(const void* data, std::size_t bytes) noexcept {
  const auto* p = static_cast<const unsigned char*>(data);
  std::uint64_t h = 0xcbf29ce484222325ULL;
  for (std::size_t i = 0; i < bytes; ++i) {
    h ^= p[i];
    h *= 0x100000001b3ULL;
  }
  return h;
}

std::uint64_t derive_seed(std::uint64_t input_seed, const std::string& family, std::size_t m,
                          const char* stream) {
  const std::string tag = family + "|m" + std::to_string(m) + "|" + stream;
  SplitMix64 g{input_seed ^ fnv1a64_bytes(tag.data(), tag.size())};
  return g.next();
}

void fill_uniform(float* data, std::size_t rows, std::size_t cols, std::size_t ld,
                  std::uint64_t seed) noexcept {
  SplitMix64 g{seed};
  for (std::size_t i = 0; i < rows; ++i) {
    for (std::size_t j = 0; j < cols; ++j) data[i * ld + j] = unit_from_u64(g.next());
  }
}

std::uint64_t fnv1a64_logical(const void* data, std::size_t element_bytes, std::size_t rows,
                              std::size_t cols, std::size_t ld) noexcept {
  // x86-64 is little-endian, so the in-memory byte order is the little-endian order.
  const auto* base = static_cast<const unsigned char*>(data);
  std::uint64_t h = 0xcbf29ce484222325ULL;
  for (std::size_t i = 0; i < rows; ++i) {
    const unsigned char* row = base + i * ld * element_bytes;
    for (std::size_t b = 0; b < cols * element_bytes; ++b) {
      h ^= row[b];
      h *= 0x100000001b3ULL;
    }
  }
  return h;
}

std::string hex64(std::uint64_t v) {
  char buf[17];
  std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
  return buf;
}

std::string hexfloat(float v) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%a", static_cast<double>(v));
  return buf;
}

}  // namespace cpulp::bench
