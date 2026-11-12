// src/bench/block_plan.hpp — the list of calls one process block makes (04 §3.5; M1-R1 F04).
// Owner: A (WP-0 Starter).
//
// Single expansion layer (M1-R1 F04): the execution order is the ONLY place where an E2a cell is
// repeated. Every PlannedCall is exactly one run_config() or one run_sequence_cell() call; the
// runner never loops over ConfigRow::timed again.
//  - With --order: the (replicate, block) slice of the order file is the call list.
//    make_order.py lists each E2a cell `timed` (= 3) times, so one E2a replicate is 18 x 3 = 54
//    calls; sequence_index = 0, 1, 2 is the k-th occurrence of that cell in position order.
//  - Without --order (allowed only outside formal mode): the default order is the block's rows in
//    plan-file order, with a sequence_total_v1 row listed `timed` times consecutively (the same
//    multiset make_order.py permutes). The manifest marks it as not block-balanced.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bench/types.hpp"

namespace cpulp::bench {

struct PlannedCall {
  std::size_t row = 0;               // index into BlockPlan::rows
  std::uint32_t sequence_index = 0;  // sequence_total_v1: k-th sequence of this cell; else 0
  std::int64_t execution_order = 0;  // position in this process (order file position)
};

struct BlockPlan {
  std::vector<ConfigRow> rows;       // distinct configurations of the block
  std::vector<PlannedCall> calls;    // one entry per run_config / run_sequence_cell call
  std::string order_source;          // "order_file" | "default_plan_order"
};

// Number of calls a configuration contributes to one replicate of its block.
int calls_per_replicate(const ConfigRow& row) noexcept;

bool default_block_plan(const std::vector<ConfigRow>& all, const std::string& block,
                        BlockPlan* plan, std::string* error);

// Validates the whole order text (header; 4 fields per line; integer positions; no duplicate
// (replicate, block, position)) and the (replicate, block) slice: positions exactly 0..n-1,
// every config_id present in the plan and belonging to `block`, and the multiset equal to the
// block's expected calls (calls_per_replicate per row; nothing missing, duplicated or extra).
bool ordered_block_plan(const std::vector<ConfigRow>& all, const std::string& order_text,
                        const std::string& replicate, const std::string& block,
                        BlockPlan* plan, std::string* error);

}  // namespace cpulp::bench
