// src/bench/csv_enums.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include <cstddef>
#include <string>
#include <vector>

#include "bench/types.hpp"

namespace cpulp::bench {
namespace {

template <class E, std::size_t N>
bool lookup(const std::string& s, const char* const (&names)[N], E* out) {
  for (std::size_t i = 0; i < N; ++i) {
    if (s == names[i]) {
      *out = static_cast<E>(i);
      return true;
    }
  }
  return false;
}

template <class E, std::size_t N>
const char* name_of(E v, const char* const (&names)[N]) noexcept {
  const auto i = static_cast<std::size_t>(v);
  return i < N ? names[i] : "";
}

constexpr const char* kMode[] = {"e0", "pilot", "formal", "diagnostic"};
constexpr const char* kDType[] = {"fp32", "w8a8"};
constexpr const char* kScope[] = {"compute_prequantized_v1", "operator_preallocated_v1", "setup_v1",
                                  "teardown_v1", "runtime_empty_v1", "sequence_total_v1"};
constexpr const char* kScopeTsv[] = {"cp", "op", "setup", "teardown", "empty", "seq"};
constexpr const char* kSampleKind[] = {"validation_pre", "warmup", "timed", "validation_post",
                                       "setup_component", "setup_total", "teardown", "empty",
                                       "sequence", "sequence_replay"};
constexpr const char* kComponent[] = {"caller_affinity", "alloc_first_touch", "weight_prep", "plan",
                                      "executor_start"};
constexpr const char* kStatus[] = {"valid", "invalid", "not_run"};
constexpr const char* kCorrectness[] = {"pass", "fail", "not_checked"};
constexpr const char* kExecutor[] = {"direct", "spawn", "pool"};
constexpr const char* kPartition[] = {"none", "m", "n"};
constexpr const char* kWaitPolicy[] = {"none", "spawn_start_barrier_v1+join", "blocking_condvar_v1"};

template <std::size_t N>
void append(std::vector<CsvEnumValue>* out, const char* field, const char* const (&names)[N]) {
  for (const char* n : names) out->push_back({field, n});
}

}  // namespace

const char* to_csv(Mode v) noexcept { return name_of(v, kMode); }
const char* to_csv(DType v) noexcept { return name_of(v, kDType); }
const char* to_csv(Scope v) noexcept { return name_of(v, kScope); }
const char* to_csv(SampleKind v) noexcept { return name_of(v, kSampleKind); }
const char* to_csv(SetupComponent v) noexcept { return name_of(v, kComponent); }
const char* to_csv(RecordStatus v) noexcept { return name_of(v, kStatus); }
const char* to_csv(Correctness v) noexcept { return name_of(v, kCorrectness); }
const char* to_csv(ExecutorKind v) noexcept { return name_of(v, kExecutor); }
const char* to_csv(PartitionKind v) noexcept { return name_of(v, kPartition); }

bool from_csv(const std::string& s, Mode* out) { return lookup(s, kMode, out); }
bool from_csv(const std::string& s, DType* out) { return lookup(s, kDType, out); }
bool from_csv(const std::string& s, Scope* out) { return lookup(s, kScope, out); }
bool from_csv(const std::string& s, SampleKind* out) { return lookup(s, kSampleKind, out); }
bool from_csv(const std::string& s, SetupComponent* out) { return lookup(s, kComponent, out); }
bool from_csv(const std::string& s, RecordStatus* out) { return lookup(s, kStatus, out); }
bool from_csv(const std::string& s, Correctness* out) { return lookup(s, kCorrectness, out); }
bool from_csv(const std::string& s, ExecutorKind* out) { return lookup(s, kExecutor, out); }
bool from_csv(const std::string& s, PartitionKind* out) { return lookup(s, kPartition, out); }

const char* scope_tsv_name(Scope v) noexcept { return name_of(v, kScopeTsv); }
bool scope_from_tsv(const std::string& s, Scope* out) { return lookup(s, kScopeTsv, out); }

std::vector<CsvEnumValue> csv_enum_table() {
  std::vector<CsvEnumValue> t;
  append(&t, "mode", kMode);
  append(&t, "dtype", kDType);
  append(&t, "executor", kExecutor);
  append(&t, "partition", kPartition);
  append(&t, "scope", kScope);
  append(&t, "sample_kind", kSampleKind);
  append(&t, "component", kComponent);
  append(&t, "status", kStatus);
  append(&t, "correctness", kCorrectness);
  append(&t, "wait_policy", kWaitPolicy);
  for (std::size_t c = 0; c <= static_cast<std::size_t>(ErrorCode::kInternal); ++c) {
    t.push_back({"error_code", to_string(static_cast<ErrorCode>(c))});
  }
  return t;
}

}  // namespace cpulp::bench
