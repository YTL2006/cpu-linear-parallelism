// tests/unit/kernel_fp32_test.cpp — E0-U-F32-01 .. E0-U-F32-08 (8 cases) (05). Owner: B (WP-B3).
// Case IDs must stay in sync with tests/e0_registry.tsv. Contract: E0_TESTS §3, 03 §2.
//
// Oracle: fp64_gemm_reference (A, WP-A4) gives r and a; the gate is check_fp32_result
// (B, WP-B4): gamma_{2K} bound for every K, plus the fixed tolerance when K <= 64 (D-09).
// The kernel accumulates, so every test sets y explicitly before calling it.
#include "cpulp/kernel_fp32.hpp"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "deterministic_rng.hpp"
#include "fp32_tolerance.hpp"
#include "fp64_gemm.hpp"
#include "guarded_matrix.hpp"
#include "test_harness.hpp"

using namespace cpulp;
using cpulp::reference::check_fp32_result;
using cpulp::reference::check_fp32_result_from_start;
using cpulp::reference::fp64_gemm_reference;
using cpulp::reference::ToleranceReport;
using cpulp::test::DeterministicRng;
using cpulp::test::GuardedMatrix;

namespace {

struct Dims {
  std::size_t m, k, n;
};
// E0_TESTS F32-01: PL v0.3 small shapes plus the K = 1 case.
const Dims kSmallShapes[] = {{1, 13, 17}, {7, 13, 11}, {5, 9, 19}, {3, 1, 5}};

std::string dims_name(const Dims& d) {
  return "(" + std::to_string(d.m) + "," + std::to_string(d.k) + "," + std::to_string(d.n) + ")";
}

// Exact reference r and absolute sum a for x * w, dense with ldr = n.
struct Reference {
  std::vector<double> r, a;
};
Reference reference_of(const ConstF32View& x, const ConstF32View& w) {
  Reference ref;
  ref.r.assign(x.rows * w.cols, 0.0);
  ref.a.assign(x.rows * w.cols, 0.0);
  CPULP_CHECK_OK(fp64_gemm_reference(x, w, ref.r.data(), ref.a.data(), w.cols));
  return ref;
}

Region full_region(std::size_t m, std::size_t n) { return Region{0, m, 0, n}; }

// Runs the kernel over the whole output (y starts at 0) and applies the 03 §2.2 gate.
// ld_pad adds padding to x, w and y (0 = dense). Returns false and notes on failure.
bool full_output_passes(const Dims& d, std::size_t ld_pad, std::uint64_t seed) {
  DeterministicRng rng(seed);
  GuardedMatrix<float> x(d.m, d.k, d.k + ld_pad, -1234.5f);
  GuardedMatrix<float> w(d.k, d.n, d.n + 2 * ld_pad, -1234.5f);
  GuardedMatrix<float> y(d.m, d.n, d.n + ld_pad, -1234.5f);  // logical elements start at 0
  rng.fill(x.view());
  rng.fill(w.view());
  const Reference ref = reference_of(x.cview(), w.cview());

  fp32_region_accumulate(x.cview(), w.cview(), y.view(), full_region(d.m, d.n));

  ToleranceReport rep;
  const bool small = d.k <= 64;
  const Status st = check_fp32_result(y.cview(), ref.r.data(), ref.a.data(), d.n, d.k, small, &rep);
  const bool intact = x.intact() && w.intact() && y.intact();
  if (!st.ok() || !intact) {
    cpulp::test::note("shape " + dims_name(d) + " pad " + std::to_string(ld_pad) +
                      ": gamma_violations=" + std::to_string(rep.gamma_violations) +
                      " fixed_violations=" + std::to_string(rep.fixed_violations) +
                      " intact=" + (intact ? "yes" : "NO"));
  }
  return st.ok() && rep.checked == d.m * d.n && intact;
}

bool bitwise_equal(const float* a, const float* b) { return std::memcmp(a, b, sizeof(float)) == 0; }

}  // namespace

// Small shapes, whole region, dense: fixed tolerance AND gamma bound (all K <= 64).
CPULP_CASE("E0-U-F32-01") {
  for (const Dims& d : kSmallShapes) CPULP_CHECK(full_output_passes(d, 0, 101 + d.m * d.k * d.n));

  // Hand-checked case (B_SPEC §6.4): every product and partial sum is exact in float.
  const float x[6] = {1.0f, 2.0f, 3.0f, -1.0f, 0.5f, 4.0f};
  const float w[6] = {0.5f, -1.0f, 2.0f, 0.0f, -3.0f, 1.0f};
  float y[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  fp32_region_accumulate(ConstF32View{x, 2, 3, 3}, ConstF32View{w, 3, 2, 2}, F32View{y, 2, 2, 2},
                         full_region(2, 2));
  CPULP_CHECK(y[0] == -4.5f && y[1] == 2.0f && y[2] == -11.5f && y[3] == 5.0f);
}

// Same shapes with padded ld on x, w and y (GuardedMatrix): canaries and padding unchanged.
CPULP_CASE("E0-U-F32-02") {
  for (const Dims& d : kSmallShapes) {
    CPULP_CHECK(full_output_passes(d, 3, 202 + d.m * d.k * d.n));
    CPULP_CHECK(full_output_passes(d, 1, 303 + d.m * d.k * d.n));
  }
}

// One sub-region at a time (M segment, N segment, tail, interior): correct inside, and every
// logical element outside the region keeps its original bits.
CPULP_CASE("E0-U-F32-03") {
  const Dims d{7, 13, 11};
  DeterministicRng rng(303);
  GuardedMatrix<float> x(d.m, d.k, d.k + 2, -1234.5f);
  GuardedMatrix<float> w(d.k, d.n, d.n + 3, -1234.5f);
  rng.fill(x.view());
  rng.fill(w.view());
  const Reference ref = reference_of(x.cview(), w.cview());

  const Region regions[] = {
      {2, 5, 0, 11},  // M segment: some rows, all columns
      {0, 7, 3, 8},   // N segment: all rows, some columns
      {6, 7, 9, 11},  // tail: last row, last two columns
      {1, 4, 2, 6},   // interior block
      {3, 4, 5, 6},   // a single element
  };
  const float kOutside = -7.25f;
  for (const Region& g : regions) {
    GuardedMatrix<float> y(d.m, d.n, d.n + 4, -1234.5f);
    for (std::size_t i = 0; i < d.m; ++i)
      for (std::size_t j = 0; j < d.n; ++j) {
        const bool inside = i >= g.m_begin && i < g.m_end && j >= g.n_begin && j < g.n_end;
        y.at(i, j) = inside ? 0.0f : kOutside;
      }

    fp32_region_accumulate(x.cview(), w.cview(), y.view(), g);

    bool outside_kept = true;
    for (std::size_t i = 0; i < d.m; ++i)
      for (std::size_t j = 0; j < d.n; ++j) {
        const bool inside = i >= g.m_begin && i < g.m_end && j >= g.n_begin && j < g.n_end;
        if (!inside) outside_kept = outside_kept && bitwise_equal(&y.at(i, j), &kOutside);
      }
    CPULP_CHECK(outside_kept);
    CPULP_CHECK(y.intact());

    // Inside: the region's block of y (a test-only window using y's real ld) vs r, a.
    const ConstF32View block{&y.at(g.m_begin, g.n_begin), g.m_end - g.m_begin, g.n_end - g.n_begin,
                             d.n + 4};
    const std::size_t off = g.m_begin * d.n + g.n_begin;
    ToleranceReport rep;
    CPULP_CHECK_OK(
        check_fp32_result(block, ref.r.data() + off, ref.a.data() + off, d.n, d.k, true, &rep));
  }
  CPULP_CHECK(x.intact() && w.intact());
}

// Accumulate semantics from a non-zero start (03 §2.2.1): oracle double(y0) + r, bound
// gamma_{2K+2}(|y0| + a) + 1e-5, no fixed tolerance. y0 is copied BEFORE the kernel runs.
CPULP_CASE("E0-U-F32-04") {
  // Required fixture: K = 1, y0 = 2^20, x = 0.1f, w = 0.2f. The product (~0.02) is below half
  // an ulp of 2^20 (0.0625), so the correct no-FMA kernel leaves y = 2^20 exactly.
  {
    const float x = 0.1f, w = 0.2f;
    float y = 1048576.0f;
    const float y0 = y;
    fp32_region_accumulate(ConstF32View{&x, 1, 1, 1}, ConstF32View{&w, 1, 1, 1},
                           F32View{&y, 1, 1, 1}, full_region(1, 1));
    CPULP_CHECK(y == 1048576.0f);
    double r = 0.0, a = 0.0;
    CPULP_CHECK_OK(
        fp64_gemm_reference(ConstF32View{&x, 1, 1, 1}, ConstF32View{&w, 1, 1, 1}, &r, &a, 1));
    ToleranceReport rep;
    CPULP_CHECK_OK(check_fp32_result_from_start(ConstF32View{&y, 1, 1, 1},
                                                ConstF32View{&y0, 1, 1, 1}, &r, &a, 1, 1, &rep));
  }
  // Random non-zero start on a padded small shape.
  for (const Dims& d : kSmallShapes) {
    DeterministicRng rng(404 + d.m * d.k * d.n);
    GuardedMatrix<float> x(d.m, d.k, d.k + 1, -1234.5f);
    GuardedMatrix<float> w(d.k, d.n, d.n + 2, -1234.5f);
    GuardedMatrix<float> y(d.m, d.n, d.n + 3, -1234.5f);
    rng.fill(x.view());
    rng.fill(w.view());
    rng.fill(y.view());
    for (std::size_t i = 0; i < d.m; ++i)  // larger start values than the products
      for (std::size_t j = 0; j < d.n; ++j) y.at(i, j) *= 64.0f;
    std::vector<float> y0(d.m * d.n);
    for (std::size_t i = 0; i < d.m; ++i)
      for (std::size_t j = 0; j < d.n; ++j) y0[i * d.n + j] = y.at(i, j);
    const Reference ref = reference_of(x.cview(), w.cview());

    fp32_region_accumulate(x.cview(), w.cview(), y.view(), full_region(d.m, d.n));

    ToleranceReport rep;
    CPULP_CHECK_OK(check_fp32_result_from_start(y.cview(), ConstF32View{y0.data(), d.m, d.n, d.n},
                                                ref.r.data(), ref.a.data(), d.n, d.k, &rep));
    CPULP_CHECK(y.intact());
  }
}

// Large K: M = 2, N = 3, K = 8192 (gamma bound only).
CPULP_CASE("E0-U-F32-05") {
  const Dims d{2, 8192, 3};
  DeterministicRng rng(505);
  GuardedMatrix<float> x(d.m, d.k, d.k, -1234.5f);
  GuardedMatrix<float> w(d.k, d.n, d.n + 1, -1234.5f);
  GuardedMatrix<float> y(d.m, d.n, d.n, -1234.5f);
  rng.fill(x.view());
  rng.fill(w.view());
  const Reference ref = reference_of(x.cview(), w.cview());
  fp32_region_accumulate(x.cview(), w.cview(), y.view(), full_region(d.m, d.n));
  ToleranceReport rep;
  CPULP_CHECK_OK(check_fp32_result(y.cview(), ref.r.data(), ref.a.data(), d.n, d.k, false, &rep));
  CPULP_CHECK(rep.checked == 6 && rep.gamma_violations == 0);
  CPULP_CHECK(x.intact() && w.intact() && y.intact());
}

// Heavy cancellation: alternating +-1e4 products leave a tiny sum next to a large a. Only the
// gamma bound applies (03 §2.2: no fixed tolerance for adversarial fixtures).
CPULP_CASE("E0-U-F32-06") {
  const Dims d{4, 256, 6};
  DeterministicRng rng(606);
  GuardedMatrix<float> x(d.m, d.k, d.k, -1234.5f);
  GuardedMatrix<float> w(d.k, d.n, d.n, -1234.5f);
  GuardedMatrix<float> y(d.m, d.n, d.n, -1234.5f);
  for (std::size_t i = 0; i < d.m; ++i)
    for (std::size_t p = 0; p < d.k; ++p)
      x.at(i, p) = (p % 2 == 0 ? 1.0e4f : -1.0e4f) * (1.0f + 0.01f * static_cast<float>(i));
  for (std::size_t p = 0; p < d.k; ++p)
    for (std::size_t j = 0; j < d.n; ++j)
      w.at(p, j) = 1.0f + 0.001f * static_cast<float>(j) + 1.0e-4f * rng.next_unit();
  const Reference ref = reference_of(x.cview(), w.cview());

  // The fixture really cancels: |r| is far below a for every element.
  bool cancels = true;
  for (std::size_t e = 0; e < d.m * d.n; ++e)
    cancels = cancels && std::fabs(ref.r[e]) < 1e-2 * ref.a[e];
  CPULP_CHECK(cancels);

  fp32_region_accumulate(x.cview(), w.cview(), y.view(), full_region(d.m, d.n));
  ToleranceReport rep;
  CPULP_CHECK_OK(check_fp32_result(y.cview(), ref.r.data(), ref.a.data(), d.n, d.k, false, &rep));
  CPULP_CHECK(y.intact());
}

// Every output element is finite (normal inputs and large-but-safe magnitudes).
CPULP_CASE("E0-U-F32-07") {
  const Dims d{9, 64, 33};
  for (float scale : {1.0f, 1.0e15f}) {  // 1e15 * 1e15 * 64 = 6.4e31 < FLT_MAX
    DeterministicRng rng(707);
    GuardedMatrix<float> x(d.m, d.k, d.k + 1, std::nanf(""));
    GuardedMatrix<float> w(d.k, d.n, d.n + 1, std::nanf(""));
    GuardedMatrix<float> y(d.m, d.n, d.n + 1, std::nanf(""));  // NaN padding must stay out
    rng.fill(x.view());
    rng.fill(w.view());
    for (std::size_t i = 0; i < d.m; ++i)
      for (std::size_t p = 0; p < d.k; ++p) x.at(i, p) *= scale;
    for (std::size_t p = 0; p < d.k; ++p)
      for (std::size_t j = 0; j < d.n; ++j) w.at(p, j) *= scale;
    fp32_region_accumulate(x.cview(), w.cview(), y.view(), full_region(d.m, d.n));
    CPULP_CHECK_OK(validate_finite(y.cview()));  // logical elements only (WP-B1)
    CPULP_CHECK(y.intact());
  }
}

// Bitwise parity diagnostic (03 §2.3): whole region vs the regions of every kM / kN plan with
// P = 1..9. Each partitioned result must pass the gate; parity is recorded, and a mismatch is
// noted for investigation but does not fail the case.
CPULP_CASE("E0-U-F32-08") {
  const Dims shapes[] = {{7, 13, 11}, {13, 64, 37}, {1, 100, 64}};
  std::size_t compared = 0, mismatches = 0;
  for (const Dims& d : shapes) {
    DeterministicRng rng(808 + d.k);
    GuardedMatrix<float> x(d.m, d.k, d.k + 1, -1234.5f);
    GuardedMatrix<float> w(d.k, d.n, d.n + 1, -1234.5f);
    rng.fill(x.view());
    rng.fill(w.view());
    const Reference ref = reference_of(x.cview(), w.cview());

    GuardedMatrix<float> whole(d.m, d.n, d.n + 1, -1234.5f);
    fp32_region_accumulate(x.cview(), w.cview(), whole.view(), full_region(d.m, d.n));

    for (PartitionKind kind : {PartitionKind::kM, PartitionKind::kN}) {
      for (std::size_t p = 1; p <= 9; ++p) {
        PartitionPlan plan;
        CPULP_CHECK_OK(make_plan(Shape{d.m, d.k, d.n}, kind, p, &plan));
        GuardedMatrix<float> split(d.m, d.n, d.n + 1, -1234.5f);
        for (std::size_t r = 0; r < plan.active_p; ++r) {
          fp32_region_accumulate(x.cview(), w.cview(), split.view(), plan.regions[r]);
        }
        ToleranceReport rep;
        CPULP_CHECK_OK(check_fp32_result(split.cview(), ref.r.data(), ref.a.data(), d.n, d.k,
                                         d.k <= 64, &rep));
        CPULP_CHECK(split.intact());
        bool same = true;
        for (std::size_t i = 0; i < d.m; ++i)
          for (std::size_t j = 0; j < d.n; ++j)
            same = same && bitwise_equal(&split.at(i, j), &whole.at(i, j));
        ++compared;
        if (!same) {
          ++mismatches;
          cpulp::test::note("fp32_bitwise_parity=mismatch shape " + dims_name(d) + " kind " +
                            (kind == PartitionKind::kM ? "kM" : "kN") + " P=" + std::to_string(p));
        }
      }
    }
  }
  cpulp::test::note(std::string("fp32_bitwise_parity=") + (mismatches == 0 ? "match" : "mismatch") +
                    " (" + std::to_string(compared - mismatches) + "/" + std::to_string(compared) +
                    " partitioned runs bitwise equal to the whole-region run)");
  CPULP_CHECK(compared == 3 * 2 * 9);
}
