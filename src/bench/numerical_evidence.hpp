// Untimed RQ3 numerical evidence replay (NUMERICAL section 4).
// Owner: A (WP-0). Not a public API.

#pragma once

#include <string>
#include <vector>

#include "bench/types.hpp"

namespace cpulp::bench {

Status run_numerical_replay(
    const std::vector<ConfigRow>& rows,
    const SessionContext& session,
    const std::string& plan_sha256,
    const std::string& output_path);

}  // namespace cpulp::bench
