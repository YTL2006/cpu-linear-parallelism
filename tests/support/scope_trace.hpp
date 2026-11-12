// tests/support/scope_trace.hpp — ScopeTraceRecorder (05 §2, §6). Owner: A (WP-0 Starter).
// Reads the event buffer filled by CPULP_TRACE (src/core/trace.hpp). Meaningful only in the
// `trace` preset (CPULP_ENABLE_TRACE=ON); enabled() is false elsewhere.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/trace.hpp"

namespace cpulp::test {

class ScopeTraceRecorder {
 public:
  static bool enabled() noexcept { return trace::enabled(); }
  void reset() noexcept { trace::reset(); }
  std::vector<std::string> events() const {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < trace::size(); ++i) {
      const trace::Event e = trace::at(i);
      out.emplace_back(e.name != nullptr ? e.name : "");
    }
    return out;
  }
  // First index of `name`, or -1.
  long index_of(const std::string& name) const {
    const std::vector<std::string> ev = events();
    for (std::size_t i = 0; i < ev.size(); ++i) {
      if (ev[i] == name) return static_cast<long>(i);
    }
    return -1;
  }
  std::size_t count(const std::string& name) const {
    std::size_t c = 0;
    for (const std::string& e : events()) c += e == name ? 1 : 0;
    return c;
  }
  bool overflowed() const noexcept { return trace::overflowed(); }
};

}  // namespace cpulp::test
