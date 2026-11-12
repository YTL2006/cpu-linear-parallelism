// tests/unit/raw_test.cpp — E0-U-RAW-01, E0-U-RAW-04 (05 §3.8). Owner: A (WP-0 Starter).
// The CSV is written by the real RawWriter into a scratch directory under the artifacts root and
// validated by scripts/validate_raw.py; the C++ enum table is compared with the Python sets.
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

#include "bench/raw_writer.hpp"
#include "bench/types.hpp"
#include "test_harness.hpp"

namespace {

std::string script(const char* name) {
  return cpulp::test::shell_quote(cpulp::test::python()) + " -B " +
         cpulp::test::shell_quote(cpulp::test::source_dir() + "/scripts/" + name);
}

cpulp::bench::SampleRecord record(const char* config_id, cpulp::bench::SampleKind kind, int index,
                                  cpulp::bench::RecordStatus status) {
  using namespace cpulp::bench;
  SampleRecord r;
  r.config_id = config_id;
  r.experiments = "E1;E2;E3";
  r.family = "q";
  r.m = 8; r.k = 2048; r.n = 2048; r.ldx = 2048; r.ldw = 2048; r.ldy = 2048;
  r.dtype = "fp32";
  r.numerical_contract = "fp32_ikj_v1";
  r.kernel_id = "fp32_ikj_unpacked_v1";
  r.executor = "pool";
  r.wait_policy = "blocking_condvar_v1";
  r.sync_impl_id = "pool_percv_v1";
  r.partition = "n";
  r.requested_p = 4; r.active_p = 4; r.capacity = 4;
  r.cpu_map_id = "map-test";
  r.scope = "operator_preallocated_v1";
  r.execution_order = 0;
  r.sample_kind = kind;
  r.sample_index = index;
  r.elapsed_ns = kind == SampleKind::kTimed ? 12345 : -1;
  r.input_seed = "7";
  r.x_hash = "0123456789abcdef";
  r.w_hash = "fedcba9876543210";
  r.checksum = kind == SampleKind::kValidationPre ? "00000000deadbeef" : "";
  r.correctness = kind == SampleKind::kValidationPre ? Correctness::kPass : Correctness::kNotChecked;
  r.status = status;
  r.error_code = status == RecordStatus::kValid ? "ok" : "not_implemented";
  r.error_site = status == RecordStatus::kValid ? "" : "synthetic, test only";   // comma -> CSV quoting
  return r;
}

}  // namespace

CPULP_CASE("E0-U-RAW-01") {
  using namespace cpulp::bench;
  const std::string dir = cpulp::test::case_tmp_dir();
  CPULP_CHECK(!dir.empty());
  const std::string csv = dir + "/session.csv";
  SessionContext s;
  s.mode = Mode::kE0;
  s.campaign_id = "c-test";
  s.replicate_id = "r1";
  s.process_block_id = "q-m8";
  s.session_id = "c-test-r1-q-m8";
  s.binary_sha256 = std::string(64, 'a');
  RawWriter w;
  CPULP_CHECK_OK(w.open(csv.c_str(), s));
  CPULP_CHECK_OK(w.write(record("q-m8-fp32-pool-n-p4-op", SampleKind::kValidationPre, 0, RecordStatus::kValid)));
  CPULP_CHECK_OK(w.write(record("q-m8-fp32-pool-n-p4-op", SampleKind::kTimed, 0, RecordStatus::kValid)));
  CPULP_CHECK_OK(w.write(record("q-m8-fp32-pool-n-p4-op", SampleKind::kTimed, 1, RecordStatus::kValid)));
  SampleRecord comp = record("q-m8-fp32-pool-n-p4-op", SampleKind::kSetupComponent, 0, RecordStatus::kValid);
  comp.component = to_csv(SetupComponent::kExecutorStart);
  CPULP_CHECK_OK(w.write(comp));
  CPULP_CHECK_OK(w.write(record("q-m8-fp32-direct-none-p1-op", SampleKind::kValidationPre, 0, RecordStatus::kNotRun)));
  CPULP_CHECK(w.rows_written() == 5);
  CPULP_CHECK_OK(w.close());
  // The writer refuses to overwrite an existing file.
  RawWriter again;
  CPULP_EXPECT_CODE(again.open(csv.c_str(), s), cpulp::ErrorCode::kInvalidArgument);

  std::string out;
  CPULP_CHECK(cpulp::test::run_command(script("validate_raw.py") + " --json " + cpulp::test::shell_quote(csv), &out) == 0);
  CPULP_CHECK(out.find("\"rows\": 5") != std::string::npos);
  CPULP_CHECK(out.find("\"not_run\": 1") != std::string::npos);

  // C++ header == Python column list.
  std::string cols;
  CPULP_CHECK(cpulp::test::run_command(script("validate_raw.py") + " --print-columns", &cols) == 0);
  std::string expect;
  for (std::size_t i = 0; i < kRawColumnCount; ++i) expect += std::string(kRawColumns[i]) + "\n";
  CPULP_CHECK(cols == expect);
}

CPULP_CASE("E0-U-RAW-04") {
  using namespace cpulp::bench;
  // Round trip for every bench enum value (04 §5.6).
  int mismatches = 0;
  for (int i = 0; i < 4; ++i) { Mode v{}; mismatches += !(from_csv(to_csv(static_cast<Mode>(i)), &v) && v == static_cast<Mode>(i)); }
  for (int i = 0; i < 2; ++i) { DType v{}; mismatches += !(from_csv(to_csv(static_cast<DType>(i)), &v) && v == static_cast<DType>(i)); }
  for (int i = 0; i < 6; ++i) { Scope v{}; mismatches += !(from_csv(to_csv(static_cast<Scope>(i)), &v) && v == static_cast<Scope>(i)); }
  for (int i = 0; i < 10; ++i) { SampleKind v{}; mismatches += !(from_csv(to_csv(static_cast<SampleKind>(i)), &v) && v == static_cast<SampleKind>(i)); }
  for (int i = 0; i < 5; ++i) { SetupComponent v{}; mismatches += !(from_csv(to_csv(static_cast<SetupComponent>(i)), &v) && v == static_cast<SetupComponent>(i)); }
  for (int i = 0; i < 3; ++i) { RecordStatus v{}; mismatches += !(from_csv(to_csv(static_cast<RecordStatus>(i)), &v) && v == static_cast<RecordStatus>(i)); }
  for (int i = 0; i < 3; ++i) { Correctness v{}; mismatches += !(from_csv(to_csv(static_cast<Correctness>(i)), &v) && v == static_cast<Correctness>(i)); }
  for (int i = 0; i < 3; ++i) { cpulp::ExecutorKind v{}; mismatches += !(from_csv(to_csv(static_cast<cpulp::ExecutorKind>(i)), &v) && v == static_cast<cpulp::ExecutorKind>(i)); }
  for (int i = 0; i < 3; ++i) { cpulp::PartitionKind v{}; mismatches += !(from_csv(to_csv(static_cast<cpulp::PartitionKind>(i)), &v) && v == static_cast<cpulp::PartitionKind>(i)); }
  CPULP_CHECK(mismatches == 0);
  // Unknown strings are rejected.
  Mode m{};
  Scope sc{};
  CPULP_CHECK(!from_csv(std::string("Formal"), &m));
  CPULP_CHECK(!from_csv(std::string("operator_preallocated_v2"), &sc));
  CPULP_CHECK(!from_csv(std::string(""), &m));

  // C++ table == Python allowed sets (both directions), incl. error_code from status.hpp.
  const std::string dir = cpulp::test::case_tmp_dir();
  CPULP_CHECK(!dir.empty());
  std::ostringstream table;
  for (const CsvEnumValue& e : csv_enum_table()) table << e.field << "\t" << e.value << "\n";
  const std::string path = dir + "/enum_table.tsv";
  CPULP_CHECK(cpulp::test::write_file(path, table.str()));
  std::string out;
  CPULP_CHECK(cpulp::test::run_command(script("validate_raw.py") + " --check-enum-table " + cpulp::test::shell_quote(path), &out) == 0);
  CPULP_CHECK(out.find("RESULT: OK") != std::string::npos);
  // Negative control: a table with an extra value must be rejected by the Python side.
  const std::string bad = dir + "/enum_table_bad.tsv";
  CPULP_CHECK(cpulp::test::write_file(bad, table.str() + "status\tskipped\n"));
  out.clear();
  CPULP_CHECK(cpulp::test::run_command(script("validate_raw.py") + " --check-enum-table " + cpulp::test::shell_quote(bad), &out) != 0);
}
