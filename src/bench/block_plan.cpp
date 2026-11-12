// src/bench/block_plan.cpp — Starter (WP-0, owner A). See block_plan.hpp (M1-R1 F04).
#include "bench/block_plan.hpp"

#include <cerrno>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace cpulp::bench {

int calls_per_replicate(const ConfigRow& row) noexcept {
  return row.scope == Scope::kSequenceTotalV1 ? row.timed : 1;
}

bool default_block_plan(const std::vector<ConfigRow>& all, const std::string& block,
                        BlockPlan* plan, std::string* error) {
  plan->rows.clear();
  plan->calls.clear();
  plan->order_source = "default_plan_order";
  for (const ConfigRow& r : all) {
    if (r.process_block == block) plan->rows.push_back(r);
  }
  for (std::size_t i = 0; i < plan->rows.size(); ++i) {
    const int n = calls_per_replicate(plan->rows[i]);
    if (n < 1) {
      *error = "configuration " + plan->rows[i].config_id + " has timed < 1";
      return false;
    }
    for (int q = 0; q < n; ++q) {
      plan->calls.push_back(PlannedCall{i, static_cast<std::uint32_t>(q),
                                        static_cast<std::int64_t>(plan->calls.size())});
    }
  }
  if (plan->calls.empty()) {
    *error = "no configurations for block " + block;
    return false;
  }
  return true;
}

namespace {

bool parse_position(const std::string& s, long* out) {
  if (s.empty()) return false;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
  }
  errno = 0;
  char* end = nullptr;
  const long v = std::strtol(s.c_str(), &end, 10);
  if (errno != 0 || end == nullptr || *end != '\0') return false;
  *out = v;
  return true;
}

}  // namespace

bool ordered_block_plan(const std::vector<ConfigRow>& all, const std::string& order_text,
                        const std::string& replicate, const std::string& block,
                        BlockPlan* plan, std::string* error) {
  plan->rows.clear();
  plan->calls.clear();
  plan->order_source = "order_file";
  std::istringstream in(order_text);
  std::string line;
  if (!std::getline(in, line) || line != "replicate\tblock\tposition\tconfig_id") {
    *error = "order: unexpected header";
    return false;
  }
  std::map<std::string, const ConfigRow*> by_id;
  for (const ConfigRow& r : all) by_id[r.config_id] = &r;

  std::set<std::pair<std::string, std::pair<std::string, long>>> seen;   // (rep, (block, pos))
  std::map<long, std::string> slice;                                    // position -> config_id
  long line_no = 1;
  while (std::getline(in, line)) {
    ++line_no;
    std::vector<std::string> f;
    std::istringstream ss(line);
    std::string field;
    while (std::getline(ss, field, '\t')) f.push_back(field);
    if (f.size() != 4) {
      *error = "order line " + std::to_string(line_no) + ": expected 4 fields";
      return false;
    }
    long pos = 0;
    if (!parse_position(f[2], &pos)) {
      *error = "order line " + std::to_string(line_no) + ": bad position '" + f[2] + "'";
      return false;
    }
    if (!seen.insert({f[0], {f[1], pos}}).second) {
      *error = "order line " + std::to_string(line_no) + ": duplicate position " + f[2] +
               " for (" + f[0] + ", " + f[1] + ")";
      return false;
    }
    if (f[0] != replicate || f[1] != block) continue;
    const auto it = by_id.find(f[3]);
    if (it == by_id.end()) {
      *error = "order line " + std::to_string(line_no) + ": config_id " + f[3] + " is not in the plan";
      return false;
    }
    if (it->second->process_block != block) {
      *error = "order line " + std::to_string(line_no) + ": config_id " + f[3] + " belongs to block " +
               it->second->process_block + ", not " + block;
      return false;
    }
    slice[pos] = f[3];
  }
  if (slice.empty()) {
    *error = "order has no entries for replicate " + replicate + ", block " + block;
    return false;
  }
  // Positions exactly 0..n-1.
  long expect = 0;
  for (const auto& p : slice) {
    if (p.first != expect) {
      *error = "order positions for (" + replicate + ", " + block + ") are not contiguous: expected " +
               std::to_string(expect) + ", found " + std::to_string(p.first);
      return false;
    }
    ++expect;
  }
  // Multiset equality with the block's expected calls.
  std::map<std::string, int> want, got;
  for (const ConfigRow& r : all) {
    if (r.process_block == block) want[r.config_id] = calls_per_replicate(r);
  }
  for (const auto& p : slice) ++got[p.second];
  for (const auto& w : want) {
    const int g = got.count(w.first) ? got[w.first] : 0;
    if (g != w.second) {
      *error = "order slice (" + replicate + ", " + block + "): " + w.first + " appears " +
               std::to_string(g) + " times, expected " + std::to_string(w.second);
      return false;
    }
  }
  // Build rows (plan-file order) and calls (position order).
  std::map<std::string, std::size_t> row_index;
  for (const ConfigRow& r : all) {
    if (r.process_block == block) {
      row_index[r.config_id] = plan->rows.size();
      plan->rows.push_back(r);
    }
  }
  std::map<std::string, std::uint32_t> occurrence;
  for (const auto& p : slice) {
    const std::uint32_t k = occurrence[p.second]++;
    plan->calls.push_back(PlannedCall{row_index[p.second], k, static_cast<std::int64_t>(p.first)});
  }
  return true;
}

}  // namespace cpulp::bench
