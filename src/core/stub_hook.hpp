// src/core/stub_hook.hpp — internal (not public API). Owner: A (WP-0 Starter).
// Lets tests/support record a NOT_RUN case result before not_implemented() calls _Exit(77).
// The hook is null in every non-test program, so not_implemented() behaves exactly as 02 C0 says.
#pragma once

namespace cpulp::detail {
using NotImplementedHook = void (*)(const char* what) noexcept;
void set_not_implemented_hook(NotImplementedHook hook) noexcept;
}  // namespace cpulp::detail
