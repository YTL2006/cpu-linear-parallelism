// src/core/trace.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "core/trace.hpp"

#include <pthread.h>

#include <atomic>

namespace cpulp::trace {
namespace {
Event g_events[kCapacity];
std::atomic<std::size_t> g_next{0};
std::atomic<bool> g_overflow{false};
}  // namespace

void record(const char* name) noexcept {
  const std::size_t slot = g_next.fetch_add(1, std::memory_order_acq_rel);
  if (slot >= kCapacity) {
    g_overflow.store(true, std::memory_order_release);
    return;
  }
  g_events[slot].name = name;
  g_events[slot].thread = static_cast<std::uint64_t>(pthread_self());
}

void reset() noexcept {
  g_next.store(0, std::memory_order_release);
  g_overflow.store(false, std::memory_order_release);
}

std::size_t size() noexcept {
  const std::size_t n = g_next.load(std::memory_order_acquire);
  return n < kCapacity ? n : kCapacity;
}

bool overflowed() noexcept { return g_overflow.load(std::memory_order_acquire); }

Event at(std::size_t index) noexcept { return index < size() ? g_events[index] : Event{}; }

bool enabled() noexcept {
#if defined(CPULP_ENABLE_TRACE)
  return true;
#else
  return false;
#endif
}

}  // namespace cpulp::trace
