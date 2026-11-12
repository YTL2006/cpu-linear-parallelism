// src/core/trace.hpp — internal scope-trace hook (05 §6). Owner: A (WP-0 Starter).
// CPULP_TRACE(event) expands to nothing unless the build defines CPULP_ENABLE_TRACE
// (the `trace` preset). Event names are static string literals listed in 05 §6.
// The recorder is a fixed-size, allocation-free, lock-free append buffer; it is read by
// tests/support (ScopeTraceRecorder) after the traced call returns.
#pragma once

#include <cstddef>
#include <cstdint>

namespace cpulp::trace {

struct Event {
  const char* name = nullptr;   // static literal
  std::uint64_t thread = 0;     // pthread_self() of the recording thread
};

inline constexpr std::size_t kCapacity = 1u << 16;

void record(const char* name) noexcept;      // no-op when the buffer is full (sets overflow)
void reset() noexcept;                        // only while no traced call is running
std::size_t size() noexcept;
bool overflowed() noexcept;
Event at(std::size_t index) noexcept;
bool enabled() noexcept;                      // true only in CPULP_ENABLE_TRACE builds

}  // namespace cpulp::trace

#if defined(CPULP_ENABLE_TRACE)
#define CPULP_TRACE(event_literal) ::cpulp::trace::record(event_literal)
#else
#define CPULP_TRACE(event_literal) ((void)0)
#endif
