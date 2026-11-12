// src/bench/timing.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "bench/timing.hpp"

#include <atomic>
#include <chrono>

namespace cpulp::bench {

std::int64_t now_ns() noexcept {
  std::atomic_signal_fence(std::memory_order_seq_cst);
  const auto t = std::chrono::steady_clock::now();
  std::atomic_signal_fence(std::memory_order_seq_cst);
  return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

std::int64_t clock_period_ns() noexcept {
  using P = std::chrono::steady_clock::period;
  const long double ns = static_cast<long double>(P::num) * 1e9L / static_cast<long double>(P::den);
  const auto rounded = static_cast<std::int64_t>(ns);
  return rounded < 1 ? 1 : rounded;
}

std::int64_t min_observed_delta_ns(int samples) noexcept {
  std::int64_t best = 0;
  std::int64_t prev = now_ns();
  for (int i = 0; i < samples; ++i) {
    const std::int64_t cur = now_ns();
    const std::int64_t d = cur - prev;
    if (d > 0 && (best == 0 || d < best)) best = d;
    prev = cur;
  }
  return best;
}

}  // namespace cpulp::bench
