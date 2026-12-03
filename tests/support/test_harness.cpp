// tests/support/test_harness.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "test_harness.hpp"

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <sstream>
#include <vector>
#include <atomic>

#include "bench/artifacts.hpp"
#include "bench/json_util.hpp"
#include "bench/manifest.hpp"
#include "bench/sha256.hpp"
#include "core/stub_hook.hpp"
#include "watchdog.hpp"

#ifndef CPULP_SOURCE_DIR
#error "CPULP_SOURCE_DIR must be defined"
#endif
#ifndef CPULP_PYTHON
#error "CPULP_PYTHON must be defined"
#endif

namespace cpulp::test {
namespace {

struct CaseEntry {
  const char* id;
  CaseFn fn;
};

std::vector<CaseEntry>& registry() {
  static std::vector<CaseEntry> r;
  return r;
}

struct RunState {
  std::string id;
  std::string variant;
  std::string result_path;       // "" when results are not recorded
  std::string started_utc;
  // Read by the watchdog while the test thread is still running.
  // This is a counter only; it does not publish other state.
  std::atomic<std::size_t> checks{0};
  std::size_t failures = 0;
  std::vector<std::string> messages;
  // identity (errata C3)
  std::string executable;        // path relative to <build>/bin, e.g. "tests/status_test"
  std::string binary_sha256;
  std::string build_variant_id = "UNKNOWN";
  std::string source_rev = "UNKNOWN";
  std::string source_tree_sha256 = "UNKNOWN";
  std::string build_info_path;
};
RunState g_run;

static_assert(
  std::atomic<std::size_t>::is_always_lock_free,
  "Watchdog check counter must be lock-free"
);

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v != nullptr ? std::string(v) : std::string();
}

std::string join_reason() {
  std::string r;
  for (const std::string& m : g_run.messages) {
    if (!r.empty()) r += " | ";
    r += m;
  }
  return r;
}

// Writes the case record; result is "PASS" | "FAIL" | "NOT_RUN". Safe to call repeatedly
// (the provisional FAIL record is overwritten by the final one).
void write_record(const char* result, const std::string& reason) noexcept {
  if (g_run.result_path.empty()) return;
  try {
    using bench::json_quote;
    std::string o = "{\n";
    o += "  \"schema_version\": \"e0_case_result_v1\",\n";
    o += "  \"id\": " + json_quote(g_run.id) + ",\n";
    o += "  \"variant\": " + json_quote(g_run.variant) + ",\n";
    o += "  \"executable\": " + json_quote(g_run.executable) + ",\n";
    o += "  \"build_variant_id\": " + json_quote(g_run.build_variant_id) + ",\n";
    o += "  \"binary_sha256\": " + json_quote(g_run.binary_sha256) + ",\n";
    o += "  \"source_rev\": " + json_quote(g_run.source_rev) + ",\n";
    o += "  \"source_tree_sha256\": " + json_quote(g_run.source_tree_sha256) + ",\n";
    o += "  \"result\": " + json_quote(result) + ",\n";
    const std::size_t checks =
    g_run.checks.load(std::memory_order_relaxed);
    o += "  \"checks_executed\": " + std::to_string(checks) + ",\n";
    o += "  \"reason\": " + json_quote(reason) + ",\n";
    o += "  \"started_utc\": " + json_quote(g_run.started_utc) + ",\n";
    o += "  \"finished_utc\": " + json_quote(bench::utc_now_iso8601()) + "\n}\n";
    const std::string tmp = g_run.result_path + ".tmp";
    std::FILE* f = std::fopen(tmp.c_str(), "w");
    if (f == nullptr) return;
    std::fwrite(o.data(), 1, o.size(), f);
    std::fclose(f);
    std::rename(tmp.c_str(), g_run.result_path.c_str());
  } catch (...) {
  }
}

void on_stub_exit(const char* what) noexcept {
  const std::string reason = std::string("CPULP_NOT_IMPLEMENTED: ") + (what != nullptr ? what : "");
  if (g_run.failures > 0) {
    write_record("FAIL", join_reason() + " | then reached stub: " + reason);
    std::fflush(stdout);
    std::_Exit(1);   // a failed check outranks NOT_RUN
  }
  write_record("NOT_RUN", reason);
  std::printf("[NOT_RUN] %s: %s\n", g_run.id.c_str(), reason.c_str());
  std::fflush(stdout);
}

void on_watchdog_timeout() noexcept {
  write_record("FAIL", "watchdog timeout (deadlock or hang)");
  std::fprintf(stderr, "[FAIL] %s: watchdog timeout\n", g_run.id.c_str());
}

void load_identity() {
  std::string err;
  (void)bench::sha256_file_hex("/proc/self/exe", &g_run.binary_sha256, &err);
  char self[4096];
  const ssize_t n = ::readlink("/proc/self/exe", self, sizeof(self) - 1);
  std::string self_path = n > 0 ? std::string(self, static_cast<std::size_t>(n)) : std::string();
  g_run.build_info_path = env("CPULP_BUILD_INFO");
  g_run.executable = self_path;
  if (g_run.build_info_path.empty()) return;
  const std::size_t slash = g_run.build_info_path.rfind('/');
  const std::string bdir = g_run.build_info_path.substr(0, slash);
  const std::string bin_prefix = bdir + "/bin/";
  std::string self_c, bin_c;
  if (bench::canonical_path(self_path, &self_c) && bench::canonical_path(bin_prefix, &bin_c) &&
      bench::path_is_within(self_c, bin_c)) {
    g_run.executable = self_c.substr(bin_c.size() + 1);
  }
  std::string text;
  bench::JsonValue bi;
  if (!bench::read_text_file(g_run.build_info_path, &text, &err) || !bench::parse_json(text, &bi, &err)) return;
  if (const auto* v = bi.get("build_variant_id"); v != nullptr && v->is_string()) g_run.build_variant_id = v->text;
  if (const auto* v = bi.get("source_rev"); v != nullptr && v->is_string()) g_run.source_rev = v->text;
  if (const auto* v = bi.get("source_tree_sha256"); v != nullptr && v->is_string()) g_run.source_tree_sha256 = v->text;
}

// Errata C1: the results directory must be absolute and outside the source checkout.
bool prepare_results_dir(std::string* err) {
  const std::string dir = env("CPULP_E0_RESULTS_DIR");
  if (dir.empty()) return true;   // not recorded; e0_gate.py then has no evidence (FAIL)
  if (dir[0] != '/') {
    *err = "CPULP_E0_RESULTS_DIR must be absolute: " + dir;
    return false;
  }
  std::string dir_c, src_c;
  if (!bench::canonical_path(dir, &dir_c) || !bench::canonical_path(CPULP_SOURCE_DIR, &src_c)) {
    *err = "cannot canonicalize CPULP_E0_RESULTS_DIR";
    return false;
  }
  if (bench::path_is_within(dir_c, src_c)) {
    *err = "CPULP_E0_RESULTS_DIR is inside the source checkout (errata C1): " + dir_c;
    return false;
  }
  if (!bench::make_dirs(dir_c, err)) return false;
  g_run.result_path = dir_c + "/" + g_run.id + "." + g_run.variant + ".json";
  return true;
}

}  // namespace

CaseRegistrar::CaseRegistrar(const char* id, CaseFn fn) noexcept {
  try {
    registry().push_back({id, fn});
  } catch (...) {
    std::abort();
  }
}

void check(bool ok, const char* expr, const char* file, int line) {
  g_run.checks.fetch_add(1, std::memory_order_relaxed);
  if (!ok) {
    ++g_run.failures;
    std::ostringstream m;
    m << file << ":" << line << ": CHECK failed: " << expr;
    g_run.messages.push_back(m.str());
    std::fprintf(stderr, "%s\n", m.str().c_str());
  }
}

void check_ok(const Status& st, const char* expr, const char* file, int line) {
  if (std::strcmp(to_string(st.code), "not_implemented") == 0) {
    require_implemented(st, expr, file, line);
    return;
  }
  std::string e = std::string(expr) + " is ok (got " + to_string(st.code) + ")";
  check(st.ok(), e.c_str(), file, line);
}

void expect_code(const Status& st, ErrorCode code, const char* expr, const char* file, int line) {
  if (std::strcmp(to_string(st.code), "not_implemented") == 0 && code != st.code) {
    require_implemented(st, expr, file, line);
    return;
  }
  std::string e = std::string(expr) + " == " + to_string(code) + " (got " + to_string(st.code) + ")";
  check(st.code == code, e.c_str(), file, line);
}

void require_implemented(const Status& st, const char* expr, const char* file, int line) {
  if (std::strcmp(to_string(st.code), "not_implemented") == 0) {
    std::ostringstream m;
    m << file << ":" << line << ": " << expr << " -> NOT_IMPLEMENTED ("
      << (st.site != nullptr ? st.site : "") << ")";
    throw NotRunSignal{m.str()};
  }
  g_run.checks.fetch_add(1, std::memory_order_relaxed);
}

void not_written(const char* reason) { throw NotRunSignal{std::string("test not written: ") + reason}; }

void note(const std::string& message) { g_run.messages.push_back(message); }

std::string source_dir() { return CPULP_SOURCE_DIR; }
std::string python() { return CPULP_PYTHON; }
std::string variant() { return g_run.variant; }

std::string build_dir() {
  const std::string bi = env("CPULP_BUILD_INFO");
  const std::size_t slash = bi.rfind('/');
  return slash == std::string::npos ? std::string() : bi.substr(0, slash);
}

std::string case_tmp_dir() {
  std::string base = env("CPULP_TEST_TMPDIR");
  if (base.empty()) base = env("TMPDIR");
  if (base.empty()) base = "/tmp";
  const std::string dir = base + "/" + g_run.id + "-" + std::to_string(::getpid());
  std::string err;
  run_command("rm -rf " + shell_quote(dir), nullptr);
  if (!bench::make_dirs(dir, &err)) return std::string();
  return dir;
}

std::string shell_quote(const std::string& s) {
  std::string o = "'";
  for (const char c : s) {
    if (c == '\'') o += "'\\''";
    else o.push_back(c);
  }
  return o + "'";
}

int run_command(const std::string& command, std::string* output) {
  const std::string full = command + " 2>&1";
  std::FILE* p = ::popen(full.c_str(), "r");
  if (p == nullptr) return -1;
  char buf[4096];
  std::size_t n = 0;
  while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) {
    if (output != nullptr) output->append(buf, n);
  }
  const int st = ::pclose(p);
  if (WIFEXITED(st)) return WEXITSTATUS(st);
  if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
  return -1;
}

bool write_file(const std::string& path, const std::string& content) {
  std::ofstream out(path, std::ios::binary);
  out << content;
  return static_cast<bool>(out);
}

bool read_file(const std::string& path, std::string* content) {
  std::string err;
  return bench::read_text_file(path, content, &err);
}

int run_in_child(void (*fn)(), std::string* child_stderr) {
  int fds[2];
  if (::pipe(fds) != 0) return -1;
  std::fflush(stdout);
  std::fflush(stderr);
  const pid_t pid = ::fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    ::close(fds[0]);
    ::dup2(fds[1], STDERR_FILENO);
    detail::set_not_implemented_hook(nullptr);   // the child must not write case records
    g_run.result_path.clear();
    fn();
    std::_Exit(0);
  }
  ::close(fds[1]);
  char buf[1024];
  ssize_t n = 0;
  while ((n = ::read(fds[0], buf, sizeof(buf))) > 0) {
    if (child_stderr != nullptr) child_stderr->append(buf, static_cast<std::size_t>(n));
  }
  ::close(fds[0]);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return status;
}

int run_main(int argc, char** argv) {
  std::string case_id;
  g_run.variant = env("CPULP_E0_VARIANT");
  bool list = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--case" && i + 1 < argc) case_id = argv[++i];
    else if (a == "--variant" && i + 1 < argc) g_run.variant = argv[++i];
    else if (a == "--list") list = true;
    else {
      std::fprintf(stderr, "usage: %s --case <ID> [--variant <preset>] | --list\n", argv[0]);
      return 2;
    }
  }
  if (list) {
    for (const CaseEntry& c : registry()) std::printf("%s\n", c.id);
    return 0;
  }
  const CaseEntry* entry = nullptr;
  for (const CaseEntry& c : registry()) {
    if (case_id == c.id) entry = &c;
  }
  if (entry == nullptr) {
    std::fprintf(stderr, "unknown case '%s'\n", case_id.c_str());
    return 2;
  }
  if (g_run.variant.empty()) g_run.variant = "unspecified";
  g_run.id = case_id;
  g_run.started_utc = bench::utc_now_iso8601();
  load_identity();
  std::string err;
  if (case_id.rfind("E0-", 0) == 0 && !prepare_results_dir(&err)) {
    std::fprintf(stderr, "[FAIL] %s: %s\n", case_id.c_str(), err.c_str());
    return 2;
  }
  // Provisional record: if the process dies (crash) before finishing, the case stays FAIL.
  write_record("FAIL", "case started but did not complete (crash or early exit)");
  detail::set_not_implemented_hook(&on_stub_exit);

  long timeout_s = std::strtol(env("CPULP_TEST_TIMEOUT_S").c_str(), nullptr, 10);
  if (timeout_s <= 0) timeout_s = 60;   // 05 §1 default
  Watchdog watchdog;
  watchdog.start(timeout_s, &on_watchdog_timeout);

  bool not_run = false;
  std::string not_run_reason;
  try {
    entry->fn();
  } catch (const NotRunSignal& s) {
    not_run = true;
    not_run_reason = s.reason;
  } catch (const std::exception& e) {
    ++g_run.failures;
    g_run.messages.push_back(std::string("uncaught exception: ") + e.what());
  } catch (...) {
    ++g_run.failures;
    g_run.messages.push_back("uncaught non-standard exception");
  }
  watchdog.stop();


  const std::size_t checks = g_run.checks.load(std::memory_order_relaxed);

  const char* result = "PASS";
  std::string reason = join_reason();
  int code = 0;
  if (g_run.failures > 0) {
    result = "FAIL";
    code = 1;
  } else if (not_run) {
    result = "NOT_RUN";
    reason = not_run_reason;
    code = kExitNotImplemented;
  } else if (checks == 0) {
    result = "FAIL";
    reason = "0 checks executed (no silent PASS, 07 §5.1)";
    code = 1;
  }
  write_record(result, reason);
  std::printf(
    "[%s] %s variant=%s checks=%zu%s%s\n",
    result,
    g_run.id.c_str(),
    g_run.variant.c_str(),
    checks,
    reason.empty() ? "" : " reason=",
    reason.c_str()
  );
  return code;
}

}  // namespace cpulp::test
