// tests/support/support_selftest.cpp — NOT an E0 case: self-test of the Starter test
// infrastructure (harness honesty, GuardedMatrix, RNG mapping, ProbeJob). Owner: A (WP-0).
// IDs do not start with "E0-", so no case-result record is written and e0_gate.py ignores them.
// FIXTURE-* cases are only run as subprocesses by the SUPPORT-* cases.
#include <unistd.h>

#include <cmath>
#include <string>
#include <chrono>
#include <thread>

#include "deterministic_rng.hpp"
#include "guarded_matrix.hpp"
#include "probe_job.hpp"
#include "test_harness.hpp"

#include <memory>

#include "bench/cleanup_guard.hpp"
#include "cpulp/matrix.hpp"

#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
#include "core/fault_bridge.hpp"
#endif

namespace {
int self_exit_code(const char* fixture) {
  char self[4096];
  const ssize_t n = ::readlink("/proc/self/exe", self, sizeof(self) - 1);   // path of this binary
  if (n <= 0) return -1;
  std::string out;
  return cpulp::test::run_command(
      cpulp::test::shell_quote(std::string(self, static_cast<std::size_t>(n))) + " --case " + fixture, &out);
}
}  // namespace

// ---- fixtures (expected to be NOT_RUN / FAIL / PASS when run directly) ----
CPULP_CASE("FIXTURE-REQUIRE-IMPLEMENTED") {
  CPULP_REQUIRE_IMPLEMENTED((cpulp::Status{cpulp::ErrorCode::kNotImplemented, 0, "fixture"}));
  CPULP_CHECK(true);
}
CPULP_CASE("FIXTURE-ZERO-CHECKS") {}
CPULP_CASE("FIXTURE-FAILED-CHECK") { CPULP_CHECK(1 == 2); }
CPULP_CASE("FIXTURE-VOID-STUB") {
  CPULP_CHECK(true);
  CPULP_STUB("FIXTURE support_selftest void stub");   // test-only stub; outside candidate scope
}
CPULP_CASE("FIXTURE-CHECK-THEN-NOT-RUN") {
  CPULP_CHECK(false);
  CPULP_TEST_NOT_WRITTEN("fixture");
}
CPULP_CASE("FIXTURE-PASS") { CPULP_CHECK(true); }

// Timeout fixture only. Never registered as a formal E0 case.
// Invoked with an isolated CPULP_E0_RESULTS_DIR by
// SUPPORT-WATCHDOG-01.
CPULP_CASE("E0-FIXTURE-WATCHDOG") {
    while(true) {
        CPULP_CHECK(true);

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }
}

// ---- self-tests ----
CPULP_CASE("SUPPORT-HARNESS-01") {
  CPULP_CHECK(self_exit_code("FIXTURE-PASS") == 0);
  CPULP_CHECK(self_exit_code("FIXTURE-REQUIRE-IMPLEMENTED") == 77);  // kNotImplemented -> NOT_RUN
  CPULP_CHECK(self_exit_code("FIXTURE-ZERO-CHECKS") == 1);           // 0 checks -> FAIL
  CPULP_CHECK(self_exit_code("FIXTURE-FAILED-CHECK") == 1);
  CPULP_CHECK(self_exit_code("FIXTURE-VOID-STUB") == 77);            // CPULP_STUB -> exit 77
  CPULP_CHECK(self_exit_code("FIXTURE-CHECK-THEN-NOT-RUN") == 1);    // FAIL outranks NOT_RUN
  CPULP_CHECK(self_exit_code("NO-SUCH-CASE") == 2);                  // unknown ID -> exit 2
}

CPULP_CASE("SUPPORT-GUARDED-01") {
  cpulp::test::GuardedMatrix<float> g(3, 5, 8, -7.0f);
  CPULP_CHECK(g.intact());
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 5; ++j) g.at(i, j) = 1.0f;
  CPULP_CHECK(g.intact());                 // logical writes keep canary and padding
  g.at(1, 6) = 0.0f;                       // padding write is detected
  CPULP_CHECK(!g.padding_intact());
  cpulp::test::GuardedMatrix<float> h(2, 2, 2, 0.0f);
  h.raw_for_selftest()[0] = 0;             // canary corruption is detected
  CPULP_CHECK(!h.canaries_intact());
}

CPULP_CASE("SUPPORT-RNG-01") {
  CPULP_CHECK(cpulp::bench::unit_from_u64(0) == -1.0f);
  CPULP_CHECK(cpulp::bench::unit_from_u64(~0ULL) == static_cast<float>((1u << 24) - 1) * 0x1p-23f - 1.0f);
  cpulp::test::DeterministicRng a(42), b(42);
  bool same = true, in_range = true;
  for (int i = 0; i < 1000; ++i) {
    const float x = a.next_unit();
    same = same && x == b.next_unit();
    in_range = in_range && x >= -1.0f && x < 1.0f && std::isfinite(x);
  }
  CPULP_CHECK(same);
  CPULP_CHECK(in_range);

  // D-28 seed identity regression.
  using cpulp::bench::derive_seed;

  const auto seed = derive_seed(1, "c1", "r1", "q", 1, "X");

  // Fixed known-answer vector for cpulp-input-v2.
  CPULP_CHECK(seed == 0x1e12822df7b3cd85ULL);

  // Reproducible identity.
  CPULP_CHECK(seed == derive_seed(1, "c1", "r1", "q", 1, "X"));

  // Each independent identity dimension changes the stream.
  CPULP_CHECK(seed != derive_seed(2, "c1", "r1", "q", 1, "X"));
  CPULP_CHECK(seed != derive_seed(1, "c2", "r1", "q", 1, "X"));
  CPULP_CHECK(seed != derive_seed(1, "c1", "r2", "q", 1, "X"));
  CPULP_CHECK(seed != derive_seed(1, "c1", "r1", "up", 1, "X"));
  CPULP_CHECK(seed != derive_seed(1, "c1", "r1", "q", 8, "X"));
  CPULP_CHECK(seed != derive_seed(1, "c1", "r1", "q", 1, "W"));

  // E2a matched counterpart input identity.
  for(int i = 1; i <= 6; ++i) {
      const auto main_rep = "r" + std::to_string(i);
      const auto seq_rep = "b" + std::to_string(i);

      for(const char* stream : {"X", "W"}) {
          CPULP_CHECK(
              derive_seed(1, "c1", main_rep, "q", 1, stream) ==
              derive_seed(1, "c1", seq_rep, "q", 1, stream)
          );
      }
  }

  // Length-prefix encoding avoids ambiguous string boundaries.
  CPULP_CHECK(
      derive_seed(1, "a|b", "c", "q", 1, "X") !=
      derive_seed(1, "a", "b|c", "q", 1, "X")
  );

}

CPULP_CASE("SUPPORT-PROBE-01") {
  // Hand-built plan (no WP-B2 code): 5x7 output split along N into 3 regions.
  cpulp::PartitionPlan plan;
  plan.shape = cpulp::Shape{5, 1, 7};
  plan.kind = cpulp::PartitionKind::kN;
  plan.requested_p = 3;
  plan.active_p = 3;
  plan.regions[0] = cpulp::Region{0, 5, 0, 3};
  plan.regions[1] = cpulp::Region{0, 5, 3, 5};
  plan.regions[2] = cpulp::Region{0, 5, 5, 7};
  cpulp::test::ProbeJob probe(&plan);
  const cpulp::ComputeJob job = probe.job();
  CPULP_CHECK(job.kind == cpulp::JobKind::kTestProbe && job.plan == &plan);
  for (std::size_t r = 0; r < plan.active_p; ++r) job.fn(job.ctx, plan.regions[r]);   // serial loop
  CPULP_CHECK(probe.all_covered_exactly_once());
  CPULP_CHECK(probe.unmatched_regions() == 0);
  for (std::size_t r = 0; r < 3; ++r) {
    CPULP_CHECK(probe.region(r).executions.load() == 1);
    CPULP_CHECK(pthread_equal(probe.region(r).thread, pthread_self()) != 0);
    CPULP_CHECK(probe.region(r).cpu >= 0);
  }
  job.fn(job.ctx, plan.regions[1]);         // a repeated region shows up as coverage 2
  CPULP_CHECK(!probe.all_covered_exactly_once());
}


CPULP_CASE("SUPPORT-RUNNER-W2-01") {
#if !defined(CPULP_FAULT_INJECTION)
  CPULP_TEST_NOT_WRITTEN(
      "SUPPORT-RUNNER-W2-01 requires fault-injection observation hooks");
#else
  using namespace cpulp;

  CpuSet original{};
  Status st = get_current_thread_affinity(&original);
  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  CpuMap map{};

  for (int cpu = 0; cpu < CPU_SETSIZE && map.size < 2; ++cpu) {
    if (CPU_ISSET(cpu, &original.bits)) {
      map.cpu[map.size++] = cpu;
    }
  }

  if (map.size < 2) {
    CPULP_TEST_NOT_WRITTEN("requires at least two allowed CPUs");
  }

  struct InjectedException {};

  struct TrackedBuffer {
    std::unique_ptr<Executor>& executor;
    CallerPlacement& placement;

    bool& destroyed;
    bool& correct_order;

    int expected_cpu;
    Matrix<float> y;

    ~TrackedBuffer() noexcept {
      CpuSet current{};
      const Status st =
          get_current_thread_affinity(&current);

      destroyed = true;

      correct_order =
          executor == nullptr &&
          testing::live_worker_threads() == 0 &&
          placement.acquired() &&
          st.ok() &&
          cpu_set_equals_single(current, expected_cpu);
    }
  };

  // Exercise both normal cleanup and exception unwinding.
  for (bool inject_exception : {false, true}) {
    bool destroyed = false;
    bool correct_order = false;
    bool caught = false;

    CallerPlacement placement;
    std::unique_ptr<Executor> executor;

    auto buf = std::unique_ptr<TrackedBuffer>(
        new TrackedBuffer{
            executor,
            placement,
            destroyed,
            correct_order,
            map.cpu[0],
            {}
        });

    CPULP_CHECK(testing::live_worker_threads() == 0);

    try {
      bench::CleanupGuard<TrackedBuffer> cleanup{
          placement, executor, buf
      };

      st = placement.acquire(map, 2);
      CPULP_CHECK_OK(st);
      if (!st.ok()) return;

      st = Matrix<float>::allocate(4, 4, 4, &buf->y);
      CPULP_CHECK_OK(st);
      if (!st.ok()) return;

      st = make_executor(
          ExecutorConfig{
              ExecutorKind::kPool,
              2,
              AffinityPolicy::kPinAndVerify
          },
          &executor);

      CPULP_CHECK_OK(st);
      if (!st.ok()) return;

      st = executor->start(placement);
      CPULP_CHECK_OK(st);
      if (!st.ok()) return;

      CPULP_CHECK(testing::live_worker_threads() == 1);
      CPULP_CHECK(placement.acquired());
      CPULP_CHECK(!destroyed);

      if (inject_exception) {
        throw InjectedException{};
      }

      CPULP_CHECK_OK(cleanup.finish());

    } catch (const InjectedException&) {
      caught = true;
    }

    CPULP_CHECK(caught == inject_exception);

    // T1: all workers must be stopped.
    CPULP_CHECK(testing::live_worker_threads() == 0);

    // T2: executor and buffer must be destroyed.
    CPULP_CHECK(executor == nullptr);
    CPULP_CHECK(buf == nullptr);
    CPULP_CHECK(destroyed);
    CPULP_CHECK(correct_order);

    // T3: caller affinity must be restored.
    CPULP_CHECK(!placement.acquired());

    CpuSet after{};
    st = get_current_thread_affinity(&after);

    CPULP_CHECK_OK(st);
    CPULP_CHECK(st.ok() &&
                CPU_EQUAL(&original.bits, &after.bits));
  }
#endif
}


CPULP_CASE("SUPPORT-CORE-FAULT-01") {
#if !defined(CPULP_FAULT_INJECTION)
    CPULP_TEST_NOT_WRITTEN(
        "Core fault bridge requires fault injection"
    );
#else
    using namespace cpulp::detail;

    // The initial state must be disabled.
    CPULP_CHECK(!aligned_alloc_fault_enabled());

    // Enable the allocation failure flag.
    set_aligned_alloc_fault(true);

    CPULP_CHECK(aligned_alloc_fault_enabled());

    // Reading the flag must not consume it.
    CPULP_CHECK(aligned_alloc_fault_enabled());

    // Repeatedly setting the same state must be harmless.
    set_aligned_alloc_fault(true);

    CPULP_CHECK(aligned_alloc_fault_enabled());

    // Disable the flag.
    set_aligned_alloc_fault(false);

    CPULP_CHECK(!aligned_alloc_fault_enabled());

    // Repeatedly clearing the flag must also be harmless.
    set_aligned_alloc_fault(false);

    CPULP_CHECK(!aligned_alloc_fault_enabled());

    // Verify that the flag can be reused.
    for(int i = 0; i < 100; ++i) {
        set_aligned_alloc_fault(true);

        CPULP_CHECK(aligned_alloc_fault_enabled());

        set_aligned_alloc_fault(false);

        CPULP_CHECK(!aligned_alloc_fault_enabled());
    }

    // Leave the bridge in its default state.
    set_aligned_alloc_fault(false);

    CPULP_CHECK(!aligned_alloc_fault_enabled());
#endif
}