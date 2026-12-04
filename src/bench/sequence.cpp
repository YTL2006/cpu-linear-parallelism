// src/bench/sequence.cpp — WP-C5 (owner C): Q1–Q10 of sequence_total_v1 with t0/t1 exactly as
// 04 §2.6, failure cleanup (Q8–Q10 inside timer on error), and the untimed replay.
#include "bench/sequence.hpp"

#include <memory>
#include <string>

#include "bench/cleanup_guard.hpp"
#include "bench/inputs.hpp"
#include "bench/timing.hpp"
#include "core/trace.hpp"
#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "cpulp/linear_operator.hpp"

namespace cpulp::bench {
namespace {

void set_error(SampleRecord* r, const Status& st) {
  r->error_code = to_string(st.code);
  r->error_site = st.site != nullptr ? st.site : "";
  r->sys_errno = st.sys_errno;
}

RecordStatus status_for(const Status& st) {
  if (st.ok()) {
    return RecordStatus::kValid;
  }
  return is_not_implemented(st) ? RecordStatus::kNotRun : RecordStatus::kInvalid;
}

void apply_error_with_restore(SampleRecord* r, const Status& first, const Status& restore_st) {
  if (first.ok() || (!restore_st.ok() && is_not_implemented(first))) {
    const Status primary = restore_st.ok() ? first : restore_st;
    r->status = status_for(primary);
    set_error(r, primary);
    return;
  }
  r->status = status_for(first);
  set_error(r, first);
  if (!restore_st.ok()) {
    const std::string restore_tag =
        std::string(to_string(restore_st.code)) + ":" +
        (restore_st.site != nullptr ? restore_st.site : "");
    if (r->error_site.empty()) {
      r->error_site = restore_tag;
    } else {
      r->error_site += ";" + restore_tag;
    }
  }
}

struct SequenceBuffers {
  Matrix<float> y;
  W8A8Workspace ws;
  W8A8PreparedWeights pw;
};

void capture_spawn_placement(
    PlacementEvidence* evidence,
    SampleKind kind,
    std::int64_t call_index,
    std::size_t active_p,
    const Status& st,
    const Executor& executor) {

    if(evidence == nullptr) return;

    SpawnCallPlacement snapshot{};

    snapshot.sample_kind = kind;
    snapshot.sample_index = call_index;
    snapshot.active_p = active_p;
    snapshot.status = st;

    if(st.ok()) {
        snapshot.report = executor.worker_affinity_report();
    }

    // Capacity is reserved before the sequence timer.
    evidence->spawn_calls.push_back(snapshot);
}

struct ReplayOutcome {
  Status first;
  Status restore;
};

ReplayOutcome run_untimed_replay(const ConfigRow& row, const SessionContext& session,
                                 const BlockInputs& inputs, bool have_seq_checksum,
                                 std::uint64_t seq_checksum, std::uint64_t* replay_checksum_out,
                                 bool* have_replay_checksum_out, OperatorCallInfo* replay_info_out,
                                 float* replay_scale_w_out,
                                 std::string* replay_wq_hash_out,
                                 PlacementEvidence* evidence) {
  const bool w8 = row.dtype == DType::kW8A8;
  const Shape& s = inputs.shape;
  Status first;
  auto note = [&first](const Status& st) {
    if (first.ok() && !st.ok()) {
      first = st;
    }
  };

  CallerPlacement placement;
  std::unique_ptr<Executor> executor;
  auto buf = std::make_unique<SequenceBuffers>();
  CleanupGuard<SequenceBuffers> cleanup{placement, executor, buf};
  PartitionPlan plan{};

  Status st = placement.acquire(session.cpu_map, row.requested_p);
  note(st);

  if (first.ok()) {
    st = Matrix<float>::allocate(s.m, s.n, s.n, &buf->y);
    if (st.ok()) {
      zero_logical(buf->y.view());
    }
    if (st.ok() && w8) {
      st = make_w8a8_workspace(s, &buf->ws);
    }
    note(st);
  }

  if (first.ok() && w8) {
    st = prepare_w8a8_weights(as_const(inputs.w.view()), &buf->pw);
    if (st.ok()) {
      buf->pw.w_hash = inputs.w_hash;
      *replay_scale_w_out = buf->pw.scale_w;
      st = check_prepared_weights(as_const(buf->pw.wq.view()), buf->pw.scale_w, inputs.ref);
    }
    note(st);
  }

  if (first.ok()) {
    st = make_plan(s, row.partition, row.requested_p, &plan);
    if (st.ok()) {
      st = validate_plan(plan);
    }
    note(st);
  }

  if (first.ok()) {
    st = make_executor(ExecutorConfig{row.executor, row.requested_p, AffinityPolicy::kPinAndVerify},
                       &executor);
    if (st.ok()) {
      st = executor->start(placement);
    }
    note(st);
  }

  if (first.ok()) {
    const ConstF32View xv = inputs.x.view();
    const ConstF32View wv = inputs.w.view();
    st = w8 ? linear_w8a8(xv, buf->pw, buf->y.view(), buf->ws, plan, *executor, replay_info_out)
            : linear_fp32(xv, wv, buf->y.view(), plan, *executor, replay_info_out);

    if(evidence != nullptr &&
       row.executor == ExecutorKind::kSpawn) {
        capture_spawn_placement(
            evidence,
            SampleKind::kSequenceReplay,
            0,
            plan.active_p,
            st,
            *executor
        );
    }

    note(st);
  }

  if (first.ok()) {
    const ConstF32View yv = as_const(buf->y.view());

    st = w8
        ? check_w8a8_operator(
            yv, replay_info_out->scale_x, inputs.ref)
        : check_fp32_output(yv, inputs.ref);

    if(st.ok() && w8) {
        st = check_quantized_input(
            as_const(buf->ws.xq.view()),
            replay_info_out->scale_x,
            inputs.ref
        );
    }

    if(st.ok() && w8) {
        st = check_prepared_weights(
            as_const(buf->pw.wq.view()),
            buf->pw.scale_w,
            inputs.ref
        );
    }

    if(st.ok() && w8) {
        // Hash the actual replay buffer, not the timed record.
        CPULP_TRACE("sequence_replay_wq_hash");

        const ConstI8View wqv = as_const(buf->pw.wq.view());

        *replay_wq_hash_out = hex64(
            fnv1a64_logical(
                wqv.data,
                sizeof(std::int8_t),
                wqv.rows,
                wqv.cols,
                wqv.ld
            )
        );
    }

    // Never produce a successful replay checksum
    // before finite and numerical validation.
    if(st.ok()) {
        *replay_checksum_out = checksum_f32(yv);
        *have_replay_checksum_out = true;

        if(!have_seq_checksum ||
           *replay_checksum_out != seq_checksum) {
            st = Status{
                ErrorCode::kValidationFailed,
                0,
                "sequence.replay.checksum_mismatch"
            };
        }
    }

    note(st);
  }

  const Status restore_st = cleanup.finish();
  return ReplayOutcome{first, restore_st};
}

}  // namespace

Status run_sequence_cell(const ConfigRow& row, const SessionContext& session,
                         const BlockInputs& inputs, std::uint32_t sequence_index,
                         std::int64_t execution_order,
                         std::vector<SampleRecord>* out,
                         PlacementEvidence* evidence) {
  if (out == nullptr || row.scope != Scope::kSequenceTotalV1 || row.sequence_r == 0) {
    return Status{ErrorCode::kInvalidArgument, 0, "run_sequence_cell.args"};
  }

  const bool w8 = row.dtype == DType::kW8A8;
  const Shape& s = inputs.shape;
  const std::string seq_id = row.config_id + "-seq" + std::to_string(sequence_index);

  Status first;
  auto note = [&first](const Status& st) {
    if (first.ok() && !st.ok()) {
      first = st;
    }
  };

  CallerPlacement placement;
  std::unique_ptr<Executor> executor;
  std::unique_ptr<SequenceBuffers> buf;
  CleanupGuard<SequenceBuffers> cleanup{placement, executor, buf};
  PartitionPlan plan{};

  std::string wait_policy;
  std::string sync_impl;
  float scale_w_val = 0.0f;
  bool have_scale_w = false;
  OperatorCallInfo last_info{};
  bool have_exec_info = false;
  std::int64_t total_threads_created = 0;
  std::int64_t total_threads_joined = 0;
  std::uint64_t seq_checksum = 0;
  bool have_seq_checksum = false;

  if(evidence != nullptr) {
      *evidence = PlacementEvidence{};

      if(session.cpu_map.size > 0) {
          evidence->caller_requested_cpu =
              session.cpu_map.cpu[0];
      }

      if(row.executor == ExecutorKind::kSpawn) {
          // R timed calls plus one untimed replay.
          evidence->spawn_calls.reserve(row.sequence_r + 1);
      }
  }

  // ---- sequence_total_v1 timed section: Q1..Q10 (04 §2.6) ----
  CPULP_TRACE("timer_start");
  const std::int64_t t0 = now_ns();

  // Q1: caller affinity save, map validation, pin cpu[0], readback
  Status st = placement.acquire(session.cpu_map, row.requested_p);
  note(st);

  if(evidence != nullptr) {
      evidence->acquire_status = st;

      if(placement.acquired()) {
          evidence->original_allowed = placement.original_allowed();
          evidence->caller_observed_cpu =
              placement.caller_observed_cpu();
      }
  }

  // Q2: allocate + first-touch on pinned caller
  if (first.ok()) {
    CPULP_TRACE("alloc");
    buf = std::make_unique<SequenceBuffers>();
    st = Matrix<float>::allocate(s.m, s.n, s.n, &buf->y);
    if (st.ok()) {
      zero_logical(buf->y.view());
    }
    if (st.ok() && w8) {
      st = make_w8a8_workspace(s, &buf->ws);
    }
    note(st);
  }

  // Q3: weight preparation (W8A8 only)
  if (first.ok() && w8) {
    st = prepare_w8a8_weights(as_const(inputs.w.view()), &buf->pw);
    if (st.ok()) {
      buf->pw.w_hash = inputs.w_hash;
      scale_w_val = buf->pw.scale_w;
      have_scale_w = true;
      // No Wq hashing or provenance logging in Q3.
      // Wq identity is established by untimed validation.
    }
    note(st);
  }

  // Q4: partition plan
  if (first.ok()) {
    CPULP_TRACE("plan");
    st = make_plan(s, row.partition, row.requested_p, &plan);
    if (st.ok()) {
      st = validate_plan(plan);
    }
    note(st);
  }

  // Q5: executor allocation and start
  if (first.ok()) {
    st = make_executor(ExecutorConfig{row.executor, row.requested_p, AffinityPolicy::kPinAndVerify},
                       &executor);
    if (st.ok()) {
      wait_policy = executor->wait_policy();
      sync_impl = executor->sync_impl_id();
      st = executor->start(placement);
    }

    if(evidence != nullptr) {
        evidence->start_status = st;

        if(st.ok() && executor) {
            evidence->start_report =
                executor->worker_affinity_report();
        }
    }

    note(st);
  }

  // Q6: exactly R back-to-back operator calls (no warmups, no per-call timers)
  if (first.ok()) {
    const ConstF32View xv = inputs.x.view();
    const ConstF32View wv = inputs.w.view();
    for (std::size_t r = 0; r < row.sequence_r && first.ok(); ++r) {
      OperatorCallInfo call_info{};
      st = w8 ? linear_w8a8(xv, buf->pw, buf->y.view(), buf->ws, plan, *executor, &call_info)
              : linear_fp32(xv, wv, buf->y.view(), plan, *executor, &call_info);
      if(evidence != nullptr &&
         row.executor == ExecutorKind::kSpawn) {
          capture_spawn_placement(
              evidence,
              SampleKind::kSequence,
              static_cast<std::int64_t>(r),
              plan.active_p,
              st,
              *executor
          );
      }

      last_info = call_info;
      have_exec_info = true;
      total_threads_created += static_cast<std::int64_t>(call_info.exec.threads_created);
      total_threads_joined += static_cast<std::int64_t>(call_info.exec.threads_joined);
      note(st);
    }
  }

  // Q7: output checksum before releasing Y
  if (first.ok()) {
    CPULP_TRACE("checksum");
    seq_checksum = checksum_f32(as_const(buf->y.view()));
    have_seq_checksum = true;
  }

  // Q8: executor stop (Pool shutdown/join). If stop cannot prove workers have terminated,
  // fail_stop immediately before releasing executor/buffers (04 §2.6, W2).
  if (executor) {
    const Status stop_st = executor->stop();
    if (!stop_st.ok()) {
      fail_stop(stop_st);
    }
  }

  // Q9: release executor, buffers, workspace, prepared weights.
  // Emit CPULP_TRACE("release") strictly between executor_stop_end (Q8) and
  // affinity_restore (Q10) for E0-I-SCOPE-04, then delegate remaining T2/T3 cleanup
  // to CleanupGuard::finish() (executor_ is already null so T1 is not repeated).
  CPULP_TRACE("release");
  executor.reset();

  // Q9 (buffers) + Q10: restore caller affinity and read back.
  // Keep restore_st separate so a Q10 affinity restore failure is never masked by an earlier error
  // (Runner W1 must always observe kAffinityRestoreFailed and abort the session).
  const bool caller_was_acquired = placement.acquired();
  const Status restore_st = cleanup.finish();

  const std::int64_t t1 = now_ns();
  CPULP_TRACE("timer_end");

  if(evidence != nullptr && caller_was_acquired) {
      evidence->release_status = restore_st;
  }

  const bool seq_ok = first.ok() && restore_st.ok();

  SampleRecord seq_rec = base_record(row, session, &inputs, execution_order);
  seq_rec.sample_kind = SampleKind::kSequence;
  seq_rec.component.clear();
  seq_rec.sample_index = static_cast<std::int64_t>(sequence_index);
  seq_rec.sequence_id = seq_id;
  seq_rec.sequence_r = static_cast<std::int64_t>(row.sequence_r);
  seq_rec.wait_policy = wait_policy;
  seq_rec.sync_impl_id = sync_impl;
  seq_rec.elapsed_ns = seq_ok ? (t1 - t0) : -1;
  if (have_exec_info) {
    seq_rec.active_p = static_cast<std::int64_t>(last_info.exec.active_p);
    seq_rec.threads_created = total_threads_created;
    seq_rec.threads_joined = total_threads_joined;
    seq_rec.generation = static_cast<std::int64_t>(last_info.exec.generation);
    if (w8) {
      seq_rec.scale_x = hexfloat(last_info.scale_x);
    }
  }
  if (w8 && have_scale_w) {
    seq_rec.scale_w = hexfloat(scale_w_val);
  }
  if (have_seq_checksum) {
    seq_rec.checksum = hex64(seq_checksum);
  }
  seq_rec.correctness = Correctness::kNotChecked;
  apply_error_with_restore(&seq_rec, first, restore_st);

  if (!seq_ok) {
    out->push_back(seq_rec);
    return !restore_st.ok() ? restore_st : first;
  }

  // ---- Untimed replay (04 §2.6) ----
  std::uint64_t replay_checksum = 0;
  bool have_replay_checksum = false;
  OperatorCallInfo replay_info{};
  float replay_scale_w = 0.0f;
  std::string replay_wq_hash;

  const ReplayOutcome replay =
      run_untimed_replay(row, session, inputs, have_seq_checksum, seq_checksum, &replay_checksum,
                         &have_replay_checksum, &replay_info,
                         &replay_scale_w, &replay_wq_hash,
                         evidence);
  const bool replay_ok = replay.first.ok() && replay.restore.ok();
  const Status replay_return = !replay.restore.ok() ? replay.restore : replay.first;

  SampleRecord rep_rec = base_record(row, session, &inputs, execution_order);
  rep_rec.sample_kind = SampleKind::kSequenceReplay;
  rep_rec.component.clear();
  rep_rec.sample_index = static_cast<std::int64_t>(sequence_index);
  rep_rec.sequence_id = seq_id;
  rep_rec.sequence_r = static_cast<std::int64_t>(row.sequence_r);
  rep_rec.wait_policy = wait_policy;
  rep_rec.sync_impl_id = sync_impl;
  rep_rec.elapsed_ns = -1;
  rep_rec.active_p = static_cast<std::int64_t>(replay_info.exec.active_p);
  rep_rec.threads_created = static_cast<std::int64_t>(replay_info.exec.threads_created);
  rep_rec.threads_joined = static_cast<std::int64_t>(replay_info.exec.threads_joined);
  rep_rec.generation = static_cast<std::int64_t>(replay_info.exec.generation);
  if (w8) {
    rep_rec.scale_x = hexfloat(replay_info.scale_x);
    rep_rec.scale_w = hexfloat(replay_scale_w);
    rep_rec.wq_hash = replay_wq_hash;
  }
  if (have_replay_checksum) {
    rep_rec.checksum = hex64(replay_checksum);
  }
  rep_rec.correctness = replay_ok ? Correctness::kPass : Correctness::kFail;
  apply_error_with_restore(&rep_rec, replay.first, replay.restore);

  Status sequence_identity_st{};

  if(replay_ok && w8) {
      CPULP_TRACE("sequence_reference_wq_hash");

      // Expected identity from the independent reference.
      // This is NOT a direct hash of the released timed Wq buffer.
      seq_rec.wq_hash = hex64(
          fnv1a64_bytes(
              inputs.ref.wq.data(),
              inputs.ref.wq.size() * sizeof(std::int8_t)
          )
      );

      if(seq_rec.wq_hash != rep_rec.wq_hash) {
          sequence_identity_st = Status{
              ErrorCode::kValidationFailed,
              0,
              "sequence.wq_hash_mismatch"
          };
      } else if(
          seq_rec.scale_x != rep_rec.scale_x ||
          seq_rec.scale_w != rep_rec.scale_w
      ) {
          sequence_identity_st = Status{
              ErrorCode::kValidationFailed,
              0,
              "sequence.scale_mismatch"
          };
      }
  }

  if(replay_ok && sequence_identity_st.ok()) {
      seq_rec.correctness = Correctness::kPass;
  } else {
      seq_rec.correctness = Correctness::kFail;

      if(replay_ok) {
          apply_error_with_restore(
              &seq_rec, sequence_identity_st, Status{}
          );
      } else {
          apply_error_with_restore(
              &seq_rec, replay.first, replay.restore
          );
      }
  }

  out->push_back(seq_rec);
  out->push_back(rep_rec);

  return replay_return.ok()
      ? sequence_identity_st
      : replay_return;
}

}  // namespace cpulp::bench
