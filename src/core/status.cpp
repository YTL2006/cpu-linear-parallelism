// src/core/status.cpp — Starter (WP-0, owner A). Implemented infrastructure, not a WP stub.
#include "cpulp/status.hpp"

#include <cfloat>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

#include "core/stub_hook.hpp"

// 03 §1 / D-10: float arithmetic must be plain IEEE single precision.
static_assert(FLT_EVAL_METHOD == 0, "cpulp requires FLT_EVAL_METHOD == 0 (03 §1, D-10)");

namespace cpulp {
namespace {

// Indexed by the underlying ErrorCode value; names follow 04 §5.6 (enum name without
// the leading 'k', snake_case). A table (not a switch) keeps src/ free of any direct
// reference to the not-implemented enumerator, which check_stubs.py rejects (07 §5.1).
constexpr const char* kNames[] = {
    "ok",
    "not_implemented",
    "invalid_argument",
    "invalid_shape",
    "invalid_stride",
    "size_overflow",
    "insufficient_capacity",
    "aliasing",
    "invalid_plan",
    "non_finite_input",
    "non_finite_output",
    "invalid_scale",
    "range_violation",
    "allocation_failed",
    "executor_not_started",
    "executor_stopped",
    "busy",
    "wrong_thread",
    "thread_create_failed",
    "affinity_invalid_map",
    "affinity_set_failed",
    "affinity_verify_failed",
    "affinity_restore_failed",
    "sync_primitive_failed",
    "generation_exhausted",
    "worker_failed",
    "poisoned",
    "validation_failed",
    "internal",
};
constexpr std::size_t kNameCount = sizeof(kNames) / sizeof(kNames[0]);
static_assert(kNameCount == static_cast<std::size_t>(ErrorCode::kInternal) + 1,
              "every ErrorCode needs a name");

detail::NotImplementedHook g_not_implemented_hook = nullptr;

}  // namespace

const char* to_string(ErrorCode code) noexcept {
  const auto index = static_cast<std::size_t>(code);
  return index < kNameCount ? kNames[index] : "unknown_error_code";
}

void fail_stop(const Status& reason) noexcept {
  std::fprintf(stderr, "CPULP_FAIL_STOP: code=%s site=%s sys_errno=%d\n", to_string(reason.code),
               reason.site != nullptr ? reason.site : "(null)", reason.sys_errno);
  std::fflush(stderr);
  std::abort();
}

void not_implemented(const char* what) noexcept {
  std::fprintf(stderr, "CPULP_NOT_IMPLEMENTED: %s\n", what != nullptr ? what : "(null)");
  std::fflush(stderr);
  if (g_not_implemented_hook != nullptr) g_not_implemented_hook(what);
  std::_Exit(kExitNotImplemented);
}

namespace detail {
void set_not_implemented_hook(NotImplementedHook hook) noexcept { g_not_implemented_hook = hook; }
}  // namespace detail

}  // namespace cpulp
