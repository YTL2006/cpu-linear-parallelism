// tests/integration/release_test.cpp — E0-I-REL-01, E0-I-REL-02 (05). Owner: A/C (WP-0, WP-C5).
// A owns E0-I-REL-01; C owns E0-I-REL-02 (implemented below).
#include "test_harness.hpp"
#include "cpulp/affinity.hpp"
#include "cpulp/status.hpp"
#include "cpulp/version.hpp"

#include <sched.h>
#include <unistd.h>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string find_bench_exe() {
  const std::string bdir = cpulp::test::build_dir();
  if (!bdir.empty()) {
    return bdir + "/bin/cpulp_bench";
  }
  char self[4096];
  const ssize_t n = ::readlink("/proc/self/exe", self, sizeof(self) - 1);
  if (n > 0) {
    const std::string path(self, static_cast<std::size_t>(n));
    const std::size_t tests_slash = path.rfind("/tests/");
    if (tests_slash != std::string::npos) {
      return path.substr(0, tests_slash) + "/cpulp_bench";
    }
  }
  return "";
}

std::vector<std::string> split_csv_row(const std::string& line) {
  std::vector<std::string> cols;
  std::string cur;
  bool in_quotes = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const char ch = line[i];
    if (in_quotes) {
      if (ch == '"' && i + 1 < line.size() && line[i + 1] == '"') {
        cur.push_back('"');
        ++i;
      } else if (ch == '"') {
        in_quotes = false;
      } else {
        cur.push_back(ch);
      }
    } else if (ch == '"') {
      in_quotes = true;
    } else if (ch == ',') {
      cols.push_back(cur);
      cur.clear();
    } else if (ch != '\r') {
      cur.push_back(ch);
    }
  }
  cols.push_back(cur);
  return cols;
}

void run_rel01(bool smoke) {
  using namespace cpulp;

  const std::string bench_exe = find_bench_exe();

  CPULP_CHECK(!bench_exe.empty());

  if (bench_exe.empty()) {
    return;
  }

  const std::string tmp = test::case_tmp_dir();

  CPULP_CHECK(!tmp.empty());

  if (tmp.empty()) {
    return;
  }

  const std::string source = test::source_dir();

  const std::string script =
      source + "/tests/integration/release_main.py";

  const std::string cmd =
      test::shell_quote(test::python()) +
      " -B " +
      test::shell_quote(script) + " " +
      test::shell_quote(tmp) + " " +
      test::shell_quote(source) + " " +
      test::shell_quote(bench_exe) + " " +
      (smoke ? "smoke" : "full");

  std::string output;

  const int rc = test::run_command(cmd, &output);

  test::note(output);

  if (rc == kExitNotImplemented) {
    if (smoke) {
      // B4 and W8A8 are already implemented.
      // An unexpected stub here is a failure.
      CPULP_CHECK(false);
      return;
    }

    CPULP_TEST_NOT_WRITTEN(
        "REL-01 waiting on core modules "
        "or sufficient CPU allocation"
    );
  }

  CPULP_CHECK(rc == 0);
}

}  // namespace

CPULP_CASE("E0-I-REL-01") {
  const std::string variant =
      cpulp::test::variant();

  if (variant != "release-portable" &&
      variant != "release-avx2") {
    CPULP_TEST_NOT_WRITTEN(
        "REL-01 requires a release candidate build"
    );
  }

  run_rel01(false);
}

CPULP_CASE("SELF-A-REL01-W8") {
  run_rel01(true);
}

CPULP_CASE("E0-I-REL-02") {
  cpulp::CpuSet allowed_set{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&allowed_set));
  std::vector<int> allowed;
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &allowed_set.bits) != 0) {
      allowed.push_back(c);
    }
  }
  if (allowed.size() < 4) {
    CPULP_TEST_NOT_WRITTEN("E0-I-REL-02 requires >= 4 allowed CPUs");
  }

  std::string cpu_map_arg;
  for (std::size_t i = 0; i < 4; ++i) {
    if (i > 0) cpu_map_arg += ',';
    cpu_map_arg += std::to_string(allowed[i]);
  }

  const std::string bench_exe = find_bench_exe();
  CPULP_CHECK(!bench_exe.empty());
  if (bench_exe.empty()) {
    return;
  }

  const std::string tmp = cpulp::test::case_tmp_dir();
  CPULP_CHECK(!tmp.empty());
  if (tmp.empty()) {
    return;
  }

  // Copy e2a_cells_v1.tsv with timed=1 so each of the 18 E2a cells executes 1 sequence + replay.
  const std::string src_e2a = cpulp::test::source_dir() + "/configs/generated/e2a_cells_v1.tsv";
  std::string tsv_text;
  CPULP_CHECK(cpulp::test::read_file(src_e2a, &tsv_text));
  std::istringstream in_tsv(tsv_text);
  std::ostringstream out_tsv;
  std::string line;
  std::vector<std::string> expected_cells;
  bool header = true;
  std::size_t timed_col = 12;
  while (std::getline(in_tsv, line)) {
    if (line.empty()) continue;
    std::vector<std::string> fields;
    std::istringstream row_ss(line);
    std::string fld;
    while (std::getline(row_ss, fld, '\t')) {
      fields.push_back(fld);
    }
    if (header) {
      for (std::size_t i = 0; i < fields.size(); ++i) {
        if (fields[i] == "timed") timed_col = i;
      }
      out_tsv << line << '\n';
      header = false;
    } else if (fields.size() > timed_col) {
      expected_cells.push_back(fields[0]);
      fields[timed_col] = "1";
      for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i > 0) out_tsv << '\t';
        out_tsv << fields[i];
      }
      out_tsv << '\n';
    }
  }
  CPULP_CHECK(expected_cells.size() == 18);

  const std::string plan_path = tmp + "/e2a_rel02.tsv";
  CPULP_CHECK(cpulp::test::write_file(plan_path, out_tsv.str()));

  const std::string out_dir = tmp + "/run_out";
  const std::string session_id = "rel02-b1-e2a";
  std::string cmd = cpulp::test::shell_quote(bench_exe) +
                    " --mode e0" +
                    " --artifacts-root " + cpulp::test::shell_quote(tmp) +
                    " --output-dir " + cpulp::test::shell_quote(out_dir) +
                    " --plan " + cpulp::test::shell_quote(plan_path) +
                    " --block e2a" +
                    " --session-id " + cpulp::test::shell_quote(session_id) +
                    " --replicate-id b1" +
                    " --cpu-map " + cpulp::test::shell_quote(cpu_map_arg);
  std::string cmd_out;
  const int rc = cpulp::test::run_command(cmd, &cmd_out);
  if (rc == cpulp::kExitNotImplemented) {
    CPULP_TEST_NOT_WRITTEN("E0-I-REL-02 waiting on core modules (cpulp_bench exited 77)");
  }
  if (rc != 0) {
    cpulp::test::note(cmd_out);
  }
  CPULP_CHECK(rc == 0);
  if (rc != 0) {
    return;
  }

  const std::string csv_path = out_dir + "/raw/" + session_id + ".csv";
  std::string val_out;
  const std::string val_cmd =
      cpulp::test::shell_quote(cpulp::test::python()) + " -B " +
      cpulp::test::shell_quote(cpulp::test::source_dir() + "/scripts/validate_raw.py") + " " +
      cpulp::test::shell_quote(csv_path);
  CPULP_CHECK(cpulp::test::run_command(val_cmd, &val_out) == 0);

  std::string csv_text;
  CPULP_CHECK(cpulp::test::read_file(csv_path, &csv_text));
  std::istringstream csv_in(csv_text);
  std::string csv_line;
  CPULP_CHECK(static_cast<bool>(std::getline(csv_in, csv_line)));
  const std::vector<std::string> cols = split_csv_row(csv_line);
  std::map<std::string, std::size_t> idx;
  for (std::size_t i = 0; i < cols.size(); ++i) {
    idx[cols[i]] = i;
  }

  std::map<std::string, std::string> seq_checksum, seq_status, rep_checksum, rep_correctness, rep_status;
  while (std::getline(csv_in, csv_line)) {
    if (csv_line.empty()) continue;
    const std::vector<std::string> row = split_csv_row(csv_line);
    if (row.size() != cols.size()) continue;
    const std::string& cid = row[idx["config_id"]];
    const std::string& kind = row[idx["sample_kind"]];
    if (kind == "sequence") {
      seq_checksum[cid] = row[idx["checksum"]];
      seq_status[cid] = row[idx["status"]];
    } else if (kind == "sequence_replay") {
      rep_checksum[cid] = row[idx["checksum"]];
      rep_correctness[cid] = row[idx["correctness"]];
      rep_status[cid] = row[idx["status"]];
    }
  }

  for (const std::string& cid : expected_cells) {
    CPULP_CHECK(seq_status[cid] == "valid");
    CPULP_CHECK(rep_status[cid] == "valid");
    CPULP_CHECK(rep_correctness[cid] == "pass");
    CPULP_CHECK(!seq_checksum[cid].empty());
    CPULP_CHECK(seq_checksum[cid] == rep_checksum[cid]);
  }
}
