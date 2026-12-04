// src/bench/raw_writer.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "bench/raw_writer.hpp"

#include <vector>
#include <cerrno>

#include "cpulp/version.hpp"

namespace cpulp::bench {

const char* const kRawColumns[] = {
    "schema_version", "mode", "campaign_id", "replicate_id", "process_block_id", "session_id",
    "day_id", "time_window_id", "source_rev", "build_variant_id", "binary_sha256", "e0_group_id",
    "manifest_id", "matrix_version", "config_id", "experiments", "family", "m", "k", "n",
    "ldx", "ldw", "ldy", "dtype", "numerical_contract", "kernel_id", "executor", "wait_policy",
    "sync_impl_id", "partition", "requested_p", "active_p", "capacity", "cpu_map_id", "scope",
    "execution_order", "sample_kind", "component", "sample_index", "sequence_id", "sequence_r",
    "elapsed_ns", "threads_created", "threads_joined", "generation", "input_seed", "x_hash",
    "w_hash", "wq_hash", "scale_x", "scale_w", "checksum", "correctness", "status", "error_code",
    "error_site", "sys_errno"};
const std::size_t kRawColumnCount = sizeof(kRawColumns) / sizeof(kRawColumns[0]);

namespace {
std::string num(std::int64_t v) { return v < 0 ? std::string() : std::to_string(v); }
std::string signed_num(std::int64_t v) { return std::to_string(v); }
}  // namespace

std::string csv_escape(const std::string& f) {
  if (f.find_first_of(",\"\r\n") == std::string::npos) return f;
  std::string o = "\"";
  for (const char c : f) {
    if (c == '"') o += "\"\"";
    else o.push_back(c);
  }
  o += "\"";
  return o;
}

RawWriter::~RawWriter() {
  if (file_ != nullptr) std::fclose(file_);
}

Status RawWriter::open(const char* path, const SessionContext& session) {
  if (file_ != nullptr) return Status{ErrorCode::kInvalidArgument, 0, "raw_writer.open.twice"};
  file_ = std::fopen(path, "wx");   // C11 exclusive mode: never overwrite an existing file
  if (file_ == nullptr) return Status{ErrorCode::kInvalidArgument, 0, "raw_writer.open.exclusive"};
  session_ = session;
  rows_ = 0;
  errno = 0;

  for(std::size_t i = 0; i < kRawColumnCount; ++i) {
      if(std::fputs(kRawColumns[i], file_) == EOF ||
         std::fputc(i + 1 < kRawColumnCount ? ',' : '\n', file_) == EOF) {
          const int err = errno;
          (void)close();
          return Status{ErrorCode::kInternal, err, "raw_writer.header.write"};
      }
  }

  if(std::fflush(file_) != 0 || std::ferror(file_)) {
      const int err = errno;
      (void)close();
      return Status{ErrorCode::kInternal, err, "raw_writer.header.flush"};
  }

  return Status{};
}

Status RawWriter::write(const SampleRecord& r) {
  if (file_ == nullptr) return Status{ErrorCode::kInvalidArgument, 0, "raw_writer.write.closed"};
  const SessionContext& s = session_;
  const std::vector<std::string> f = {
      kRawSchemaVersion, to_csv(s.mode), s.campaign_id, s.replicate_id, s.process_block_id,
      s.session_id, s.day_id, s.time_window_id, s.source_rev, s.build_variant_id, s.binary_sha256,
      s.e0_group_id, s.manifest_id, kMatrixVersion, r.config_id, r.experiments, r.family,
      num(r.m), num(r.k), num(r.n), num(r.ldx), num(r.ldw), num(r.ldy), r.dtype,
      r.numerical_contract, r.kernel_id, r.executor, r.wait_policy, r.sync_impl_id, r.partition,
      num(r.requested_p), num(r.active_p), num(r.capacity), r.cpu_map_id, r.scope,
      num(r.execution_order), to_csv(r.sample_kind), r.component, num(r.sample_index),
      r.sequence_id, num(r.sequence_r), num(r.elapsed_ns), num(r.threads_created),
      num(r.threads_joined), num(r.generation), r.input_seed, r.x_hash, r.w_hash, r.wq_hash,
      r.scale_x, r.scale_w, r.checksum, to_csv(r.correctness), to_csv(r.status), r.error_code,
      r.error_site, signed_num(r.sys_errno)};
  if (f.size() != kRawColumnCount) return Status{ErrorCode::kInternal, 0, "raw_writer.width"};
  errno = 0;

  if(std::ferror(file_)) {
      return Status{ErrorCode::kInternal, errno, "raw_writer.previous_error"};
  }

  for(std::size_t i = 0; i < f.size(); ++i) {
      const std::string e = csv_escape(f[i]);

      if(std::fwrite(e.data(), 1, e.size(), file_) != e.size() ||
         std::fputc(i + 1 < f.size() ? ',' : '\n', file_) == EOF) {
          return Status{ErrorCode::kInternal, errno, "raw_writer.write"};
      }
  }

  if(std::fflush(file_) != 0 || std::ferror(file_)) {
      return Status{ErrorCode::kInternal, errno, "raw_writer.flush"};
  }
  ++rows_;
  return Status{};
}

Status RawWriter::close() {
  if (file_ == nullptr) return Status{};
  errno = 0;
  const int rc = std::fclose(file_);
  const int err = errno;
  file_ = nullptr;

  return rc == 0
      ? Status{}
      : Status{ErrorCode::kInternal, err, "raw_writer.close"};
}

}  // namespace cpulp::bench
