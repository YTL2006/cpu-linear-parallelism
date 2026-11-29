// src/core/fault_bridge.hpp — test-only allocation fault bridge.
// Owner: A (WP-0 integration; WP-B1 x WP-C2a).
#pragma once

#if defined(CPULP_FAULT_INJECTION)

namespace cpulp::detail {

void set_aligned_alloc_fault(bool enabled) noexcept;

bool aligned_alloc_fault_enabled() noexcept;

}  // namespace cpulp::detail

#endif