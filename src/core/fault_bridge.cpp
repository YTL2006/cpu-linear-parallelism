// src/core/fault_bridge.cpp — test-only allocation fault state.
// Owner: A (WP-0 integration).
#include "core/fault_bridge.hpp"

#include <atomic>

#if !defined(CPULP_FAULT_INJECTION)
#error "fault_bridge.cpp requires CPULP_FAULT_INJECTION=ON"
#endif

namespace cpulp::detail {

namespace {

std::atomic<bool> g_fail_aligned_alloc{false};

}  // namespace

void set_aligned_alloc_fault(bool enabled) noexcept {
    g_fail_aligned_alloc.store(
        enabled,
        std::memory_order_release
    );
}

bool aligned_alloc_fault_enabled() noexcept {
    return g_fail_aligned_alloc.load(
        std::memory_order_acquire
    );
}

}  // namespace cpulp::detail