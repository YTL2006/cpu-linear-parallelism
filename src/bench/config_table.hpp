// src/bench/config_table.hpp — reads configs/generated/*.tsv (04 §3.3). Owner: A (WP-0 Starter).
#pragma once

#include <string>
#include <vector>

#include "bench/types.hpp"

namespace cpulp::bench {

// Expected header of main_matrix_v1.tsv / e2a_cells_v1.tsv, in column order.
extern const char* const kConfigTsvColumns[];
extern const std::size_t kConfigTsvColumnCount;

// May allocate; not on any hot path. Rejects unknown columns, bad enums, bad integers.
Status load_config_table(const char* path, std::vector<ConfigRow>* rows);

// Re-serializes a row exactly as expand_matrix.py writes it (used by E0-U-CFG-02).
std::string format_config_row(const ConfigRow& row);

}  // namespace cpulp::bench
