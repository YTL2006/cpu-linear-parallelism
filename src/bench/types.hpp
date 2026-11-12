// src/bench/types.hpp — Starter internal API (02 C6). Owner: A (WP-0). Not public API.
// Enum <-> CSV string mapping follows 04 §5.6 (SSOT); scripts/validate_raw.py must agree
// (checked by E0-U-RAW-04).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "cpulp/partition.hpp"

namespace cpulp::bench {

enum class Mode : std::uint8_t { kE0, kPilot, kFormal, kDiagnostic };
enum class DType : std::uint8_t { kFp32, kW8A8 };
enum class Scope : std::uint8_t {
  kComputePrequantizedV1, kOperatorPreallocatedV1, kSetupV1,
  kTeardownV1, kRuntimeEmptyV1, kSequenceTotalV1
};
enum class SampleKind : std::uint8_t {
  kValidationPre, kWarmup, kTimed, kValidationPost,
  kSetupComponent, kSetupTotal, kTeardown, kEmpty, kSequence, kSequenceReplay
};
enum class SetupComponent : std::uint8_t {
  kCallerAffinity, kAllocFirstTouch, kWeightPrep, kPlan, kExecutorStart
};
enum class RecordStatus : std::uint8_t { kValid, kInvalid, kNotRun };
enum class Correctness : std::uint8_t { kPass, kFail, kNotChecked };

// One row of configs/generated/*.tsv (04 §3.3). process_block is the TSV column of the same
// name (a Starter-internal addition to the 02 C6 field list; no semantic change).
struct ConfigRow {
  std::string config_id;
  std::string experiments;
  std::string family;
  Shape shape;
  DType dtype = DType::kFp32;
  ExecutorKind executor = ExecutorKind::kDirect;
  PartitionKind partition = PartitionKind::kNone;
  std::size_t requested_p = 0;
  Scope scope = Scope::kOperatorPreallocatedV1;
  int warmups = 0;
  int timed = 0;
  std::size_t sequence_r = 0;
  std::string process_block;
};

struct SessionContext {
  Mode mode = Mode::kE0;
  std::string campaign_id, replicate_id, process_block_id, session_id;
  std::string day_id, time_window_id, manifest_id;
  std::string source_rev;
  std::string build_variant_id;
  std::string binary_sha256;
  std::string e0_group_id;
  std::uint64_t input_seed = 0;
  CpuMap cpu_map;
  std::string cpu_map_text;   // as given on the CLI, e.g. "0,1,2,3"
  std::string cpu_map_id;
};

const char* to_csv(Mode v) noexcept;
const char* to_csv(DType v) noexcept;
const char* to_csv(Scope v) noexcept;
const char* to_csv(SampleKind v) noexcept;
const char* to_csv(SetupComponent v) noexcept;
const char* to_csv(RecordStatus v) noexcept;
const char* to_csv(Correctness v) noexcept;
const char* to_csv(ExecutorKind v) noexcept;
const char* to_csv(PartitionKind v) noexcept;

bool from_csv(const std::string& s, Mode* out);
bool from_csv(const std::string& s, DType* out);
bool from_csv(const std::string& s, Scope* out);
bool from_csv(const std::string& s, SampleKind* out);
bool from_csv(const std::string& s, SetupComponent* out);
bool from_csv(const std::string& s, RecordStatus* out);
bool from_csv(const std::string& s, Correctness* out);
bool from_csv(const std::string& s, ExecutorKind* out);
bool from_csv(const std::string& s, PartitionKind* out);

// Short scope names used in the generated TSVs ("op", "cp", "seq"; 04 §3.3).
const char* scope_tsv_name(Scope v) noexcept;
bool scope_from_tsv(const std::string& s, Scope* out);

// Every (csv_field, value) pair the C++ side can emit for the enumerated columns of 04 §5.6,
// including error_code (from cpulp::to_string) and wait_policy. sync_impl_id is open until
// DF-05 and is therefore not enumerated.
struct CsvEnumValue { std::string field, value; };
std::vector<CsvEnumValue> csv_enum_table();

}  // namespace cpulp::bench
