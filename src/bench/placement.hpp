// src/bench/placement.hpp — Runner placement evidence (WP-0, owner A).
#pragma once

#include <cstdio>
#include <optional>
#include <vector>

#include "bench/types.hpp"

namespace cpulp::bench {

struct SpawnCallPlacement {
  SampleKind sample_kind;
  std::int64_t sample_index;
  std::size_t active_p;
  Status status;

  std::optional<WorkerAffinityReport> report;
};

struct PlacementEvidence {
  std::optional<Status> acquire_status;
  std::optional<CpuSet> original_allowed;
  int caller_requested_cpu = -1;
  int caller_observed_cpu = -1;

  std::optional<Status> start_status;
  std::optional<WorkerAffinityReport> start_report;

  std::vector<SpawnCallPlacement> spawn_calls;

  std::optional<Status> release_status;
};

Status write_placement(
    std::FILE* file,
    const ConfigRow& row,
    const SessionContext& session,
    std::int64_t execution_order,
    const PlacementEvidence& evidence);

}  // namespace cpulp::bench