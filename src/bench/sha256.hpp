// src/bench/sha256.hpp — in-repo SHA-256 (FIPS 180-4), R1.1 N05. Owner: A (WP-0 Starter).
// Used by cpulp_bench to hash /proc/self/exe before any setup or timing, and by the test
// harness to record each case's binary identity. No third-party dependency.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace cpulp::bench {

class Sha256 {
 public:
  Sha256() noexcept;
  void update(const void* data, std::size_t bytes) noexcept;
  std::array<std::uint8_t, 32> finish() noexcept;   // object must not be reused afterwards

 private:
  void compress(const std::uint8_t* block) noexcept;
  std::uint32_t h_[8];
  std::uint8_t buffer_[64];
  std::size_t buffered_ = 0;
  std::uint64_t total_bytes_ = 0;
};

std::string to_hex(const std::array<std::uint8_t, 32>& digest);
std::string sha256_hex(const void* data, std::size_t bytes);
// Streams the file; returns false and sets *error on I/O failure.
bool sha256_file_hex(const std::string& path, std::string* hex, std::string* error);

}  // namespace cpulp::bench
