// include/cpulp/partition.hpp — Region / PartitionPlan (02 C2).
// Declaration: A (WP-0). Implementation: B (WP-B2, src/core/partition.cpp). Changes need a CCR.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "cpulp/matrix.hpp"

namespace cpulp {

inline constexpr std::size_t kMaxParticipants = 64;

enum class PartitionKind : std::uint8_t {
  kNone,   // Direct 1T: requested_p must be 1; single region = whole output
  kM,      // split along output rows; each region covers all N
  kN       // split along output columns; each region covers all M
};

// half-open: [m_begin, m_end) x [n_begin, n_end); K is always the full [0, K)
struct Region {
  std::size_t m_begin = 0, m_end = 0;
  std::size_t n_begin = 0, n_end = 0;
};

struct PartitionPlan {
  Shape shape;
  PartitionKind kind = PartitionKind::kNone;
  std::size_t requested_p = 0;   // participants requested (incl. caller)
  std::size_t active_p = 0;      // kNone:1, kM:min(P,M), kN:min(P,N)
  std::array<Region, kMaxParticipants> regions{};  // [0, active_p) valid; region 0 = caller
};

Status make_plan(const Shape& shape, PartitionKind kind,
                 std::size_t requested_p, PartitionPlan* out) noexcept;

// Full coverage, no overlap, no empty region, indices inside shape, correct active_p.
Status validate_plan(const PartitionPlan& plan) noexcept;

}  // namespace cpulp
