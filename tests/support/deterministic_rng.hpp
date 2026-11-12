// tests/support/deterministic_rng.hpp — SplitMix64 + the 04 §4 mapping, for fixtures.
// Owner: A (WP-0 Starter). Same generator as the runner (src/bench/inputs.hpp).
#pragma once

#include <cstddef>
#include <cstdint>

#include "bench/inputs.hpp"
#include "cpulp/matrix.hpp"

namespace cpulp::test {

class DeterministicRng {
 public:
  explicit DeterministicRng(std::uint64_t seed) noexcept : gen_{seed} {}
  std::uint64_t next_u64() noexcept { return gen_.next(); }
  float next_unit() noexcept { return bench::unit_from_u64(gen_.next()); }   // [-1, 1)
  std::int8_t next_int8_symmetric() noexcept {                                // [-127, 127]
    return static_cast<std::int8_t>(static_cast<int>(gen_.next() % 255u) - 127);
  }
  void fill(const F32View& v) noexcept {
    for (std::size_t i = 0; i < v.rows; ++i)
      for (std::size_t j = 0; j < v.cols; ++j) v.data[i * v.ld + j] = next_unit();
  }

 private:
  bench::SplitMix64 gen_;
};

}  // namespace cpulp::test
