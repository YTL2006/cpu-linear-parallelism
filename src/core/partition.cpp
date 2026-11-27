// src/core/partition.cpp — WP-B2 (owner B). make_plan / validate_plan (02 C2, D-04, D-05).
//
// Split rule (02 C2): the split dimension has length L (kM: M, kN: N); a = active_p =
// min(requested_p, L); q = L / a; r = L % a. Participant i gets the contiguous run of length
// q + (i < r ? 1 : 0), in increasing i, starting where participant i-1 ended. The other
// dimension is covered in full. K is never split. Region 0 belongs to the caller.
//
// Behaviour the contract leaves open (recorded in REVIEW.md):
//  * make_plan check order: out == nullptr -> kInvalidArgument; any dimension 0 ->
//    kInvalidShape; unknown kind, requested_p outside [1, kMaxParticipants], or kNone with
//    requested_p != 1 -> kInvalidArgument. *out is written only on success, and regions
//    at index >= active_p are left zero.
//  * validate_plan returns kInvalidPlan for every defect, including a zero dimension, an
//    unknown kind or an out-of-range requested_p. It requires regions [0, active_p) to tile
//    the split dimension in increasing index order (region i starts where region i-1 ends),
//    which is the order the split rule produces. Region sizes are not required to match
//    the q / r rule exactly; entries at index >= active_p are ignored.
#include "cpulp/partition.hpp"

namespace cpulp {

namespace {

constexpr Status ok_status() noexcept { return Status{}; }
constexpr Status make_error(ErrorCode code, const char* site) noexcept {
  return Status{code, 0, site};
}

bool known_kind(PartitionKind kind) noexcept {
  return kind == PartitionKind::kNone || kind == PartitionKind::kM || kind == PartitionKind::kN;
}

// Length of the dimension that `kind` splits. kNone splits nothing (one region), so
// it reports M purely as a placeholder; callers handle kNone before using this.
std::size_t split_length(const Shape& shape, PartitionKind kind) noexcept {
  return kind == PartitionKind::kN ? shape.n : shape.m;
}

std::size_t expected_active_p(const Shape& shape, PartitionKind kind,
                              std::size_t requested_p) noexcept {
  if (kind == PartitionKind::kNone) return 1;
  const std::size_t length = split_length(shape, kind);
  return requested_p < length ? requested_p : length;
}

}  // namespace

Status make_plan(const Shape& shape, PartitionKind kind, std::size_t requested_p,
                 PartitionPlan* out) noexcept {
  constexpr const char* kSite = "partition.make_plan";
  if (out == nullptr) return make_error(ErrorCode::kInvalidArgument, kSite);
  if (shape.m == 0 || shape.k == 0 || shape.n == 0) {
    return make_error(ErrorCode::kInvalidShape, kSite);
  }
  if (!known_kind(kind) || requested_p < 1 || requested_p > kMaxParticipants) {
    return make_error(ErrorCode::kInvalidArgument, kSite);
  }
  if (kind == PartitionKind::kNone && requested_p != 1) {
    return make_error(ErrorCode::kInvalidArgument, kSite);
  }

  PartitionPlan plan{};  // every region starts as {0,0,0,0}
  plan.shape = shape;
  plan.kind = kind;
  plan.requested_p = requested_p;
  plan.active_p = expected_active_p(shape, kind, requested_p);

  if (kind == PartitionKind::kNone) {
    plan.regions[0] = Region{0, shape.m, 0, shape.n};
  } else {
    const std::size_t length = split_length(shape, kind);
    const std::size_t a = plan.active_p;  // 1 <= a <= length, so q >= 1
    const std::size_t q = length / a;
    const std::size_t r = length % a;
    std::size_t begin = 0;
    for (std::size_t i = 0; i < a; ++i) {
      const std::size_t end = begin + q + (i < r ? 1 : 0);
      plan.regions[i] = (kind == PartitionKind::kM) ? Region{begin, end, 0, shape.n}
                                                    : Region{0, shape.m, begin, end};
      begin = end;
    }
  }

  *out = plan;
  return ok_status();
}

Status validate_plan(const PartitionPlan& plan) noexcept {
  constexpr const char* kSite = "partition.validate_plan";
  const Status invalid = make_error(ErrorCode::kInvalidPlan, kSite);
  const Shape& s = plan.shape;

  if (s.m == 0 || s.k == 0 || s.n == 0) return invalid;
  if (!known_kind(plan.kind)) return invalid;
  if (plan.requested_p < 1 || plan.requested_p > kMaxParticipants) return invalid;
  if (plan.kind == PartitionKind::kNone && plan.requested_p != 1) return invalid;
  if (plan.active_p != expected_active_p(s, plan.kind, plan.requested_p)) return invalid;

  // Walk the regions along the split dimension. Each must start exactly where the previous
  // one ended (no gap, no overlap), be non-empty, and cover the other dimension in full.
  // Starting at 0 and finishing at the full length means every element is covered once.
  const bool split_m = plan.kind != PartitionKind::kN;  // kNone: one region over all M
  const std::size_t length = split_m ? s.m : s.n;
  std::size_t cursor = 0;
  for (std::size_t i = 0; i < plan.active_p; ++i) {
    const Region& g = plan.regions[i];
    const std::size_t begin = split_m ? g.m_begin : g.n_begin;
    const std::size_t end = split_m ? g.m_end : g.n_end;
    const std::size_t other_begin = split_m ? g.n_begin : g.m_begin;
    const std::size_t other_end = split_m ? g.n_end : g.m_end;
    const std::size_t other_length = split_m ? s.n : s.m;

    if (begin != cursor) return invalid;  // gap or overlap
    if (end <= begin) return invalid;     // empty (or reversed) region
    if (end > length) return invalid;     // out of bounds
    if (other_begin != 0 || other_end != other_length) return invalid;  // other dim not full
    cursor = end;
  }
  if (cursor != length) return invalid;  // the last region stops short: incomplete coverage
  return ok_status();
}

}  // namespace cpulp
