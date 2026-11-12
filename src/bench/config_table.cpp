// src/bench/config_table.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "bench/config_table.hpp"

#include <cstdlib>
#include <fstream>

namespace cpulp::bench {

const char* const kConfigTsvColumns[] = {
    "config_id", "experiments", "family",  "m",        "k",      "n",
    "dtype",     "executor",    "partition", "requested_p", "scope", "warmups",
    "timed",     "sequence_r",  "process_block"};
const std::size_t kConfigTsvColumnCount = sizeof(kConfigTsvColumns) / sizeof(kConfigTsvColumns[0]);

namespace {

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (true) {
    const std::size_t tab = line.find('\t', start);
    out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
    if (tab == std::string::npos) break;
    start = tab + 1;
  }
  return out;
}

bool parse_size(const std::string& s, std::size_t* out) {
  if (s.empty()) return false;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
  }
  char* end = nullptr;
  const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
  if (end == nullptr || *end != '\0') return false;
  *out = static_cast<std::size_t>(v);
  return true;
}

constexpr Status bad(const char* site) { return Status{ErrorCode::kInvalidArgument, 0, site}; }

}  // namespace

Status load_config_table(const char* path, std::vector<ConfigRow>* rows) {
  if (path == nullptr || rows == nullptr) return bad("config_table.args");
  std::ifstream in(path);
  if (!in) return bad("config_table.open");
  rows->clear();
  std::string line;
  if (!std::getline(in, line)) return bad("config_table.empty");
  const std::vector<std::string> header = split_tabs(line);
  if (header.size() != kConfigTsvColumnCount) return bad("config_table.header_width");
  for (std::size_t i = 0; i < kConfigTsvColumnCount; ++i) {
    if (header[i] != kConfigTsvColumns[i]) return bad("config_table.header_name");
  }
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    const std::vector<std::string> f = split_tabs(line);
    if (f.size() != kConfigTsvColumnCount) return bad("config_table.row_width");
    ConfigRow r;
    std::size_t warmups = 0, timed = 0;
    r.config_id = f[0];
    r.experiments = f[1];
    r.family = f[2];
    if (!parse_size(f[3], &r.shape.m) || !parse_size(f[4], &r.shape.k) || !parse_size(f[5], &r.shape.n))
      return bad("config_table.shape");
    if (!from_csv(f[6], &r.dtype)) return bad("config_table.dtype");
    if (!from_csv(f[7], &r.executor)) return bad("config_table.executor");
    if (!from_csv(f[8], &r.partition)) return bad("config_table.partition");
    if (!parse_size(f[9], &r.requested_p)) return bad("config_table.requested_p");
    if (!scope_from_tsv(f[10], &r.scope)) return bad("config_table.scope");
    if (!parse_size(f[11], &warmups) || !parse_size(f[12], &timed)) return bad("config_table.counts");
    if (!parse_size(f[13], &r.sequence_r)) return bad("config_table.sequence_r");
    r.warmups = static_cast<int>(warmups);
    r.timed = static_cast<int>(timed);
    r.process_block = f[14];
    if (r.config_id.empty() || r.process_block.empty()) return bad("config_table.ids");
    rows->push_back(std::move(r));
  }
  return Status{};
}

std::string format_config_row(const ConfigRow& r) {
  std::string s;
  s += r.config_id + "\t" + r.experiments + "\t" + r.family + "\t";
  s += std::to_string(r.shape.m) + "\t" + std::to_string(r.shape.k) + "\t" + std::to_string(r.shape.n) + "\t";
  s += std::string(to_csv(r.dtype)) + "\t" + to_csv(r.executor) + "\t" + to_csv(r.partition) + "\t";
  s += std::to_string(r.requested_p) + "\t" + scope_tsv_name(r.scope) + "\t";
  s += std::to_string(r.warmups) + "\t" + std::to_string(r.timed) + "\t" + std::to_string(r.sequence_r) + "\t";
  s += r.process_block;
  return s;
}

}  // namespace cpulp::bench
