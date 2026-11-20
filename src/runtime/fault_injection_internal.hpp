// src/runtime/fault_injection_internal.hpp — internal bridge to WP-C2a fault hooks.
// Owner: C (WP-C2a). Compiles cleanly whether CPULP_FAULT_INJECTION is ON or OFF.
#pragma once

namespace cpulp::detail {

#if defined(CPULP_FAULT_INJECTION)

bool should_fail_thread_create() noexcept;
bool should_fail_worker_pin() noexcept;
bool consume_caller_restore_fault() noexcept;
bool should_fail_aligned_alloc() noexcept;
void on_worker_thread_spawn_attempt() noexcept;
void on_worker_thread_exit() noexcept;

#else

inline constexpr bool should_fail_thread_create() noexcept { return false; }
inline constexpr bool should_fail_worker_pin() noexcept { return false; }
inline constexpr bool consume_caller_restore_fault() noexcept { return false; }
inline constexpr bool should_fail_aligned_alloc() noexcept { return false; }
inline void on_worker_thread_spawn_attempt() noexcept {}
inline void on_worker_thread_exit() noexcept {}

#endif

}  // namespace cpulp::detail
