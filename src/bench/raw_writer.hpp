// src/bench/raw_writer.hpp — raw_v1 CSV writer (04 §5). Owner: A (WP-0 Starter).
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

#include "bench/types.hpp"

namespace cpulp::bench {

// Column order of raw_v1 (04 §5.2). scripts/validate_raw.py holds the same list;
// E0-U-RAW-01 checks that both agree.
extern const char* const kRawColumns[];
extern const std::size_t kRawColumnCount;

// One CSV row. Numeric fields use -1 for "empty"; string fields use "".
struct SampleRecord {
  std::string config_id, experiments, family;
  std::int64_t m = -1, k = -1, n = -1;
  std::int64_t ldx = -1, ldw = -1, ldy = -1;
  std::string dtype, numerical_contract, kernel_id;
  std::string executor, wait_policy, sync_impl_id;
  std::string partition;
  std::int64_t requested_p = -1, active_p = -1, capacity = -1;
  std::string cpu_map_id;
  std::string scope;
  std::int64_t execution_order = -1;
  SampleKind sample_kind = SampleKind::kValidationPre;
  std::string component;                 // "" unless sample_kind == setup_component
  std::int64_t sample_index = 0;
  std::string sequence_id;
  std::int64_t sequence_r = 0;
  std::int64_t elapsed_ns = -1;
  std::int64_t threads_created = -1, threads_joined = -1, generation = -1;
  std::string input_seed, x_hash, w_hash, wq_hash;
  std::string scale_x, scale_w;          // hex-float strings
  std::string checksum;
  Correctness correctness = Correctness::kNotChecked;
  RecordStatus status = RecordStatus::kNotRun;
  std::string error_code = "ok";
  std::string error_site;
  std::int64_t sys_errno = 0;
};

class RawWriter {
 public:
  RawWriter() = default;
  RawWriter(const RawWriter&) = delete;
  RawWriter& operator=(const RawWriter&) = delete;
  ~RawWriter();

  // Creates `path` exclusively (refuses to overwrite) and writes the header row.
  Status open(const char* path, const SessionContext& session);
  // Writes and flushes one row (rows survive a later stub exit).
  Status write(const SampleRecord& record);
  Status close();
  std::size_t rows_written() const { return rows_; }

 private:
  std::FILE* file_ = nullptr;
  SessionContext session_;
  std::size_t rows_ = 0;
};

std::string csv_escape(const std::string& field);

}  // namespace cpulp::bench
