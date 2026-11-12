// tests/unit/status_test.cpp — E0-U-STATUS-01 (05 §3.1). Owner: A (WP-0 Starter).
#include <csignal>
#include <set>
#include <string>
#include <sys/wait.h>

#include "cpulp/status.hpp"
#include "test_harness.hpp"

namespace {
void call_fail_stop() { cpulp::fail_stop(cpulp::Status{cpulp::ErrorCode::kPoisoned, 0, "status_test.death"}); }
void call_not_implemented() { cpulp::not_implemented("status_test.stub"); }
}  // namespace

CPULP_CASE("E0-U-STATUS-01") {
  using cpulp::ErrorCode;
  // Every ErrorCode has a non-empty, unique string.
  std::set<std::string> names;
  const auto last = static_cast<int>(ErrorCode::kInternal);
  for (int c = 0; c <= last; ++c) {
    const char* s = cpulp::to_string(static_cast<ErrorCode>(c));
    CPULP_CHECK(s != nullptr && s[0] != '\0');
    CPULP_CHECK(std::string(s) != "unknown_error_code");
    names.insert(s);
  }
  CPULP_CHECK(names.size() == static_cast<std::size_t>(last) + 1);
  CPULP_CHECK(std::string(cpulp::to_string(ErrorCode::kOk)) == "ok");
  CPULP_CHECK(std::string(cpulp::to_string(ErrorCode::kWrongThread)) == "wrong_thread");
  CPULP_CHECK(std::string(cpulp::to_string(ErrorCode::kNonFiniteInput)) == "non_finite_input");
  CPULP_CHECK(cpulp::Status{}.ok());

  // fail_stop aborts in a child process (death test) and prints its reason.
  std::string err;
  int st = cpulp::test::run_in_child(&call_fail_stop, &err);
  CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
  CPULP_CHECK(err.find("CPULP_FAIL_STOP: code=poisoned site=status_test.death") != std::string::npos);

  // not_implemented exits 77 (CTest SKIP_RETURN_CODE -> Not Run) with its message.
  err.clear();
  st = cpulp::test::run_in_child(&call_not_implemented, &err);
  CPULP_CHECK(WIFEXITED(st) && WEXITSTATUS(st) == cpulp::kExitNotImplemented);
  CPULP_CHECK(err.find("CPULP_NOT_IMPLEMENTED: status_test.stub") != std::string::npos);
}
