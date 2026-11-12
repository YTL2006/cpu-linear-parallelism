// src/bench/timing.hpp — steady_clock wrapper (04 §2.1, D-29). Owner: A (WP-0 Starter).
// Only the caller thread reads the timer, only from src/bench/scopes.cpp (and sequence.cpp).
#pragma once

#include <cstdint>

namespace cpulp::bench {

// std::chrono::steady_clock in ns, bracketed by std::atomic_signal_fence(seq_cst).
std::int64_t now_ns() noexcept;

// steady_clock::period expressed in ns (may be fractional; rounded up to >= 1).
std::int64_t clock_period_ns() noexcept;

// Smallest non-zero difference between consecutive now_ns() reads over `samples` reads;
// recorded in the manifest, never subtracted from any sample (04 §2.1).
std::int64_t min_observed_delta_ns(int samples) noexcept;

}  // namespace cpulp::bench
