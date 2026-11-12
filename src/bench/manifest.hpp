// src/bench/manifest.hpp — session manifest JSON (manifest_v1, 04 §5.3). Owner: A (WP-0 Starter).
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "bench/types.hpp"

namespace cpulp::bench {

struct ManifestInput {
  SessionContext session;
  std::string start_utc, end_utc;
  std::string build_info_json;     // raw build_info.json text, or "" if not provided
  std::string platform_json;       // raw capture_platform.py output, or "" if not provided
  std::string matrix_sha256, order_sha256;
  std::string order_seed;
  std::string formal_authorization_id;   // M1-R2 L1: issued by run_campaign.py; "" if none
  std::int64_t clock_period_ns = 0;
  std::int64_t clock_min_delta_ns = 0;
  std::string session_status;      // "complete" | "not_run" | "invalid" | ...
  int exit_code = 0;
  std::vector<std::pair<std::string, std::string>> unknowns;   // (field, reason)
};

std::string utc_now_iso8601();
// Writes `path` exclusively (refuses to overwrite).
Status write_manifest(const std::string& path, const ManifestInput& in);

}  // namespace cpulp::bench
