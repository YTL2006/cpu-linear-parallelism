// tests/unit/config_test.cpp — E0-U-CFG-02 (05 §3.8). Owner: A (WP-0 Starter).
// C++ load_config_table reads the committed TSVs; every row re-serialized by C++ must equal the
// row that scripts/expand_matrix.py regenerates from configs/matrix_v1.json.
#include <sstream>
#include <string>
#include <vector>

#include "bench/config_table.hpp"
#include "test_harness.hpp"

namespace {

std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream ss(text);
  std::string line;
  while (std::getline(ss, line)) {
    if (!line.empty()) out.push_back(line);
  }
  return out;
}

void compare(const char* file, const char* which, std::size_t expected_rows) {
  using namespace cpulp;
  const std::string path = test::source_dir() + "/configs/generated/" + file;
  std::vector<bench::ConfigRow> rows;
  CPULP_CHECK_OK(bench::load_config_table(path.c_str(), &rows));
  CPULP_CHECK(rows.size() == expected_rows);
  std::string py;
  const int rc = test::run_command(test::shell_quote(test::python()) + " -B " +
                                       test::shell_quote(test::source_dir() + "/scripts/expand_matrix.py") +
                                       " --print " + which,
                                   &py);
  CPULP_CHECK(rc == 0);
  const std::vector<std::string> pylines = lines_of(py);
  CPULP_CHECK(pylines.size() == expected_rows + 1);
  std::string header;
  for (std::size_t i = 0; i < bench::kConfigTsvColumnCount; ++i) {
    header += (i ? "\t" : "") + std::string(bench::kConfigTsvColumns[i]);
  }
  CPULP_CHECK(!pylines.empty() && pylines[0] == header);
  std::size_t equal = 0;
  for (std::size_t i = 0; i < rows.size() && i + 1 < pylines.size(); ++i) {
    if (bench::format_config_row(rows[i]) == pylines[i + 1]) ++equal;
  }
  CPULP_CHECK(equal == expected_rows);
}

}  // namespace

CPULP_CASE("E0-U-CFG-02") {
  compare("main_matrix_v1.tsv", "main", 164);
  compare("e2a_cells_v1.tsv", "e2a", 18);
  // A malformed table is rejected, not partially loaded.
  const std::string dir = cpulp::test::case_tmp_dir();
  CPULP_CHECK(!dir.empty());
  const std::string bad = dir + "/bad.tsv";
  CPULP_CHECK(cpulp::test::write_file(bad, "config_id\tbogus\n"));
  std::vector<cpulp::bench::ConfigRow> rows;
  CPULP_EXPECT_CODE(cpulp::bench::load_config_table(bad.c_str(), &rows), cpulp::ErrorCode::kInvalidArgument);
}
