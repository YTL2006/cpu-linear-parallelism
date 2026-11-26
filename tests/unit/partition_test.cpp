// tests/unit/partition_test.cpp — E0-U-PLAN-01 .. E0-U-PLAN-07 (7 cases) (05). Owner: B (WP-B2).
// Case IDs must stay in sync with tests/e0_registry.tsv. Contract: E0_TESTS §3.1, API C2.
#include "cpulp/partition.hpp"

#include <cstddef>
#include <string>
#include <vector>

#include "test_harness.hpp"

using namespace cpulp;

namespace {

bool same_region(const Region& g, std::size_t mb, std::size_t me, std::size_t nb, std::size_t ne) {
  return g.m_begin == mb && g.m_end == me && g.n_begin == nb && g.n_end == ne;
}

std::size_t min_size(std::size_t a, std::size_t b) { return a < b ? a : b; }

const char* kind_name(PartitionKind kind) {
  switch (kind) {
    case PartitionKind::kNone:
      return "kNone";
    case PartitionKind::kM:
      return "kM";
    case PartitionKind::kN:
      return "kN";
  }
  return "?";
}

// Independent of the planner: paints every region onto an M x N grid and checks that each
// output element is painted exactly once, every region is non-empty and inside the shape,
// and active_p follows the rule. Returns "" when the plan is good, else the first problem.
std::string coverage_problem(const PartitionPlan& plan, std::size_t requested_p) {
  const Shape& s = plan.shape;
  const std::size_t length = plan.kind == PartitionKind::kN ? s.n : s.m;
  const std::size_t want_active =
      plan.kind == PartitionKind::kNone ? 1 : min_size(requested_p, length);
  if (plan.requested_p != requested_p) return "requested_p not preserved";
  if (plan.active_p != want_active) return "active_p does not follow the rule";

  std::vector<int> painted(s.m * s.n, 0);
  for (std::size_t r = 0; r < plan.active_p; ++r) {
    const Region& g = plan.regions[r];
    if (g.m_begin >= g.m_end || g.n_begin >= g.n_end) return "empty region";
    if (g.m_end > s.m || g.n_end > s.n) return "region out of bounds";
    for (std::size_t i = g.m_begin; i < g.m_end; ++i)
      for (std::size_t j = g.n_begin; j < g.n_end; ++j) ++painted[i * s.n + j];
  }
  for (int count : painted) {
    if (count != 1) return count == 0 ? "element not covered" : "element covered twice";
  }
  return "";
}

// Region lengths along the split dimension must be q + (i < r ? 1 : 0), in index order.
bool sizes_follow_rule(const PartitionPlan& plan) {
  const std::size_t length = plan.kind == PartitionKind::kN ? plan.shape.n : plan.shape.m;
  const std::size_t a = plan.active_p;
  const std::size_t q = length / a, rem = length % a;
  for (std::size_t i = 0; i < a; ++i) {
    const Region& g = plan.regions[i];
    const std::size_t got =
        plan.kind == PartitionKind::kN ? g.n_end - g.n_begin : g.m_end - g.m_begin;
    if (got != q + (i < rem ? 1 : 0)) return false;
  }
  return true;
}

PartitionPlan valid_plan(Shape shape, PartitionKind kind, std::size_t p) {
  PartitionPlan plan;
  CPULP_CHECK_OK(make_plan(shape, kind, p, &plan));
  return plan;
}

}  // namespace

// Exhaustive: M, N in [1,17], K in {1,3}, P in [1,9], kind in {kM, kN}
CPULP_CASE("E0-U-PLAN-01") {
  std::size_t combos = 0, bad = 0;
  for (PartitionKind kind : {PartitionKind::kM, PartitionKind::kN}) {
    for (std::size_t m = 1; m <= 17; ++m) {
      for (std::size_t n = 1; n <= 17; ++n) {
        for (std::size_t k : {std::size_t{1}, std::size_t{3}}) {
          for (std::size_t p = 1; p <= 9; ++p) {
            ++combos;
            const Shape shape{m, k, n};
            PartitionPlan plan;
            const Status st = make_plan(shape, kind, p, &plan);
            std::string problem;
            if (!st.ok()) {
              problem = std::string("make_plan failed: ") + to_string(st.code);
            } else if (plan.shape.m != m || plan.shape.k != k || plan.shape.n != n ||
                       plan.kind != kind) {
              problem = "shape or kind not preserved";
            } else if (!(problem = coverage_problem(plan, p)).empty()) {
              // problem already set
            } else if (!sizes_follow_rule(plan)) {
              problem = "region sizes do not follow q + (i < r)";
            } else if (!validate_plan(plan).ok()) {
              problem = "validate_plan rejected a make_plan result";
            }
            if (!problem.empty() && bad++ == 0) {  // report only the first failure
              cpulp::test::note(std::string("first failure: ") + kind_name(kind) +
                                " M=" + std::to_string(m) + " N=" + std::to_string(n) + " K=" +
                                std::to_string(k) + " P=" + std::to_string(p) + ": " + problem);
            }
          }
        }
      }
    }
  }
  CPULP_CHECK(combos == 2 * 17 * 17 * 2 * 9);
  CPULP_CHECK(bad == 0);
}

// Remainder distribution: M = 10, P = 4 -> 3, 3, 2, 2 (first r get one extra), increasing index
CPULP_CASE("E0-U-PLAN-02") {
  const PartitionPlan pm = valid_plan(Shape{10, 3, 6}, PartitionKind::kM, 4);
  CPULP_CHECK(pm.active_p == 4);
  CPULP_CHECK(same_region(pm.regions[0], 0, 3, 0, 6));
  CPULP_CHECK(same_region(pm.regions[1], 3, 6, 0, 6));
  CPULP_CHECK(same_region(pm.regions[2], 6, 8, 0, 6));
  CPULP_CHECK(same_region(pm.regions[3], 8, 10, 0, 6));

  const PartitionPlan pn = valid_plan(Shape{6, 3, 10}, PartitionKind::kN, 4);
  CPULP_CHECK(pn.active_p == 4);
  CPULP_CHECK(same_region(pn.regions[0], 0, 6, 0, 3));
  CPULP_CHECK(same_region(pn.regions[1], 0, 6, 3, 6));
  CPULP_CHECK(same_region(pn.regions[2], 0, 6, 6, 8));
  CPULP_CHECK(same_region(pn.regions[3], 0, 6, 8, 10));

  // N = 7, P = 3 -> 3, 2, 2
  const PartitionPlan p7 = valid_plan(Shape{5, 1, 7}, PartitionKind::kN, 3);
  CPULP_CHECK(same_region(p7.regions[0], 0, 5, 0, 3));
  CPULP_CHECK(same_region(p7.regions[1], 0, 5, 3, 5));
  CPULP_CHECK(same_region(p7.regions[2], 0, 5, 5, 7));

  // Unused slots stay zero.
  CPULP_CHECK(same_region(pm.regions[4], 0, 0, 0, 0));
  CPULP_CHECK(same_region(pm.regions[kMaxParticipants - 1], 0, 0, 0, 0));
}

// requested_p > L: active_p = L, requested_p preserved
CPULP_CASE("E0-U-PLAN-03") {
  const PartitionPlan p = valid_plan(Shape{4, 2, 3}, PartitionKind::kN, 8);
  CPULP_CHECK(p.requested_p == 8);
  CPULP_CHECK(p.active_p == 3);
  CPULP_CHECK(same_region(p.regions[0], 0, 4, 0, 1));
  CPULP_CHECK(same_region(p.regions[1], 0, 4, 1, 2));
  CPULP_CHECK(same_region(p.regions[2], 0, 4, 2, 3));
  CPULP_CHECK_OK(validate_plan(p));

  const PartitionPlan pm = valid_plan(Shape{2, 5, 9}, PartitionKind::kM, kMaxParticipants);
  CPULP_CHECK(pm.requested_p == kMaxParticipants && pm.active_p == 2);
  CPULP_CHECK(same_region(pm.regions[0], 0, 1, 0, 9));
  CPULP_CHECK(same_region(pm.regions[1], 1, 2, 0, 9));
  CPULP_CHECK_OK(validate_plan(pm));
}

// M = 1 with kM: active_p = 1, the single region is the whole output (degenerate control)
CPULP_CASE("E0-U-PLAN-04") {
  for (std::size_t p : {std::size_t{1}, std::size_t{2}, std::size_t{4}, std::size_t{8}}) {
    const PartitionPlan plan = valid_plan(Shape{1, 2048, 2048}, PartitionKind::kM, p);
    CPULP_CHECK(plan.requested_p == p);
    CPULP_CHECK(plan.active_p == 1);
    CPULP_CHECK(same_region(plan.regions[0], 0, 1, 0, 2048));
    CPULP_CHECK_OK(validate_plan(plan));
  }
  // kNone (Direct 1T): one region covering everything.
  const PartitionPlan direct = valid_plan(Shape{8, 2048, 8192}, PartitionKind::kNone, 1);
  CPULP_CHECK(direct.active_p == 1 && direct.requested_p == 1);
  CPULP_CHECK(same_region(direct.regions[0], 0, 8, 0, 8192));
  CPULP_CHECK_OK(validate_plan(direct));
}

// kNone with P != 1, P = 0, P > kMaxParticipants -> kInvalidArgument (*out untouched)
CPULP_CASE("E0-U-PLAN-05") {
  const Shape s{8, 4, 16};
  PartitionPlan out = valid_plan(Shape{3, 3, 3}, PartitionKind::kM, 3);  // sentinel content
  const PartitionPlan before = out;

  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kNone, 2, &out), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kNone, 0, &out), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kM, 0, &out), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kN, 0, &out), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kM, kMaxParticipants + 1, &out),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kN, 1000, &out), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, static_cast<PartitionKind>(7), 2, &out),
                    ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(make_plan(s, PartitionKind::kM, 2, nullptr), ErrorCode::kInvalidArgument);
  // Any dimension 0 -> kInvalidShape (API C2)
  CPULP_EXPECT_CODE(make_plan(Shape{0, 4, 16}, PartitionKind::kM, 2, &out),
                    ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(make_plan(Shape{8, 0, 16}, PartitionKind::kM, 2, &out),
                    ErrorCode::kInvalidShape);
  CPULP_EXPECT_CODE(make_plan(Shape{8, 4, 0}, PartitionKind::kN, 2, &out),
                    ErrorCode::kInvalidShape);

  CPULP_CHECK(out.active_p == before.active_p && out.requested_p == before.requested_p &&
              out.shape.m == 3 && same_region(out.regions[0], 0, 1, 0, 3));

  // Boundaries that are allowed.
  CPULP_CHECK_OK(make_plan(Shape{128, 4, 16}, PartitionKind::kM, kMaxParticipants, &out));
  CPULP_CHECK(out.active_p == kMaxParticipants);
  CPULP_CHECK_OK(make_plan(s, PartitionKind::kN, 1, &out));
  CPULP_CHECK(out.active_p == 1 && same_region(out.regions[0], 0, 8, 0, 16));
}

// validate_plan rejects hand-corrupted plans (overlap, gap, empty, out of bounds, wrong active_p)
CPULP_CASE("E0-U-PLAN-06") {
  // Baseline kM: M=10 -> rows [0,3) [3,6) [6,8) [8,10), all N = 6.
  const PartitionPlan base = valid_plan(Shape{10, 3, 6}, PartitionKind::kM, 4);
  CPULP_CHECK_OK(validate_plan(base));

  struct Corruption {
    const char* what;
    void (*apply)(PartitionPlan&);
  };
  const Corruption corruptions[] = {
      {"overlap", [](PartitionPlan& p) { p.regions[1].m_begin = 2; }},
      {"gap", [](PartitionPlan& p) { p.regions[1].m_begin = 4; }},
      {"empty region",
       [](PartitionPlan& p) {
         p.regions[2].m_end = 6;
         p.regions[3].m_begin = 6;
       }},
      {"reversed region", [](PartitionPlan& p) { p.regions[2].m_end = 5; }},
      {"out of bounds (split dim)", [](PartitionPlan& p) { p.regions[3].m_end = 11; }},
      {"incomplete coverage", [](PartitionPlan& p) { p.regions[3].m_end = 9; }},
      {"other dim not full", [](PartitionPlan& p) { p.regions[0].n_end = 5; }},
      {"out of bounds (other dim)", [](PartitionPlan& p) { p.regions[0].n_end = 7; }},
      {"other dim offset", [](PartitionPlan& p) { p.regions[1].n_begin = 1; }},
      {"active_p too small", [](PartitionPlan& p) { p.active_p = 3; }},
      {"active_p too large", [](PartitionPlan& p) { p.active_p = 5; }},
      {"active_p zero", [](PartitionPlan& p) { p.active_p = 0; }},
      {"requested_p zero", [](PartitionPlan& p) { p.requested_p = 0; }},
      {"requested_p too large", [](PartitionPlan& p) { p.requested_p = kMaxParticipants + 1; }},
      {"unknown kind", [](PartitionPlan& p) { p.kind = static_cast<PartitionKind>(9); }},
      {"kNone with P = 4", [](PartitionPlan& p) { p.kind = PartitionKind::kNone; }},
      {"zero dimension", [](PartitionPlan& p) { p.shape.k = 0; }},
      {"regions swapped",
       [](PartitionPlan& p) {
         const Region t = p.regions[0];
         p.regions[0] = p.regions[1];
         p.regions[1] = t;
       }},
  };
  for (const Corruption& c : corruptions) {
    PartitionPlan bad = base;
    c.apply(bad);
    const Status st = validate_plan(bad);
    if (st.code != ErrorCode::kInvalidPlan) {
      cpulp::test::note(std::string("not rejected as kInvalidPlan: ") + c.what);
    }
    CPULP_EXPECT_CODE(st, ErrorCode::kInvalidPlan);
  }

  // Same idea along N.
  const PartitionPlan base_n = valid_plan(Shape{4, 3, 9}, PartitionKind::kN, 2);  // [0,5) [5,9)
  CPULP_CHECK_OK(validate_plan(base_n));
  PartitionPlan bad_n = base_n;
  bad_n.regions[1].n_begin = 4;  // overlap
  CPULP_EXPECT_CODE(validate_plan(bad_n), ErrorCode::kInvalidPlan);
  bad_n = base_n;
  bad_n.regions[1].m_end = 3;  // other dim (M) not full
  CPULP_EXPECT_CODE(validate_plan(bad_n), ErrorCode::kInvalidPlan);

  // kNone must be a single full region.
  PartitionPlan direct = valid_plan(Shape{4, 3, 9}, PartitionKind::kNone, 1);
  CPULP_CHECK_OK(validate_plan(direct));
  direct.regions[0].n_end = 8;
  CPULP_EXPECT_CODE(validate_plan(direct), ErrorCode::kInvalidPlan);
}

// Main-matrix shapes: M in {1,8,128}, N in {2048,8192}, P in {2,4,8} divide evenly
CPULP_CASE("E0-U-PLAN-07") {
  std::size_t plans = 0, bad = 0;
  for (std::size_t m : {std::size_t{1}, std::size_t{8}, std::size_t{128}}) {
    for (std::size_t n : {std::size_t{2048}, std::size_t{8192}}) {
      for (std::size_t p : {std::size_t{2}, std::size_t{4}, std::size_t{8}}) {
        for (PartitionKind kind : {PartitionKind::kM, PartitionKind::kN}) {
          if (kind == PartitionKind::kM && m == 1) continue;  // not in the main matrix
          ++plans;
          PartitionPlan plan;
          bool good = make_plan(Shape{m, 2048, n}, kind, p, &plan).ok() &&
                      validate_plan(plan).ok() && plan.active_p == p;
          const std::size_t length = kind == PartitionKind::kM ? m : n;
          good = good && length % p == 0;
          for (std::size_t i = 0; good && i < plan.active_p; ++i) {
            const Region& g = plan.regions[i];
            const std::size_t got =
                kind == PartitionKind::kM ? g.m_end - g.m_begin : g.n_end - g.n_begin;
            good = got == length / p;
          }
          if (!good && bad++ == 0) {
            cpulp::test::note(std::string("uneven or invalid: ") + kind_name(kind) +
                              " M=" + std::to_string(m) + " N=" + std::to_string(n) +
                              " P=" + std::to_string(p));
          }
        }
      }
    }
  }
  CPULP_CHECK(plans == 2 * 2 * 3 * 2 + 1 * 2 * 3 * 1);  // kM skipped for M = 1
  CPULP_CHECK(bad == 0);
}
