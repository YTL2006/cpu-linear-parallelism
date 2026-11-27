// tests/integration/scope_test.cpp — E0-I-SCOPE-01 .. E0-I-SCOPE-04 (4 cases) (05). Owner: A/C (WP-0/A3, WP-C5).
// WP-0 SHELL: A owns SCOPE-01..03; C owns SCOPE-04 (implemented below).
#include "test_harness.hpp"
#include "bench/inputs.hpp"
#include "bench/sequence.hpp"
#include "cpulp/affinity.hpp"
#include "cpulp/linear_operator.hpp"
#include "scope_trace.hpp"

#include <limits>
#include <sched.h>
#include <string>
#include <vector>

#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
#endif

namespace {

std::vector<int> collect_allowed_cpus(const cpulp::CpuSet& set) {
  std::vector<int> cpus;
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) != 0) {
      cpus.push_back(c);
    }
  }
  return cpus;
}

long find_event_from(const std::vector<std::string>& events, const std::string& name,
                     std::size_t start_idx) {
  for (std::size_t i = start_idx; i < events.size(); ++i) {
    if (events[i] == name) {
      return static_cast<long>(i);
    }
  }
  return -1;
}

void verify_sequence_trace(std::size_t r_calls, const std::vector<int>& allowed,
                           const cpulp::CpuMap& cpu_map, const std::string& map_text) {
  using namespace cpulp;
  using namespace cpulp::bench;

  const std::size_t p = allowed.size() >= 4 ? 4 : (allowed.size() >= 2 ? 2 : 1);

  ConfigRow row{};
  row.config_id = "e0-scope04-r" + std::to_string(r_calls);
  row.experiments = "E2a";
  row.family = "q";
  row.shape = Shape{1, 8, 8};
  row.dtype = DType::kW8A8;
  row.executor = ExecutorKind::kPool;
  row.partition = PartitionKind::kN;
  row.requested_p = p;
  row.scope = Scope::kSequenceTotalV1;
  row.warmups = 0;
  row.timed = 1;
  row.sequence_r = r_calls;
  row.process_block = "e2a";

  SessionContext session{};
  session.mode = Mode::kE0;
  session.campaign_id = "e0";
  session.replicate_id = "b1";
  session.process_block_id = "e2a";
  session.session_id = "e0-b1-e2a";
  session.input_seed = 42;
  session.cpu_map = cpu_map;
  session.cpu_map_text = map_text;
  session.cpu_map_id = "e0";

  BlockInputs inputs{};
  std::vector<ConfigRow> block_rows{row};
  Status st = prepare_block(block_rows, session, InjectNonFinite::kNone, &inputs);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);

  cpulp::test::ScopeTraceRecorder recorder;
  recorder.reset();

  std::vector<SampleRecord> out;
  st = run_sequence_cell(row, session, inputs, 0, 0, &out);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  CPULP_CHECK(out.size() == 2);
  CPULP_CHECK(!recorder.overflowed());

  const std::vector<std::string> all_events = recorder.events();
  const long t_start = find_event_from(all_events, "timer_start", 0);
  CPULP_CHECK(t_start >= 0);
  if (t_start < 0) {
    return;
  }
  const long t_end = find_event_from(all_events, "timer_end", static_cast<std::size_t>(t_start) + 1);
  CPULP_CHECK(t_end > t_start);
  if (t_end <= t_start) {
    return;
  }

  std::vector<std::string> seq_events(all_events.begin() + t_start, all_events.begin() + t_end + 1);

  std::size_t aff_save_count = 0;
  std::size_t dispatch_count = 0;
  for (const std::string& ev : seq_events) {
    if (ev == "affinity_save") ++aff_save_count;
    if (ev == "dispatch") ++dispatch_count;
  }
  CPULP_CHECK(aff_save_count == 1);
  CPULP_CHECK(dispatch_count == r_calls);

  const long idx_timer_start = find_event_from(seq_events, "timer_start", 0);
  const long idx_aff_save = find_event_from(seq_events, "affinity_save", 0);
  const long idx_alloc = find_event_from(seq_events, "alloc", 0);
  const long idx_wprep = find_event_from(seq_events, "weight_prep", 0);
  const long idx_plan = find_event_from(seq_events, "plan", 0);
  const long idx_start_end = find_event_from(seq_events, "executor_start_end", 0);
  const long idx_first_dispatch = find_event_from(seq_events, "dispatch", 0);
  const long idx_checksum = find_event_from(seq_events, "checksum", 0);
  const long idx_stop_end = find_event_from(seq_events, "executor_stop_end", 0);
  const long idx_release = find_event_from(seq_events, "release", 0);
  const long idx_aff_restore = find_event_from(seq_events, "affinity_restore", 0);
  const long idx_timer_end = find_event_from(seq_events, "timer_end", 0);

  CPULP_CHECK(idx_timer_start == 0);
  CPULP_CHECK(idx_timer_start < idx_aff_save);
  CPULP_CHECK(idx_aff_save < idx_alloc);
  CPULP_CHECK(idx_alloc < idx_wprep);
  CPULP_CHECK(idx_wprep < idx_plan);
  CPULP_CHECK(idx_plan < idx_start_end);
  CPULP_CHECK(idx_start_end < idx_first_dispatch);
  CPULP_CHECK(idx_first_dispatch < idx_checksum);
  CPULP_CHECK(idx_checksum < idx_stop_end);
  CPULP_CHECK(idx_stop_end < idx_release);
  CPULP_CHECK(idx_release < idx_aff_restore);
  CPULP_CHECK(idx_aff_restore < idx_timer_end);
}

}  // namespace

CPULP_CASE("E0-I-SCOPE-01") { CPULP_TEST_NOT_WRITTEN("WP-0/A3 (owner A)"); }
CPULP_CASE("E0-I-SCOPE-02") { CPULP_TEST_NOT_WRITTEN("WP-0/A3 (owner A)"); }
CPULP_CASE("E0-I-SCOPE-03") { CPULP_TEST_NOT_WRITTEN("WP-0/A3 (owner A)"); }

CPULP_CASE("E0-I-SCOPE-04") {
  if (!cpulp::test::ScopeTraceRecorder::enabled()) {
    CPULP_TEST_NOT_WRITTEN("E0-I-SCOPE-04 requires CPULP_ENABLE_TRACE=ON (trace preset)");
  }

  cpulp::CpuSet allowed_set{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&allowed_set));
  const std::vector<int> allowed = collect_allowed_cpus(allowed_set);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) {
    return;
  }

  const std::size_t p = allowed.size() >= 4 ? 4 : (allowed.size() >= 2 ? 2 : 1);
  cpulp::CpuMap cpu_map{};
  cpu_map.size = p;
  std::string map_text;
  for (std::size_t i = 0; i < p; ++i) {
    cpu_map.cpu[i] = allowed[i];
    if (i > 0) map_text += ',';
    map_text += std::to_string(allowed[i]);
  }

  verify_sequence_trace(1, allowed, cpu_map, map_text);
  verify_sequence_trace(3, allowed, cpu_map, map_text);
}

#if defined(CPULP_FAULT_INJECTION)
CPULP_CASE("SELF-C-SEQ-RESTORE-FAULT") {
  using namespace cpulp;
  using namespace cpulp::bench;

  struct FaultPlanGuard {
    ~FaultPlanGuard() { cpulp::testing::clear_fault_plan(); }
  } fguard;

  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  struct AffinityGuard {
    CpuSet saved{};
    ~AffinityGuard() { (void)cpulp::set_current_thread_affinity(saved); }
  } aguard{orig};

  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  if (allowed.empty()) {
    return;
  }

  const std::size_t p = allowed.size() >= 2 ? 2 : 1;
  CpuMap cpu_map{};
  cpu_map.size = p;
  std::string map_text;
  for (std::size_t i = 0; i < p; ++i) {
    cpu_map.cpu[i] = allowed[i];
    if (i > 0) map_text += ',';
    map_text += std::to_string(allowed[i]);
  }

  ConfigRow row{};
  row.config_id = "self-c-seq-restore-fault";
  row.experiments = "E2a";
  row.family = "q";
  row.shape = Shape{1, 4, 4};
  row.dtype = DType::kW8A8;
  row.executor = ExecutorKind::kPool;
  row.partition = p >= 2 ? PartitionKind::kN : PartitionKind::kNone;
  row.requested_p = p;
  row.scope = Scope::kSequenceTotalV1;
  row.warmups = 0;
  row.timed = 1;
  row.sequence_r = 1;
  row.process_block = "e2a";

  SessionContext session{};
  session.mode = Mode::kE0;
  session.campaign_id = "e0";
  session.replicate_id = "b1";
  session.process_block_id = "e2a";
  session.session_id = "e0-b1-e2a";
  session.input_seed = 77;
  session.cpu_map = cpu_map;
  session.cpu_map_text = map_text;
  session.cpu_map_id = "e0";

  // Verify planner (WP-B2) and Matrix (WP-B1) exist without needing WP-B4 W8A8 reference oracle.
  PartitionPlan plan_probe{};
  Status st = make_plan(row.shape, row.partition, row.requested_p, &plan_probe);
  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);

  auto make_w8a8_inputs = [&](BlockInputs* out_inputs) {
    out_inputs->family = row.family;
    out_inputs->shape = row.shape;
    CPULP_CHECK_OK(Matrix<float>::allocate(row.shape.m, row.shape.k, row.shape.k, &out_inputs->x));
    CPULP_CHECK_OK(Matrix<float>::allocate(row.shape.k, row.shape.n, row.shape.n, &out_inputs->w));
    const F32View xv = out_inputs->x.view();
    const F32View wv = out_inputs->w.view();
    fill_uniform(xv.data, row.shape.m, row.shape.k, row.shape.k, 101ULL);
    fill_uniform(wv.data, row.shape.k, row.shape.n, row.shape.n, 202ULL);
    out_inputs->x_hash =
        fnv1a64_logical(xv.data, sizeof(float), row.shape.m, row.shape.k, row.shape.k);
    out_inputs->w_hash =
        fnv1a64_logical(wv.data, sizeof(float), row.shape.k, row.shape.n, row.shape.n);
    out_inputs->ready = true;
  };

  // Scenario 1: Q6 operator fails first (NaN in X -> kNonFiniteInput), then Q8..Q10 teardown runs
  // with Q10 affinity restore failing via fault injection -> Pool threads must be stopped/joined,
  // return value must be kAffinityRestoreFailed for Runner W1, and seq_rec must preserve the Q6
  // error_code while appending affinity_restore_failed in error_site.
  {
    BlockInputs inputs{};
    make_w8a8_inputs(&inputs);
    inputs.x.view().data[0] = std::numeric_limits<float>::quiet_NaN();
    cpulp::testing::set_fault_plan({-1, -1, true, false});
    std::vector<SampleRecord> out;
    st = run_sequence_cell(row, session, inputs, 0, 0, &out);
    cpulp::testing::clear_fault_plan();

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_EXPECT_CODE(st, ErrorCode::kAffinityRestoreFailed);
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK(out.size() == 1);
    if (!out.empty()) {
      CPULP_CHECK(out[0].sample_kind == SampleKind::kSequence);
      CPULP_CHECK(out[0].status == RecordStatus::kInvalid);
      CPULP_CHECK(out[0].error_code == "non_finite_input");
      CPULP_CHECK(out[0].error_site.find("affinity_restore_failed") != std::string::npos);
    }

    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }

  // Scenario 2: Q1..Q9 succeed on Pool, only Q10 affinity restore fails -> return value and
  // seq_rec both report kAffinityRestoreFailed, and all workers are joined.
  {
    BlockInputs clean_inputs{};
    make_w8a8_inputs(&clean_inputs);

    cpulp::testing::set_fault_plan({-1, -1, true, false});
    std::vector<SampleRecord> out;
    st = run_sequence_cell(row, session, clean_inputs, 1, 1, &out);
    cpulp::testing::clear_fault_plan();

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_EXPECT_CODE(st, ErrorCode::kAffinityRestoreFailed);
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK(out.size() == 1);
    if (!out.empty()) {
      CPULP_CHECK(out[0].sample_kind == SampleKind::kSequence);
      CPULP_CHECK(out[0].status == RecordStatus::kInvalid);
      CPULP_CHECK(out[0].error_code == "affinity_restore_failed");
    }

    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }

  // Scenario 3: Q5 executor->start fails (thread_create fault), then Q10 restore also fails ->
  // safe teardown skips Q6..Q7, stops/resets cleanly with 0 live workers, returns
  // kAffinityRestoreFailed, and preserves thread_create_failed in seq_rec.error_code.
  if (p >= 2) {
    BlockInputs clean_inputs{};
    make_w8a8_inputs(&clean_inputs);

    cpulp::testing::set_fault_plan({1, -1, true, false});
    std::vector<SampleRecord> out;
    st = run_sequence_cell(row, session, clean_inputs, 2, 2, &out);
    cpulp::testing::clear_fault_plan();

    CPULP_REQUIRE_IMPLEMENTED(st);
    CPULP_EXPECT_CODE(st, ErrorCode::kAffinityRestoreFailed);
    CPULP_CHECK(cpulp::testing::live_worker_threads() == 0);
    CPULP_CHECK(out.size() == 1);
    if (!out.empty()) {
      CPULP_CHECK(out[0].sample_kind == SampleKind::kSequence);
      CPULP_CHECK(out[0].status == RecordStatus::kInvalid);
      CPULP_CHECK(out[0].error_code == "thread_create_failed");
      CPULP_CHECK(out[0].error_site.find("affinity_restore_failed") != std::string::npos);
    }

    CpuSet restored{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
    CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);
  }
}
#endif
