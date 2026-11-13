// include/cpulp/status.hpp — ErrorCode / Status / fail_stop / stub markers (02 C0). Owner: A (WP-0).
#pragma once

#include <cstdint>

namespace cpulp {

enum class ErrorCode : std::uint16_t {
  kOk = 0,
  kNotImplemented,         // skeleton stubs only; E0 treats it as NOT_RUN
  kInvalidArgument,        // null pointer, illegal enum
  kInvalidShape,           // a dimension is 0; M/K/N mismatch
  kInvalidStride,          // ld < cols
  kSizeOverflow,           // size_t overflow of extent or bytes
  kInsufficientCapacity,   // view exceeds owner buffer
  kAliasing,               // output overlaps an input or workspace
  kInvalidPlan,            // incomplete / overlapping / empty region, active_p > capacity
  kNonFiniteInput,         // NaN / +-Inf input
  kNonFiniteOutput,        // NaN / +-Inf output: validation, or W8A8 dequantize (03 §3.5)
  kInvalidScale,           // scale underflow to 0, non-finite, product under/overflow
  kRangeViolation,         // K above INT32 bound; INT8 value -128
  kAllocationFailed,
  kExecutorNotStarted,
  kExecutorStopped,
  kBusy,                   // same owner thread re-entered run()
  kWrongThread,            // caller is not the owner thread (precedes kBusy, 02 C4.2)
  kThreadCreateFailed,
  kAffinityInvalidMap,     // duplicate CPU, outside allowed set, too short
  kAffinitySetFailed,
  kAffinityVerifyFailed,   // read-back mask is not the requested single CPU
  kAffinityRestoreFailed,
  kSyncPrimitiveFailed,    // mutex / condvar / join returned an error
  kGenerationExhausted,
  kWorkerFailed,
  kPoisoned,               // cannot prove threads stopped; fail_stop
  kValidationFailed,       // benchmark / test correctness comparison failed
  kInternal
};

struct Status {
  ErrorCode code = ErrorCode::kOk;
  int sys_errno = 0;            // pthread_* / sched_* return code; 0 if none
  const char* site = nullptr;   // static string literal, e.g. "pool.start.create"
  constexpr bool ok() const noexcept { return code == ErrorCode::kOk; }
};

// snake_case name without the leading 'k' (04 §5.6), e.g. "not_implemented".
const char* to_string(ErrorCode code) noexcept;

// Prints the reason, then std::abort(). Only for "cannot prove all threads stopped".
[[noreturn]] void fail_stop(const Status& reason) noexcept;

// Skeleton "not implemented" handling (02 C0, 07 §5.1).
inline constexpr int kExitNotImplemented = 77;   // CTest SKIP_RETURN_CODE -> Not Run
// Prints "CPULP_NOT_IMPLEMENTED: <what>" to stderr, then std::_Exit(77).
[[noreturn]] void not_implemented(const char* what) noexcept;

}  // namespace cpulp

// ---------------------------------------------------------------------------
// Stub macros. `what` must be a string literal such as "WP-B3 fp32_region_accumulate".
// Each expansion keeps a static "CPULP_STUB_MARKER:<what>" string in the binary so that
// scripts/check_stubs.py can count stubs in both source and binary (07 §5, errata C2).
// These definitions are the only place outside tests/ allowed to name kNotImplemented.
// ---------------------------------------------------------------------------
#define CPULP_STUB_MARKER_(what)                                                   \
  do {                                                                             \
    [[gnu::used]] static const char cpulp_stub_marker_[] = "CPULP_STUB_MARKER:" what; \
    (void)cpulp_stub_marker_;                                                      \
  } while (0)

// For functions without a Status return (void / noexcept kernels, accessors, ctors).
#define CPULP_STUB(what)                 \
  do {                                   \
    CPULP_STUB_MARKER_(what);            \
    ::cpulp::not_implemented(what);      \
  } while (0)

// For functions returning Status.
#define CPULP_STATUS_STUB(what)                                                   \
  do {                                                                            \
    CPULP_STUB_MARKER_(what);                                                     \
    return ::cpulp::Status{::cpulp::ErrorCode::kNotImplemented, 0, what};         \
  } while (0)
