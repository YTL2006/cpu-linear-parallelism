// Shared Runner placement regression fixture (owner A).
#pragma once

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "test_harness.hpp"
#include "bench/scopes.hpp"
#include "bench/inputs.hpp"
#include "bench/json_util.hpp"
#include "bench/placement.hpp"
#include "cpulp/affinity.hpp"

namespace cpulp::test {

inline void verify_runner_placement() {
  using namespace cpulp;
  using namespace cpulp::bench;

  CpuSet original{};

  Status st = get_current_thread_affinity(&original);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  SessionContext session{};

  session.mode = Mode::kE0;
  session.session_id = "support-w7";

  for (int cpu = 0;
       cpu < CPU_SETSIZE &&
       session.cpu_map.size < 2;
       ++cpu) {
    if (CPU_ISSET(cpu, &original.bits)) {
      session.cpu_map.cpu[
          session.cpu_map.size++] = cpu;
    }
  }

  if (session.cpu_map.size < 2) {
    CPULP_TEST_NOT_WRITTEN(
        "requires at least 2 allowed CPUs");
  }

  ConfigRow row{};

  row.config_id = "support-w7";
  row.family = "q";
  row.experiments = "E3";
  row.shape = Shape{1, 2, 2};
  row.dtype = DType::kW8A8;
  row.scope = Scope::kOperatorPreallocatedV1;
  row.warmups = 1;
  row.timed = 2;

  BlockInputs in{};

  in.shape = row.shape;
  in.family = row.family;

  st = Matrix<float>::allocate(
      1, 2, 2, &in.x);

  CPULP_REQUIRE_IMPLEMENTED(st);
  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  st = Matrix<float>::allocate(
      2, 2, 2, &in.w);

  CPULP_CHECK_OK(st);
  if (!st.ok()) return;

  in.x.view().data[0] = 127.0f;
  in.x.view().data[1] = 1.0f;

  in.w.view().data[0] = 127.0f;
  in.w.view().data[1] = 0.0f;
  in.w.view().data[2] = 0.0f;
  in.w.view().data[3] = 1.0f;

  in.x_hash = fnv1a64_logical(
      in.x.view().data,
      sizeof(float),
      1, 2, 2);

  in.w_hash = fnv1a64_logical(
      in.w.view().data,
      sizeof(float),
      2, 2, 2);

  in.ready = true;

  in.ref.w8a8_ready = true;
  in.ref.m = 1;
  in.ref.k = 2;
  in.ref.n = 2;

  in.ref.scale_x = 1.0f;
  in.ref.scale_w = 1.0f;
  in.ref.xq = {127, 1};
  in.ref.wq = {127, 0, 0, 1};
  in.ref.acc = {16129, 1};
  in.ref.y = {16129.0f, 1.0f};

  auto check_report = [&](
      const std::optional<WorkerAffinityReport>& report,
      std::size_t workers) {

    CPULP_CHECK(report.has_value());

    if (!report.has_value()) return;

    CPULP_CHECK(report->workers == workers);

    for (std::size_t r = 1; r <= workers; ++r) {
      CPULP_CHECK(
          report->worker_requested_cpu[r] ==
          session.cpu_map.cpu[r]);

      CPULP_CHECK(
          report->worker_observed_cpu[r] ==
          session.cpu_map.cpu[r]);
    }
  };

  PlacementEvidence evidence{};

  auto run_case = [&](
      ExecutorKind kind,
      PartitionKind partition,
      std::size_t requested_p,
      std::size_t active_p) {

    row.executor = kind;
    row.partition = partition;
    row.requested_p = requested_p;

    std::vector<SampleRecord> records;

    const Status result = run_config(
        row,
        session,
        in,
        0,
        &records,
        &evidence);

    CPULP_REQUIRE_IMPLEMENTED(result);
    CPULP_CHECK_OK(result);
    if (!result.ok()) return;

    CPULP_CHECK(
        evidence.acquire_status.has_value() &&
        evidence.acquire_status->ok());

    CPULP_CHECK(
        evidence.original_allowed.has_value());

    if (evidence.original_allowed.has_value()) {
      CPULP_CHECK(
          CPU_EQUAL(
              &original.bits,
              &evidence.original_allowed->bits));
    }

    CPULP_CHECK(
        evidence.caller_requested_cpu ==
        session.cpu_map.cpu[0]);

    CPULP_CHECK(
        evidence.caller_observed_cpu ==
        session.cpu_map.cpu[0]);

    CPULP_CHECK(
        evidence.start_status.has_value() &&
        evidence.start_status->ok());

    const std::size_t start_workers =
        kind == ExecutorKind::kPool
            ? requested_p - 1
            : 0;

    check_report(
        evidence.start_report,
        start_workers);

    CPULP_CHECK(
        evidence.release_status.has_value() &&
        evidence.release_status->ok());

    const SampleKind expected_kinds[] = {
        SampleKind::kValidationPre,
        SampleKind::kWarmup,
        SampleKind::kTimed,
        SampleKind::kTimed,
        SampleKind::kValidationPost
    };

    const std::int64_t expected_indices[] = {
        0, 0, 0, 1, 0
    };

    if (kind == ExecutorKind::kSpawn) {
      CPULP_CHECK(
          evidence.spawn_calls.size() == 5);

      for (std::size_t i = 0;
           i < evidence.spawn_calls.size() &&
           i < 5;
           ++i) {
        const SpawnCallPlacement& call =
            evidence.spawn_calls[i];

        CPULP_CHECK(
            call.sample_kind ==
            expected_kinds[i]);

        CPULP_CHECK(
            call.sample_index ==
            expected_indices[i]);

        CPULP_CHECK(call.active_p == active_p);
        CPULP_CHECK_OK(call.status);

        check_report(
            call.report,
            active_p - 1);
      }
    } else {
      CPULP_CHECK(evidence.spawn_calls.empty());
    }

    CpuSet restored{};

    const Status affinity_st =
        get_current_thread_affinity(&restored);

    CPULP_CHECK_OK(affinity_st);

    CPULP_CHECK(
        affinity_st.ok() &&
        CPU_EQUAL(&original.bits, &restored.bits));

    // Serialize actual evidence and parse it back.
    std::unique_ptr<
        std::FILE,
        decltype(&std::fclose)
    > file(
        std::tmpfile(),
        &std::fclose);

    CPULP_CHECK(file != nullptr);
    if (!file) return;

    const Status write_st = write_placement(
        file.get(),
        row,
        session,
        0,
        evidence);

    CPULP_CHECK_OK(write_st);
    if (!write_st.ok()) return;

    std::rewind(file.get());

    std::string line;

    int ch = 0;

    while ((ch = std::fgetc(file.get())) != EOF) {
      line.push_back(static_cast<char>(ch));

      if (ch == '\n') break;
    }

    CPULP_CHECK(!line.empty());
    CPULP_CHECK(
        !line.empty() && line.back() == '\n');

    CPULP_CHECK(
        std::fgetc(file.get()) == EOF);

    JsonValue json{};
    std::string error;

    const bool parsed = parse_json(
        line, &json, &error);

    CPULP_CHECK(parsed);
    if (!parsed) return;

    const JsonValue* calls =
        json.get("spawn_calls");

    CPULP_CHECK(
        calls != nullptr &&
        calls->type == JsonValue::Type::kArray);

    if (calls != nullptr) {
      CPULP_CHECK(
          calls->items.size() ==
          evidence.spawn_calls.size());
    }

    const JsonValue* observed =
        json.path("caller.observed_cpu");

    CPULP_CHECK(
        observed != nullptr &&
        observed->type == JsonValue::Type::kNumber &&
        observed->text ==
            std::to_string(session.cpu_map.cpu[0]));

    const JsonValue* release =
        json.path(
            "caller.release_status.error_code");

    CPULP_CHECK(
        release != nullptr &&
        release->text == "ok");

    const JsonValue* start =
        json.path("start_report.workers");

    CPULP_CHECK(
        start != nullptr &&
        start->text ==
            std::to_string(start_workers));

    if (calls != nullptr) {
      for (const JsonValue& call : calls->items) {
        const JsonValue* workers =
            call.path("report.workers");

        CPULP_CHECK(
            workers != nullptr &&
            workers->text ==
                std::to_string(active_p - 1));

        const JsonValue* entries =
            call.path("report.entries");

        CPULP_CHECK(
            entries != nullptr &&
            entries->items.size() ==
                active_p - 1);

        if (entries == nullptr) continue;

        for (std::size_t i = 0;
             i < entries->items.size() &&
             i < active_p - 1;
             ++i) {
          const JsonValue* cpu =
              entries->items[i].get(
                  "observed_cpu");

          CPULP_CHECK(
              cpu != nullptr &&
              cpu->text ==
                  std::to_string(
                      session.cpu_map.cpu[i + 1]));
        }
      }
    }

    CPULP_CHECK_OK(verify_block_inputs(in));
  };

  run_case(
      ExecutorKind::kDirect,
      PartitionKind::kNone,
      1, 1);

  run_case(
      ExecutorKind::kPool,
      PartitionKind::kN,
      2, 2);

  run_case(
      ExecutorKind::kSpawn,
      PartitionKind::kN,
      2, 2);

  run_case(
      ExecutorKind::kSpawn,
      PartitionKind::kM,
      2, 1);

  // Reuse the evidence object to check stale-state removal.
  run_case(
      ExecutorKind::kDirect,
      PartitionKind::kNone,
      1, 1);
    // Failure before acquiring caller placement.
  SessionContext bad_session = session;
  bad_session.cpu_map.size = 0;

  std::vector<SampleRecord> failed_records;

  st = run_config(
      row,
      bad_session,
      in,
      0,
      &failed_records,
      &evidence);

  CPULP_EXPECT_CODE(
      st,
      ErrorCode::kAffinityInvalidMap);

  CPULP_CHECK(
      evidence.acquire_status.has_value());

  if (evidence.acquire_status.has_value()) {
    CPULP_EXPECT_CODE(
        *evidence.acquire_status,
        ErrorCode::kAffinityInvalidMap);
  }

  CPULP_CHECK(!evidence.original_allowed.has_value());
  CPULP_CHECK(evidence.caller_requested_cpu == -1);
  CPULP_CHECK(evidence.caller_observed_cpu == -1);

  CPULP_CHECK(!evidence.start_status.has_value());
  CPULP_CHECK(!evidence.start_report.has_value());
  CPULP_CHECK(evidence.spawn_calls.empty());
  CPULP_CHECK(!evidence.release_status.has_value());

  CPULP_CHECK(failed_records.size() == 3);

  for (const SampleRecord& r : failed_records) {
    CPULP_CHECK(
        r.status == RecordStatus::kInvalid);
  }

  CpuSet restored{};

  st = get_current_thread_affinity(&restored);

  CPULP_CHECK_OK(st);

  CPULP_CHECK(
      st.ok() &&
      CPU_EQUAL(&original.bits, &restored.bits));

  // Recover after the failed placement.
  run_case(
      ExecutorKind::kSpawn,
      PartitionKind::kN,
      2, 2);
    // Writer rejects an invalid output handle.
  CPULP_EXPECT_CODE(
      write_placement(
          nullptr, row, session, 0, evidence),
      ErrorCode::kInvalidArgument);

  // Linux /dev/full: writes fail with ENOSPC.
  std::unique_ptr<
      std::FILE,
      decltype(&std::fclose)
  > full(
      std::fopen("/dev/full", "w"),
      &std::fclose);

  CPULP_CHECK(full != nullptr);

  if (full) {
    const Status write_st = write_placement(
        full.get(),
        row,
        session,
        0,
        evidence);

    CPULP_EXPECT_CODE(
        write_st,
        ErrorCode::kInternal);

    CPULP_CHECK(
        write_st.site != nullptr &&
        (std::string(write_st.site) ==
             "placement.write" ||
         std::string(write_st.site) ==
             "placement.flush"));
  }
}

}  // namespace cpulp::test
