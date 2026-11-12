// src/bench/sequence.cpp — WP-C5 (owner C): Q1–Q10 of sequence_total_v1 with t0/t1 exactly as
// 04 §2.6, failure cleanup, and the untimed replay. SKELETON: stub.
#include "bench/sequence.hpp"

namespace cpulp::bench {

Status run_sequence_cell(const ConfigRow&, const SessionContext&, const BlockInputs&,
                         std::uint32_t, std::int64_t, std::vector<SampleRecord>*) {
  CPULP_STATUS_STUB("WP-C5 run_sequence_cell");
}

}  // namespace cpulp::bench
