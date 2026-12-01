// src/bench/placement.cpp — Placement sidecar writer (WP-0).
#include "bench/placement.hpp"

#include <cerrno>
#include <locale>
#include <sstream>

#include "bench/json_util.hpp"

namespace cpulp::bench {
namespace {

void emit_status(
    std::ostream& os,
    const std::optional<Status>& st) {
  if (!st.has_value()) {
    os << "null";
    return;
  }

  os << "{"
     << "\"error_code\":"
     << json_quote(to_string(st->code))
     << ",\"error_site\":"
     << json_quote(
            st->site != nullptr ? st->site : "")
     << ",\"sys_errno\":"
     << st->sys_errno
     << "}";
}

void emit_cpu_set(
    std::ostream& os,
    const std::optional<CpuSet>& set) {
  if (!set.has_value()) {
    os << "null";
    return;
  }

  os << "[";

  bool first = true;

  for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
    if (!CPU_ISSET(cpu, &set->bits)) {
      continue;
    }

    if (!first) os << ",";

    os << cpu;
    first = false;
  }

  os << "]";
}

void emit_report(
    std::ostream& os,
    const std::optional<WorkerAffinityReport>& report) {
  if (!report.has_value()) {
    os << "null";
    return;
  }

  os << "{"
     << "\"workers\":" << report->workers
     << ",\"entries\":[";

  for (std::size_t r = 1;
       r <= report->workers;
       ++r) {
    if (r > 1) os << ",";

    os << "{"
       << "\"participant\":" << r
       << ",\"requested_cpu\":"
       << report->worker_requested_cpu[r]
       << ",\"observed_cpu\":"
       << report->worker_observed_cpu[r]
       << "}";
  }

  os << "]}";
}

bool valid_report(
    const std::optional<WorkerAffinityReport>& report) {
  return !report.has_value() ||
         report->workers < kMaxParticipants;
}

}  // namespace

Status write_placement(
    std::FILE* file,
    const ConfigRow& row,
    const SessionContext& session,
    std::int64_t execution_order,
    const PlacementEvidence& evidence) {
  if (file == nullptr) {
    return Status{
        ErrorCode::kInvalidArgument,
        0,
        "placement.write.null_file"
    };
  }

  if (!valid_report(evidence.start_report)) {
    return Status{
        ErrorCode::kInternal,
        0,
        "placement.start_report.size"
    };
  }

  for (const SpawnCallPlacement& call :
       evidence.spawn_calls) {
    if (!valid_report(call.report)) {
      return Status{
          ErrorCode::kInternal,
          0,
          "placement.spawn_report.size"
      };
    }
  }

  std::ostringstream os;

  os.imbue(std::locale::classic());

  os << "{"
     << "\"schema_version\":\"placement_v1\""
     << ",\"session_id\":"
     << json_quote(session.session_id)
     << ",\"config_id\":"
     << json_quote(row.config_id)
     << ",\"execution_order\":"
     << execution_order
     << ",\"executor\":"
     << json_quote(to_csv(row.executor))
     << ",\"scope\":"
     << json_quote(to_csv(row.scope))
     << ",\"requested_p\":"
     << row.requested_p;

  // Caller placement.
  os << ",\"caller\":{"
     << "\"original_allowed\":";

  emit_cpu_set(os, evidence.original_allowed);

  os << ",\"requested_cpu\":"
     << evidence.caller_requested_cpu
     << ",\"observed_cpu\":"
     << evidence.caller_observed_cpu
     << ",\"acquire_status\":";

  emit_status(os, evidence.acquire_status);

  os << ",\"release_status\":";

  emit_status(os, evidence.release_status);

  os << "}";

  // Report captured after executor start.
  os << ",\"executor_start_status\":";

  emit_status(os, evidence.start_status);

  os << ",\"start_report\":";

  emit_report(os, evidence.start_report);

  // Reports captured after individual Spawn calls.
  os << ",\"spawn_calls\":[";

  for (std::size_t i = 0;
       i < evidence.spawn_calls.size();
       ++i) {
    if (i > 0) os << ",";

    const SpawnCallPlacement& call =
        evidence.spawn_calls[i];

    os << "{"
       << "\"sample_kind\":"
       << json_quote(to_csv(call.sample_kind))
       << ",\"sample_index\":"
       << call.sample_index
       << ",\"active_p\":"
       << call.active_p
       << ",\"status\":";

    emit_status(
        os,
        std::optional<Status>{call.status});

    os << ",\"report\":";

    emit_report(os, call.report);

    os << "}";
  }

  os << "]}\n";

  if (!os.good()) {
    return Status{
        ErrorCode::kInternal,
        0,
        "placement.serialize"
    };
  }

  const std::string line = os.str();

  errno = 0;

  if (std::fwrite(
          line.data(),
          1,
          line.size(),
          file) != line.size()) {
    return Status{
        ErrorCode::kInternal,
        errno,
        "placement.write"
    };
  }

  if (std::fflush(file) != 0) {
    return Status{
        ErrorCode::kInternal,
        errno,
        "placement.flush"
    };
  }

  return Status{};
}

}  // namespace cpulp::bench