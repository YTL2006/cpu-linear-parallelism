// src/bench/scopes.cpp — Starter (WP-0, owner A). Scope flow skeleton (06 WP-0): it calls the
// WP functions in the 04 §2.3 order. At the skeleton stage the first WP call returns
// NOT_IMPLEMENTED (or exits 77), so this flow is compiled but UNVERIFIED end to end.
#include "bench/scopes.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>

#include "bench/inputs.hpp"
#include "bench/timing.hpp"
#include "bench/cleanup_guard.hpp"
#include "cpulp/executor.hpp"
#include "cpulp/kernel_fp32.hpp"
#include "cpulp/kernel_i8.hpp"
#include "cpulp/linear_operator.hpp"
#include "cpulp/version.hpp"
#include "core/trace.hpp"

namespace cpulp::bench {

bool is_not_implemented(const Status& st) noexcept {
  return std::strcmp(to_string(st.code), "not_implemented") == 0;
}

namespace {

void set_error(SampleRecord* r, const Status& st) {
  r->error_code = to_string(st.code);
  r->error_site = st.site != nullptr ? st.site : "";
  r->sys_errno = st.sys_errno;
}

RecordStatus status_for(const Status& st) {
  if (st.ok()) return RecordStatus::kValid;
  return is_not_implemented(st) ? RecordStatus::kNotRun : RecordStatus::kInvalid;
}

SampleRecord component_row(const SampleRecord& base, SetupComponent c, std::int64_t elapsed,
                           const Status& st, std::int64_t index) {
  SampleRecord r = base;
  r.sample_kind = SampleKind::kSetupComponent;
  r.component = to_csv(c);
  r.sample_index = index;
  r.elapsed_ns = st.ok() ? elapsed : -1;
  r.status = status_for(st);
  set_error(&r, st);
  return r;
}

void fill_exec(SampleRecord* r, const OperatorCallInfo& info, DType dtype) {
  r->active_p = static_cast<std::int64_t>(info.exec.active_p);
  r->threads_created = static_cast<std::int64_t>(info.exec.threads_created);
  r->threads_joined = static_cast<std::int64_t>(info.exec.threads_joined);
  r->generation = static_cast<std::int64_t>(info.exec.generation);
  if (dtype == DType::kW8A8) r->scale_x = hexfloat(info.scale_x);
}

}  // namespace

SampleRecord base_record(const ConfigRow& row, const SessionContext& session,
                         const BlockInputs* inputs, std::int64_t execution_order) {
  SampleRecord r;
  r.config_id = row.config_id;
  r.experiments = row.experiments;
  r.family = row.family;
  r.m = static_cast<std::int64_t>(row.shape.m);
  r.k = static_cast<std::int64_t>(row.shape.k);
  r.n = static_cast<std::int64_t>(row.shape.n);
  r.ldx = r.k;   // formal runs are contiguous (D-27)
  r.ldw = r.n;
  r.ldy = r.n;
  r.dtype = to_csv(row.dtype);
  r.numerical_contract = row.dtype == DType::kFp32 ? kFp32NumericalContract : kW8A8NumericalContract;
  r.kernel_id = row.dtype == DType::kFp32 ? kFp32KernelId : kI8KernelId;
  r.executor = to_csv(row.executor);
  r.partition = to_csv(row.partition);
  r.requested_p = static_cast<std::int64_t>(row.requested_p);
  r.capacity = static_cast<std::int64_t>(row.requested_p);
  r.cpu_map_id = session.cpu_map_id;
  r.scope = to_csv(row.scope);
  r.execution_order = execution_order;
  r.sequence_r = static_cast<std::int64_t>(row.sequence_r);
  r.input_seed = std::to_string(session.input_seed);
  if (inputs != nullptr && inputs->ready) {
    r.x_hash = hex64(inputs->x_hash);
    r.w_hash = hex64(inputs->w_hash);
  }
  return r;
}

SampleRecord unrun_record(const ConfigRow& row, const SessionContext& session,
                          const BlockInputs* inputs, std::int64_t execution_order,
                          const Status& st) {
  SampleRecord r = base_record(row, session, inputs, execution_order);
  r.sample_kind = SampleKind::kValidationPre;
  r.correctness = Correctness::kNotChecked;
  r.status = st.ok() ? RecordStatus::kNotRun : status_for(st);
  set_error(&r, st);
  return r;
}

Status prepare_block(const std::vector<ConfigRow>& rows, const SessionContext& session,
                     InjectNonFinite inject, BlockInputs* in) {
  if (rows.empty()) return Status{ErrorCode::kInvalidArgument, 0, "prepare_block.empty"};
  in->family = rows.front().family;
  in->shape = rows.front().shape;
  bool any_fp32 = false, any_w8a8 = false;
  for (const ConfigRow& r : rows) {
    if (r.family != in->family || r.shape.m != in->shape.m || r.shape.k != in->shape.k ||
        r.shape.n != in->shape.n)
      return Status{ErrorCode::kInvalidArgument, 0, "prepare_block.mixed_shapes"};
    (r.dtype == DType::kFp32 ? any_fp32 : any_w8a8) = true;
  }
  const Shape& s = in->shape;
  Status st = Matrix<float>::allocate(s.m, s.k, s.k, &in->x);
  if (!st.ok()) return st;
  st = Matrix<float>::allocate(s.k, s.n, s.n, &in->w);
  if (!st.ok()) return st;
  const F32View xv = in->x.view();
  const F32View wv = in->w.view();
  fill_uniform(xv.data, s.m, s.k, s.k, derive_seed(
      session.input_seed, session.campaign_id,
      session.replicate_id, in->family, s.m, "X"));
  fill_uniform(wv.data, s.k, s.n, s.n, derive_seed(
      session.input_seed, session.campaign_id,
      session.replicate_id, in->family, s.m, "W"));
  switch (inject) {
    case InjectNonFinite::kXNan: xv.data[0] = std::numeric_limits<float>::quiet_NaN(); break;
    case InjectNonFinite::kXInf: xv.data[0] = std::numeric_limits<float>::infinity(); break;
    case InjectNonFinite::kWNan: wv.data[0] = std::numeric_limits<float>::quiet_NaN(); break;
    case InjectNonFinite::kWInf: wv.data[0] = std::numeric_limits<float>::infinity(); break;
    case InjectNonFinite::kNone: break;
  }
  st = validate_finite(as_const(xv));
  if (!st.ok()) return st;
  st = validate_finite(as_const(wv));
  if (!st.ok()) return st;
  in->x_hash = fnv1a64_logical(xv.data, sizeof(float), s.m, s.k, s.k);
  in->w_hash = fnv1a64_logical(wv.data, sizeof(float), s.k, s.n, s.n);
  in->ready = true;
  if (any_fp32) {
    st = build_fp32_reference(as_const(xv), as_const(wv), &in->ref);
    if (!st.ok()) return st;
  }
  if (any_w8a8) {
    st = build_w8a8_reference(as_const(xv), as_const(wv), &in->ref);
    if (!st.ok()) return st;
  }
  return Status{};
}

Status verify_block_inputs(const BlockInputs& in) {
  if (!in.ready) return Status{};
  const Shape& s = in.shape;
  const ConstF32View xv = in.x.view();
  const ConstF32View wv = in.w.view();
  if (fnv1a64_logical(xv.data, sizeof(float), s.m, s.k, s.k) != in.x_hash ||
      fnv1a64_logical(wv.data, sizeof(float), s.k, s.n, s.n) != in.w_hash)
    return Status{ErrorCode::kValidationFailed, 0, "block.input_hash_changed"};
  return Status{};
}

Status run_config(const ConfigRow& row, const SessionContext& session, const BlockInputs& in,
                  std::int64_t execution_order, std::vector<SampleRecord>* out, PlacementEvidence* evidence) {
  if (evidence != nullptr) {
    *evidence = PlacementEvidence{};

    if (session.cpu_map.size > 0) {
      evidence->caller_requested_cpu =
          session.cpu_map.cpu[0];
    }
  }
  if (row.scope != Scope::kOperatorPreallocatedV1 && row.scope != Scope::kComputePrequantizedV1)
    return Status{ErrorCode::kInvalidArgument, 0, "run_config.scope"};
  const std::size_t first_row = out->size();
  const bool w8 = row.dtype == DType::kW8A8;
  const bool op_scope = row.scope == Scope::kOperatorPreallocatedV1;
  const Shape& s = in.shape;
  SampleRecord base = base_record(row, session, &in, execution_order);
  Status first;
  auto note = [&first](const Status& st) {
    if (first.ok() && !st.ok()) first = st;
  };

  struct Buffers {
    Matrix<float> y;
    W8A8Workspace ws;
    W8A8PreparedWeights pw;
  };
  CallerPlacement placement;
  std::unique_ptr<Executor> executor;
  auto buf = std::make_unique<Buffers>();
  PartitionPlan plan;

  CleanupGuard<Buffers> cleanup{placement, executor, buf};

  // ---- setup_v1 components (04 §2.5) ----
  // W4: capture lightweight observations during setup.
  // Materialize SampleRecords only after the setup timer ends.
  struct SetupObservation {
    SetupComponent component;
    std::int64_t elapsed;
    Status status;
  };

  SetupObservation observations[5]{};
  std::size_t observed_count = 0;
	bool have_prepared_weights = false;

  auto remember_setup = [&](SetupComponent component,
                            std::int64_t elapsed,
                            const Status& status) {
    observations[observed_count++] = {
        component,
        elapsed,
        status
    };

    note(status);
  };

  const std::int64_t setup_t0 = now_ns();

  std::int64_t t0 = setup_t0;

  // S0: caller affinity.
  Status st = placement.acquire(
      session.cpu_map,
      row.requested_p);

  std::int64_t t1 = now_ns();

  remember_setup(
      SetupComponent::kCallerAffinity,
      t1 - t0,
      st);

  // S1: allocation and first-touch.
  if (first.ok()) {
    t0 = now_ns();

    st = Matrix<float>::allocate(
        s.m, s.n, s.n, &buf->y);

    if (st.ok()) {
      zero_logical(buf->y.view());
    }

    if (st.ok() && w8) {
      st = make_w8a8_workspace(s, &buf->ws);
    }

    t1 = now_ns();

    remember_setup(
        SetupComponent::kAllocFirstTouch,
        t1 - t0,
        st);
  }

  // S2: weight preparation.
  if (first.ok()) {
    t0 = now_ns();

    st = Status{};

    if (w8) {
      st = prepare_w8a8_weights(
          as_const(in.w.view()),
          &buf->pw);

      if (st.ok()) {
        buf->pw.w_hash = in.w_hash;
				have_prepared_weights = true;
      }
    }

    t1 = now_ns();

    remember_setup(
        SetupComponent::kWeightPrep,
        w8 ? t1 - t0 : 0,
        st);
  }

  // S3: partition plan.
  if (first.ok()) {
    t0 = now_ns();

    st = make_plan(
        s,
        row.partition,
        row.requested_p,
        &plan);

    if (st.ok()) {
      st = validate_plan(plan);
    }

    t1 = now_ns();

    remember_setup(
        SetupComponent::kPlan,
        t1 - t0,
        st);
  }

  // S4: executor creation and start.
  if (first.ok()) {
    t0 = now_ns();

    st = make_executor(
        ExecutorConfig{
            row.executor,
            row.requested_p,
            AffinityPolicy::kPinAndVerify
        },
        &executor);

    if (st.ok()) {
      st = executor->start(placement);
    }

    t1 = now_ns();

    remember_setup(
        SetupComponent::kExecutorStart,
        t1 - t0,
        st);
  }

  // The final component's end timestamp is the setup endpoint.
  // No SampleRecord construction or vector insertion is timed.
  const std::int64_t setup_elapsed =
      first.ok() ? t1 - setup_t0 : -1;
    // W7: snapshot placement after the setup timer.
  if (evidence != nullptr) {
    evidence->acquire_status =
        observations[0].status;

    if (placement.acquired()) {
      evidence->original_allowed =
          placement.original_allowed();

      evidence->caller_observed_cpu =
          placement.caller_observed_cpu();
    }

    for (std::size_t i = 0;
         i < observed_count;
         ++i) {
      const SetupObservation& obs =
          observations[i];

      if (obs.component ==
          SetupComponent::kExecutorStart) {
        evidence->start_status = obs.status;

        if (obs.status.ok() && executor) {
          evidence->start_report =
              executor->worker_affinity_report();
        }
      }
    }
  }
	// W5: hash prepared INT8 weights once, outside all timers.
	if (have_prepared_weights) {
			const ConstI8View wqv = as_const(buf->pw.wq.view());

			base.wq_hash = hex64(fnv1a64_logical(
							wqv.data,
							sizeof(std::int8_t),
							wqv.rows,
							wqv.cols,
							wqv.ld));
	}

  // ---- materialize setup records (untimed) ----
  for (std::size_t i = 0; i < observed_count; ++i) {
    const SetupObservation& obs = observations[i];

    SampleRecord r = component_row(
        base,
        obs.component,
        obs.elapsed,
        obs.status,
        0);

    if (!w8 &&
        obs.component == SetupComponent::kWeightPrep) {
      r.error_site = "not_applicable";
    }

    out->push_back(r);
  }

  {
    SampleRecord r = base;

    r.sample_kind = SampleKind::kSetupTotal;
    r.elapsed_ns = setup_elapsed;
    r.status = status_for(first);

    set_error(&r, first);

    out->push_back(r);
  }

  // ---- calls ----
  if (first.ok()) {
    const ConstF32View xv = in.x.view();
    const ConstF32View wv = in.w.view();
    Fp32RegionArgs fargs{xv, wv, buf->y.view()};
    I8RegionArgs iargs{as_const(buf->ws.xq.view()), as_const(buf->pw.wq.view()), buf->ws.acc.view()};
    const ComputeJob job = w8 ? make_i8_job(&iargs, &plan) : make_fp32_job(&fargs, &plan);
    const char* wait_policy = executor->wait_policy();
    const char* sync_impl = executor->sync_impl_id();

    // One call of the configured scope.
    auto call = [&](OperatorCallInfo* info,
                    std::int64_t* elapsed) -> Status {
    Status cs;

    if (op_scope) {
        CPULP_TRACE("timer_start");
        const std::int64_t a = now_ns();

        cs = w8 ? linear_w8a8(
                    xv,
                    buf->pw,
                    buf->y.view(),
                    buf->ws,
                    plan,
                    *executor,
                    info)
                : linear_fp32(
                    xv,
                    wv,
                    buf->y.view(),
                    plan,
                    *executor,
                    info);

        *elapsed = now_ns() - a;
        CPULP_TRACE("timer_end");

        return cs;
    }

    // Compute preparation is outside the timer (D-39).
    cs = w8 ? prepare_compute_w8a8(
                    xv,
                    buf->pw,
                    buf->ws,
                    &info->scale_x)
            : prepare_compute_fp32(buf->y.view());

    if (!cs.ok()) return cs;

    CPULP_TRACE("timer_start");
    const std::int64_t a = now_ns();

    cs = executor->run(job, &info->exec);

    *elapsed = now_ns() - a;
    CPULP_TRACE("timer_end");

    return cs;
    };

		    // W7: snapshot the report immediately after each call.
    auto call_with_placement = [&](
        SampleKind kind,
        std::int64_t index,
        OperatorCallInfo* info,
        std::int64_t* elapsed) -> Status {

      const Status cs = call(info, elapsed);

      if (evidence != nullptr &&
          row.executor == ExecutorKind::kSpawn) {
        SpawnCallPlacement snapshot{};

        snapshot.sample_kind = kind;
        snapshot.sample_index = index;
        snapshot.active_p = plan.active_p;
        snapshot.status = cs;

        if (cs.ok()) {
          snapshot.report =
              executor->worker_affinity_report();
        }

        evidence->spawn_calls.push_back(snapshot);
      }

      return cs;
    };

    auto validate = [&](const OperatorCallInfo& info,
                    std::uint64_t* checksum) -> Status {
			Status cs;

			// FP32: finite checks and tolerance before checksum.
			if (!w8) {
					const ConstF32View yv = as_const(buf->y.view());

					cs = check_fp32_output(yv, in.ref);
					if (!cs.ok()) return cs;

					*checksum = checksum_f32(yv);
					return Status{};
			}

			// W8A8: validate the output of the configured scope.
			if (op_scope) {
					cs = check_w8a8_operator(
							as_const(buf->y.view()),
							info.scale_x,
							in.ref);

					if (!cs.ok()) return cs;

					cs = check_quantized_input(
							as_const(buf->ws.xq.view()),
							info.scale_x,
							in.ref);

					if (!cs.ok()) return cs;
			} else {
					cs = check_w8a8_compute(
							as_const(buf->ws.acc.view()),
							in.ref);

					if (!cs.ok()) return cs;
			}

			// Prepared weights must match the independent reference.
			cs = check_prepared_weights(
					as_const(buf->pw.wq.view()),
					buf->pw.scale_w,
					in.ref);

			if (!cs.ok()) return cs;

			// Compute the checksum only after validation succeeds.
			if (op_scope) {
					*checksum = checksum_f32(
							as_const(buf->y.view()));
			} else {
					*checksum = checksum_i32(
							as_const(buf->ws.acc.view()));
			}

			return Status{};
		};
    auto record = [&](SampleKind kind, std::int64_t index, const OperatorCallInfo& info,
                      std::int64_t elapsed, const Status& cs) {
      SampleRecord r = base;
      r.sample_kind = kind;
      r.sample_index = index;
      r.wait_policy = wait_policy;
      r.sync_impl_id = sync_impl;
      r.elapsed_ns = cs.ok() ? elapsed : -1;
      r.status = status_for(cs);
      if (w8) r.scale_w = hexfloat(buf->pw.scale_w);
      fill_exec(&r, info, row.dtype);
      set_error(&r, cs);
      return r;
    };

    std::uint64_t checksum_pre = 0;
    {  // validation_pre (untimed)
      OperatorCallInfo info;
      std::int64_t elapsed = 0;
      Status cs = call_with_placement(SampleKind::kValidationPre, 0, &info, &elapsed);
      std::uint64_t checksum = 0;
      if (cs.ok()) cs = validate(info, &checksum);
      checksum_pre = checksum;
      SampleRecord r = record(SampleKind::kValidationPre, 0, info, elapsed, cs);
      r.elapsed_ns = -1;   // validation rows carry no timing (04 §5.2)
      r.checksum = cs.ok() ? hex64(checksum) : "";
      r.correctness = cs.ok() ? Correctness::kPass : Correctness::kFail;
      out->push_back(r);
      note(cs);
    }
    for (int phase = 0; phase < 2 && first.ok(); ++phase) {          // warmups, then timed
      const SampleKind kind = phase == 0 ? SampleKind::kWarmup : SampleKind::kTimed;
      const int count = phase == 0 ? row.warmups : row.timed;
      for (int i = 0; i < count && first.ok(); ++i) {
        OperatorCallInfo info;
        std::int64_t elapsed = 0;
        const Status cs = call_with_placement(kind, i, &info, &elapsed);
        out->push_back(record(kind, i, info, elapsed, cs));
        note(cs);
      }
    }
    if (first.ok()) {  // validation_post (untimed)
			OperatorCallInfo info;
			std::int64_t elapsed = 0;

			Status cs = call_with_placement(SampleKind::kValidationPost, 0, &info, &elapsed);

			std::uint64_t checksum = 0;

			if (cs.ok()) cs = validate(info, &checksum);

			const bool validated = cs.ok();

			if (validated && checksum != checksum_pre) {
				cs = Status{
						ErrorCode::kValidationFailed,
						0,
						"validation.checksum_pre_post"
				};
			}

			SampleRecord r = record(
					SampleKind::kValidationPost,
					0,
					info,
					elapsed,
					cs);

			r.elapsed_ns = -1;
			r.checksum = validated ? hex64(checksum) : "";
			r.correctness = cs.ok()
													? Correctness::kPass
													: Correctness::kFail;

			out->push_back(r);
			note(cs);
		}
  }

  // ---- teardown_v1: T1 stop -> T2 release resources -> T3 placement.release (04 §2.3) ----
  const bool was_acquired = placement.acquired();

  t0 = now_ns();
  const Status td = cleanup.finish();
  t1 = now_ns();

  if (evidence != nullptr && was_acquired) {
    evidence->release_status = td;
  }
  {
    SampleRecord r = base;
    r.sample_kind = SampleKind::kTeardown;
    r.elapsed_ns = td.ok() ? t1 - t0 : -1;
    r.status = status_for(td);
    set_error(&r, td);
    out->push_back(r);
  }
  const bool restore_failed =
      td.code == ErrorCode::kAffinityRestoreFailed;

  // A real affinity restore failure takes precedence over a stub.
  if (restore_failed && (first.ok() || is_not_implemented(first))) {
    first = td;
  } else {
    note(td);
  }

  // 04 §2.7: any failure marks every sample of this configuration invalid (kept, not deleted).
  // A NOT_IMPLEMENTED stub marks them not_run only when no restore failure occurred.
  if (!first.ok()) {
    for (std::size_t i = first_row; i < out->size(); ++i) {
      SampleRecord& r = (*out)[i];

      r.status = is_not_implemented(first)
                     ? RecordStatus::kNotRun
                     : RecordStatus::kInvalid;

      if (r.error_code == "ok") {
        set_error(&r, first);
      }
    }
  }

  // Runner W1 must observe affinity restore failures even if an earlier step failed.
  return restore_failed ? td : first;
}

}  // namespace cpulp::bench
