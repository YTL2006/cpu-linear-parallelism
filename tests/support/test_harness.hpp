// tests/support/test_harness.hpp — minimal E0 harness (05 §2; R1.1 N04; errata C1, C3).
// Owner: A (WP-0 Starter).
//
//   CPULP_CASE("E0-U-Q-03") { ... CPULP_CHECK(...); ... }
//
// A test executable runs exactly one case per invocation:  <exe> --case <ID> [--variant <preset>]
//   --list            print the case IDs of this executable
// Unknown ID -> exit 2. Result: PASS (exit 0), FAIL (exit 1), NOT_RUN (exit 77).
//   * 0 executed checks -> FAIL (no silent PASS, 07 §5.1)
//   * CPULP_REQUIRE_IMPLEMENTED on kNotImplemented, CPULP_TEST_NOT_WRITTEN, or a CPULP_STUB
//     reached in the library -> NOT_RUN
//   * any failed check, exception, crash or watchdog timeout -> FAIL
// For IDs starting with "E0-", one structured record is written to
//   $CPULP_E0_RESULTS_DIR/<ID>.<variant>.json     (errata C1: must be outside the checkout)
// with the case's build and source identity (errata C3).
#pragma once

#include <cstddef>
#include <string>

#include "cpulp/status.hpp"

namespace cpulp::test {

using CaseFn = void (*)();

struct CaseRegistrar {
  CaseRegistrar(const char* id, CaseFn fn) noexcept;
};

struct NotRunSignal {
  std::string reason;
};

void check(bool ok, const char* expr, const char* file, int line);
void check_ok(const Status& st, const char* expr, const char* file, int line);
void expect_code(const Status& st, ErrorCode code, const char* expr, const char* file, int line);
// kNotImplemented -> throws NotRunSignal (case becomes NOT_RUN); otherwise counts as a check.
void require_implemented(const Status& st, const char* expr, const char* file, int line);
[[noreturn]] void not_written(const char* reason);
void note(const std::string& message);     // free-form line printed with the result

int run_main(int argc, char** argv);

// ---- helpers for Starter tests ----
std::string source_dir();          // CPULP_SOURCE_DIR (compile-time)
std::string build_dir();           // dirname of $CPULP_BUILD_INFO, or "" if unknown
std::string python();              // Python 3 interpreter found by CMake
std::string variant();             // preset / variant name of this run
// Scratch directory for this case: $CPULP_TEST_TMPDIR/<case-id>-<pid>, created fresh.
std::string case_tmp_dir();
// Runs `command` through /bin/sh, captures stdout+stderr; returns the exit status
// (or 128+signal). Never used for timing.
int run_command(const std::string& command, std::string* output);
std::string shell_quote(const std::string& s);
bool write_file(const std::string& path, const std::string& content);
bool read_file(const std::string& path, std::string* content);

// Runs fn in a forked child (death tests). Returns the raw waitpid status; stderr captured.
int run_in_child(void (*fn)(), std::string* child_stderr);

}  // namespace cpulp::test

#define CPULP_CHECK(cond) ::cpulp::test::check(static_cast<bool>(cond), #cond, __FILE__, __LINE__)
#define CPULP_CHECK_OK(status) ::cpulp::test::check_ok((status), #status, __FILE__, __LINE__)
#define CPULP_EXPECT_CODE(status, code) \
  ::cpulp::test::expect_code((status), (code), #status, __FILE__, __LINE__)
#define CPULP_REQUIRE_IMPLEMENTED(status) \
  ::cpulp::test::require_implemented((status), #status, __FILE__, __LINE__)
#define CPULP_TEST_NOT_WRITTEN(reason) ::cpulp::test::not_written(reason)

#define CPULP_CASE_CAT2_(a, b) a##b
#define CPULP_CASE_CAT_(a, b) CPULP_CASE_CAT2_(a, b)
#define CPULP_CASE(id)                                                               \
  static void CPULP_CASE_CAT_(cpulp_case_fn_, __LINE__)();                           \
  static const ::cpulp::test::CaseRegistrar CPULP_CASE_CAT_(cpulp_case_reg_, __LINE__)( \
      id, &CPULP_CASE_CAT_(cpulp_case_fn_, __LINE__));                               \
  static void CPULP_CASE_CAT_(cpulp_case_fn_, __LINE__)()
