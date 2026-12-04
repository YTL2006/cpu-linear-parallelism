// tests/integration/scope_test.cpp — E0-I-SCOPE-01 .. E0-I-SCOPE-04 (4 cases) (05). Owner: A/C (WP-0/A3, WP-C5).
// WP-0 SHELL: A owns SCOPE-01..03; C owns SCOPE-04 (implemented below).
#include "test_harness.hpp"
#include "bench/inputs.hpp"
#include "bench/sequence.hpp"
#include "bench/scopes.hpp"
#include "cpulp/affinity.hpp"
#include "cpulp/linear_operator.hpp"
#include "scope_trace.hpp"

#include <limits>
#include <sched.h>
#include <string>
#include <vector>
#include <algorithm>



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

void verify_runner_trace(cpulp::bench::DType dtype,
                         cpulp::bench::Scope scope,
                         cpulp::ExecutorKind kind) {
  using namespace cpulp;
  using namespace cpulp::bench;

  if (!cpulp::test::ScopeTraceRecorder::enabled()) {
    CPULP_TEST_NOT_WRITTEN("requires trace preset");
  }

  const bool w8 = dtype == DType::kW8A8;
  const bool op = scope == Scope::kOperatorPreallocatedV1;
  const bool pool = kind == ExecutorKind::kPool;

  const std::size_t p = pool ? 2 : 1;

  // ---- CPU placement ----
  CpuSet original{};

  Status st = get_current_thread_affinity(&original);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  const std::vector<int> allowed =
      collect_allowed_cpus(original);

  if (allowed.size() < p) {
    CPULP_TEST_NOT_WRITTEN(
        "insufficient allowed CPUs for trace fixture");
  }

  SessionContext session{};

  session.mode = Mode::kE0;
  session.cpu_map.size = p;
  session.cpu_map_id = "scope-fixture";

  for (std::size_t i = 0; i < p; ++i) {
    session.cpu_map.cpu[i] = allowed[i];
  }

  // ---- Runner configuration ----
  ConfigRow row{};

  row.config_id = "runner-scope-fixture";
  row.experiments = "E3";
  row.family = "q";
  row.shape = Shape{1, 2, 2};
  row.dtype = dtype;
  row.executor = kind;
  row.partition = pool
                      ? PartitionKind::kN
                      : PartitionKind::kNone;

  row.requested_p = p;
  row.scope = scope;

  row.warmups = 1;
  row.timed = 1;

  // Four calls:
  // validation_pre, warmup, timed, validation_post.
  constexpr std::size_t expected_calls = 4;

  // ---- Hand-computed reference fixture ----
  BlockInputs inputs{};

  inputs.family = row.family;
  inputs.shape = row.shape;

  st = Matrix<float>::allocate(
      1, 2, 2, &inputs.x);

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  st = Matrix<float>::allocate(
      2, 2, 2, &inputs.w);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  inputs.x.view().data[0] = 127.0f;
  inputs.x.view().data[1] = 1.0f;

  inputs.w.view().data[0] = 127.0f;
  inputs.w.view().data[1] = 0.0f;
  inputs.w.view().data[2] = 0.0f;
  inputs.w.view().data[3] = 1.0f;

  inputs.x_hash = fnv1a64_logical(
      inputs.x.view().data,
      sizeof(float),
      1, 2, 2);

  inputs.w_hash = fnv1a64_logical(
      inputs.w.view().data,
      sizeof(float),
      2, 2, 2);

  inputs.ready = true;

  ReferenceCache& ref = inputs.ref;

  ref.m = 1;
  ref.k = 2;
  ref.n = 2;

  ref.fp32_ready = true;
  ref.r = {16129.0, 1.0};
  ref.a = {16129.0, 1.0};

  ref.w8a8_ready = true;
  ref.scale_x = 1.0f;
  ref.scale_w = 1.0f;
  ref.xq = {127, 1};
  ref.wq = {127, 0, 0, 1};
  ref.acc = {16129, 1};
  ref.y = {16129.0f, 1.0f};

  // ---- Run the real Runner ----
  cpulp::test::ScopeTraceRecorder recorder;

  recorder.reset();

  std::vector<SampleRecord> records;

  st = run_config(
      row, session, inputs, 0, &records);

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  CPULP_CHECK(!recorder.overflowed());

  // ---- Validate actual Runner records ----
  std::vector<SampleKind> call_kinds;

  for (const SampleRecord& r : records) {
    CPULP_CHECK(r.status == RecordStatus::kValid);

    const bool is_call =
        r.sample_kind == SampleKind::kValidationPre ||
        r.sample_kind == SampleKind::kWarmup ||
        r.sample_kind == SampleKind::kTimed ||
        r.sample_kind == SampleKind::kValidationPost;

    if (!is_call) continue;

    call_kinds.push_back(r.sample_kind);

    // Direct and Pool create no threads per run.
    CPULP_CHECK(r.threads_created == 0);
    CPULP_CHECK(r.threads_joined == 0);

    CPULP_CHECK(
        r.active_p == static_cast<std::int64_t>(p));

    if (r.sample_kind == SampleKind::kValidationPre ||
        r.sample_kind == SampleKind::kValidationPost) {
      CPULP_CHECK(
          r.correctness == Correctness::kPass);

      CPULP_CHECK(r.elapsed_ns == -1);
    } else {
      CPULP_CHECK(r.elapsed_ns >= 0);
    }
  }

  const std::vector<SampleKind> expected_kinds = {
      SampleKind::kValidationPre,
      SampleKind::kWarmup,
      SampleKind::kTimed,
      SampleKind::kValidationPost
  };

  CPULP_CHECK(call_kinds == expected_kinds);

  // ---- Expected event sequence ----
  std::vector<std::string> preparation = {
      "zero_begin",
      "zero_end"
  };

  if (w8) {
    preparation.insert(
        preparation.end(),
        {
            "scan_begin",
            "scan_end",
            "quantize_begin",
            "quantize_end"
        });
  }

  std::vector<std::string> expected = {
      "timer_start"
  };

  if (op) {
    expected.insert(
        expected.end(),
        preparation.begin(),
        preparation.end());
  }

  expected.insert(
      expected.end(),
      {
          "dispatch",
          "caller_region_begin",
          "caller_region_end",
          "completion"
      });

  if (op && w8) {
    expected.push_back("dequant_begin");
    expected.push_back("dequant_end");
  }

  expected.push_back("timer_end");

  // ---- Validate all four trace windows ----
  const std::vector<std::string> events =
      recorder.events();

  CPULP_CHECK(
      recorder.count("timer_start") == expected_calls);

  CPULP_CHECK(
      recorder.count("timer_end") == expected_calls);

  CPULP_CHECK(
      recorder.count("dispatch") == expected_calls);

  for (const std::string& event : preparation) {
    CPULP_CHECK(
        recorder.count(event) == expected_calls);
  }

  const std::size_t expected_dequant =
      w8 && op ? expected_calls : 0;

  CPULP_CHECK(
      recorder.count("dequant_begin") ==
      expected_dequant);

  CPULP_CHECK(
      recorder.count("dequant_end") ==
      expected_dequant);

  if (!w8) {
    CPULP_CHECK(recorder.count("scan_begin") == 0);
    CPULP_CHECK(recorder.count("scan_end") == 0);
    CPULP_CHECK(recorder.count("quantize_begin") == 0);
    CPULP_CHECK(recorder.count("quantize_end") == 0);
  }

  std::size_t cursor = 0;

  long first_timer_start = -1;
  long last_timer_end = -1;

  for (std::size_t i = 0; i < expected_calls; ++i) {
    const long begin = find_event_from(
        events, "timer_start", cursor);

    CPULP_CHECK(begin >= 0);
    if (begin < 0) return;

    const long end = find_event_from(
        events,
        "timer_end",
        static_cast<std::size_t>(begin) + 1);

    CPULP_CHECK(end > begin);
    if (end <= begin) return;

    if (i == 0) {
      first_timer_start = begin;
    }

    last_timer_end = end;

    const std::vector<std::string> actual(
        events.begin() + begin,
        events.begin() + end + 1);

    // Exact trace order, not merely event existence.
    CPULP_CHECK(actual == expected);

    if (!op) {
      const std::size_t b =
          static_cast<std::size_t>(begin);

      // Compute preparation must occur outside
      // this timer window and after the previous call.
      CPULP_CHECK(
          b >= cursor + preparation.size());

      if (b >= cursor + preparation.size()) {
        const std::vector<std::string> before(
            events.begin() + b - preparation.size(),
            events.begin() + b);

        CPULP_CHECK(before == preparation);
      }
    }

    cursor = static_cast<std::size_t>(end) + 1;
  }

  // ---- Lifecycle / Pool no-lazy-create checks ----
  const long start_end = find_event_from(
      events, "executor_start_end", 0);

  const long stop_begin = find_event_from(
      events, "executor_stop_begin", 0);

  CPULP_CHECK(start_end >= 0);
  CPULP_CHECK(start_end < first_timer_start);
  CPULP_CHECK(stop_begin > last_timer_end);

  if (pool) {
    CPULP_CHECK(
        recorder.count("thread_create") == p - 1);

    for (std::size_t i = 0; i < events.size(); ++i) {
      if (events[i] == "thread_create") {
        CPULP_CHECK(
            static_cast<long>(i) < start_end);
        }
    }
  } else {
    CPULP_CHECK(recorder.count("thread_create") == 0);
  }

  // ---- Caller affinity restored ----
  CpuSet restored{};

  st = get_current_thread_affinity(&restored);

  CPULP_CHECK_OK(st);

  CPULP_CHECK(
      st.ok() &&
      CPU_EQUAL(&original.bits, &restored.bits));

  CPULP_CHECK_OK(verify_block_inputs(inputs));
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
  PlacementEvidence evidence{};

  st = run_sequence_cell(
      row, session, inputs, 0, 0, &out, &evidence
  );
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

  // F04/F05: both provenance hashes must be untimed.
  const long idx_replay_hash = find_event_from(
      all_events, "sequence_replay_wq_hash", 0
  );

  const long idx_reference_hash = find_event_from(
      all_events, "sequence_reference_wq_hash", 0
  );

  CPULP_CHECK(idx_replay_hash > t_end);
  CPULP_CHECK(idx_reference_hash > t_end);

  CPULP_CHECK(
      find_event_from(
          seq_events, "sequence_replay_wq_hash", 0
      ) < 0
  );

  CPULP_CHECK(
      find_event_from(
          seq_events, "sequence_reference_wq_hash", 0
      ) < 0
  );

  if(out.size() == 2) {
      const auto expected_wq_hash = hex64(
          fnv1a64_bytes(
              inputs.ref.wq.data(),
              inputs.ref.wq.size() * sizeof(std::int8_t)
          )
      );

      CPULP_CHECK(out[0].status == RecordStatus::kValid);
      CPULP_CHECK(out[1].status == RecordStatus::kValid);

      CPULP_CHECK(out[0].wq_hash == expected_wq_hash);
      CPULP_CHECK(out[1].wq_hash == expected_wq_hash);

      CPULP_CHECK(!out[0].checksum.empty());
      CPULP_CHECK(out[0].checksum == out[1].checksum);

      CPULP_CHECK(out[0].scale_x == out[1].scale_x);
      CPULP_CHECK(out[0].scale_w == out[1].scale_w);
  }

  // F03 negative control:
  // Change only the independent reference Xq.
  // The actual X, W and expected Y remain unchanged.
  CPULP_CHECK(!inputs.ref.xq.empty());

  if(!inputs.ref.xq.empty()) {
      const std::int8_t saved = inputs.ref.xq[0];

      inputs.ref.xq[0] = saved == 0 ? 1 : 0;

      recorder.reset();
      out.clear();

      st = run_sequence_cell(
          row, session, inputs, 1, 1, &out
      );

      inputs.ref.xq[0] = saved;

      CPULP_EXPECT_CODE(st, ErrorCode::kValidationFailed);
      CPULP_CHECK(out.size() == 2);

      if(out.size() == 2) {
          CPULP_CHECK(out[0].status == RecordStatus::kInvalid);
          CPULP_CHECK(out[1].status == RecordStatus::kInvalid);

          CPULP_CHECK(out[1].correctness == Correctness::kFail);
          CPULP_CHECK(out[1].checksum.empty());

          CPULP_CHECK(
              out[1].error_site.find("xq") != std::string::npos
          );
      }
  }

  // F06: actual Pool caller and worker placement.
  CPULP_CHECK(evidence.acquire_status.has_value());

  if(evidence.acquire_status.has_value()) {
      CPULP_CHECK_OK(*evidence.acquire_status);
  }

  CPULP_CHECK(evidence.original_allowed.has_value());
  CPULP_CHECK(evidence.caller_requested_cpu == cpu_map.cpu[0]);
  CPULP_CHECK(evidence.caller_observed_cpu == cpu_map.cpu[0]);

  CPULP_CHECK(evidence.start_status.has_value());

  if(evidence.start_status.has_value()) {
      CPULP_CHECK_OK(*evidence.start_status);
  }

  CPULP_CHECK(evidence.start_report.has_value());

  if(evidence.start_report.has_value()) {
      const auto& report = *evidence.start_report;

      CPULP_CHECK(report.workers == p - 1);

      for(std::size_t worker = 1; worker < p; ++worker) {
          CPULP_CHECK(
              report.worker_requested_cpu[worker]
                  == cpu_map.cpu[worker]
          );

          CPULP_CHECK(
              report.worker_observed_cpu[worker]
                  == cpu_map.cpu[worker]
          );
      }
  }

  CPULP_CHECK(evidence.release_status.has_value());

  if(evidence.release_status.has_value()) {
      CPULP_CHECK_OK(*evidence.release_status);
  }

  CPULP_CHECK(evidence.spawn_calls.empty());

  // F06: each Spawn call gets its own report.
  // The same trace helper exercises R=1 and R=3.
  row.executor = ExecutorKind::kSpawn;

  PlacementEvidence spawn_evidence{};

  recorder.reset();
  out.clear();

  st = run_sequence_cell(
      row, session, inputs, 2, 2, &out, &spawn_evidence
  );

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  CPULP_CHECK(out.size() == 2);

  CPULP_CHECK(
      spawn_evidence.spawn_calls.size() == r_calls + 1
  );

  CPULP_CHECK(
      spawn_evidence.caller_observed_cpu == cpu_map.cpu[0]
  );

  for(std::size_t j = 0;
      j < spawn_evidence.spawn_calls.size(); ++j) {

      const auto& snapshot = spawn_evidence.spawn_calls[j];

      const bool is_replay = j == r_calls;

      CPULP_CHECK(
          snapshot.sample_kind ==
              (is_replay
                  ? SampleKind::kSequenceReplay
                  : SampleKind::kSequence)
      );

      CPULP_CHECK(
          snapshot.sample_index ==
              (is_replay ? 0 : static_cast<std::int64_t>(j))
      );

      CPULP_CHECK_OK(snapshot.status);
      CPULP_CHECK(snapshot.active_p == p);
      CPULP_CHECK(snapshot.report.has_value());

      if(snapshot.report.has_value()) {
          const auto& report = *snapshot.report;

          CPULP_CHECK(report.workers == p - 1);

          for(std::size_t worker = 1; worker < p; ++worker) {
              CPULP_CHECK(
                  report.worker_requested_cpu[worker]
                      == cpu_map.cpu[worker]
              );

              CPULP_CHECK(
                  report.worker_observed_cpu[worker]
                      == cpu_map.cpu[worker]
              );
          }
      }
  }

  CPULP_CHECK(spawn_evidence.release_status.has_value());

  if(spawn_evidence.release_status.has_value()) {
      CPULP_CHECK_OK(*spawn_evidence.release_status);
  }

}

}  // namespace

CPULP_CASE("E0-I-SCOPE-01") {
  using namespace cpulp;
  using namespace cpulp::bench;

  verify_runner_trace(
      DType::kW8A8,
      Scope::kOperatorPreallocatedV1,
      ExecutorKind::kDirect);

  verify_runner_trace(
      DType::kFp32,
      Scope::kOperatorPreallocatedV1,
      ExecutorKind::kDirect);
}

CPULP_CASE("E0-I-SCOPE-02") {
  using namespace cpulp;
  using namespace cpulp::bench;

  verify_runner_trace(
      DType::kW8A8,
      Scope::kComputePrequantizedV1,
      ExecutorKind::kDirect);

  verify_runner_trace(
      DType::kFp32,
      Scope::kComputePrequantizedV1,
      ExecutorKind::kDirect);
}

CPULP_CASE("E0-I-SCOPE-03") {
  using namespace cpulp;
  using namespace cpulp::bench;

  verify_runner_trace(
      DType::kW8A8,
      Scope::kOperatorPreallocatedV1,
      ExecutorKind::kPool);

  verify_runner_trace(
      DType::kW8A8,
      Scope::kComputePrequantizedV1,
      ExecutorKind::kPool);
}

CPULP_CASE("SELF-A-W6-W8") {
  using namespace cpulp;
  using namespace cpulp::bench;

  verify_runner_trace(
      DType::kW8A8,
      Scope::kOperatorPreallocatedV1,
      ExecutorKind::kDirect);

  verify_runner_trace(
      DType::kW8A8,
      Scope::kComputePrequantizedV1,
      ExecutorKind::kDirect);
}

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
