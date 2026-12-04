// src/bench/sequence.hpp — E2a sequence_total_v1 driver (04 §2.6). Owner: C (WP-C5).
// Signature note: 02 C6 lists run_sequence_cell(row, session, sequence_index, RawWriter&);
// the block inputs and the row vector are passed explicitly, as for run_config (scopes.hpp).
// Call contract (M1-R1 F04): the runner calls this exactly ONCE per execution-order entry, i.e.
// once per sequence; one E2a replicate = 18 cells x 3 = 54 calls. sequence_index (0, 1, 2) is the
// k-th occurrence of the cell in the order; execution_order is the order position. Do not loop
// over row.timed here.
#pragma once

#include <cstdint>
#include <vector>

#include "bench/scopes.hpp"

namespace cpulp::bench {

Status run_sequence_cell(const ConfigRow& row, const SessionContext& session,
                         const BlockInputs& inputs, std::uint32_t sequence_index,
                         std::int64_t execution_order,
                         std::vector<SampleRecord>* out,
                         PlacementEvidence* evidence = nullptr);

}  // namespace cpulp::bench
