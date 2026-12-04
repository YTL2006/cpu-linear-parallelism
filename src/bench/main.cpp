// src/bench/main.cpp — cpulp_bench CLI. Starter (WP-0, owner A).
//
// Order of operations (02 C6, 04 §1.1, 07 §5.2):
//  1. SHA-256 of /proc/self/exe (before any setup or timing; R1.1 N05).
//  2. Argument parsing; --binary-sha256 (if given) must equal the self hash.
//  3. --artifacts-root / --output-dir checks (outside the source checkout; errata C1/N02).
//  4. formal only (M1-R2 L1): cpulp_bench does NOT authorize formal runs and starts no
//     subprocess. Formal authority is run_campaign.py (scripts/formal_preflight.py once per
//     invocation) plus import_results.py. A formal session requires --formal-authorization <id>
//     issued by run_campaign.py; the id is written to the manifest and import_results.py rejects
//     formal sessions whose id has no PASS authorization record in the campaign directory. A
//     direct `--mode formal` without it is unsupported (exit 2). Fault-injection and trace builds
//     are refused at compile time.
//  5. Block call list (block_plan.hpp, M1-R1 F04): formal requires --order; the order slice is
//     validated (contiguous positions, complete multiset, no foreign IDs) before any output.
//  6. Exclusive creation of raw/, manifests/, placement/ files; block flow; manifest.
// Exit codes: 0 complete and valid; 1 invalid rows or runtime error; 2 usage / preflight
// rejection (nothing written); 77 a NOT_IMPLEMENTED stub was reached (session not_run).
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <string>
#include <vector>
#include <memory>

#include "bench/artifacts.hpp"
#include "bench/block_plan.hpp"
#include "bench/config_table.hpp"
#include "bench/json_util.hpp"
#include "bench/manifest.hpp"
#include "bench/numerical_evidence.hpp"
#include "bench/raw_writer.hpp"
#include "bench/scopes.hpp"
#include "bench/sequence.hpp"
#include "bench/sha256.hpp"
#include "bench/timing.hpp"
#include "bench/placement.hpp"
#include "core/stub_hook.hpp"
#include "cpulp/version.hpp"
#if defined(CPULP_FAULT_INJECTION)
#include "runtime/fault_injection.hpp"
#endif

#ifndef CPULP_SOURCE_DIR
#error "CPULP_SOURCE_DIR must be defined by CMake"
#endif
namespace cb = cpulp::bench;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitInvalid = 1;
constexpr int kExitUsage = 2;

struct Args {
  std::map<std::string, std::string> kv;
  bool dry_run_plan = false;
  bool has(const std::string& k) const { return kv.count(k) != 0; }
  std::string get(const std::string& k, const std::string& d = "") const {
    const auto it = kv.find(k);
    return it == kv.end() ? d : it->second;
  }
};

const char* const kValueOptions[] = {
    "--mode", "--artifacts-root", "--output-dir", "--plan", "--block", "--order", "--replicate-id",
    "--campaign-id", "--session-id", "--day-id", "--time-window-id", "--manifest-id",
    "--source-rev", "--build-variant-id", "--binary-sha256", "--e0-group-id", "--e0-report",
    "--input-seed", "--cpu-map", "--cpu-map-id", "--build-info", "--platform-json", "--order-seed",
    "--e0-inject-nonfinite", "--e0-inject-affinity-restore",
    "--formal-authorization", "--numerical-replay"};
// --dry-run-plan (no value, not allowed with formal): print the call list of the block and exit
// 0 without creating any file or calling any WP function (M1-R1 F04 test seam).

void usage() {
  std::fprintf(stderr,
               "usage: cpulp_bench --mode {e0|pilot|formal|diagnostic} --artifacts-root ABS_DIR\n"
               "         --output-dir ABS_DIR --plan TSV --block BLOCK_ID --session-id ID\n"
               "         [--campaign-id ID] [--replicate-id ID] [--order TSV] [--day-id ID]\n"
               "         [--time-window-id ID] [--manifest-id ID] [--source-rev SHA]\n"
               "         [--build-variant-id ID] [--binary-sha256 HEX] [--e0-group-id ID]\n"
               "         [--e0-report FILE] [--input-seed N] [--cpu-map 0,1,..] [--cpu-map-id ID]\n"
               "         [--build-info FILE] [--platform-json FILE] [--order-seed N]\n"
               "         [--e0-inject-nonfinite x-nan|x-inf|w-nan|w-inf]   (mode e0 only)\n"
               "         [--e0-inject-affinity-restore 1]   (mode e0, fault-injection builds only)\n"
               "         [--dry-run-plan]   (not formal; prints the call list, writes nothing)\n"
               "       formal is started by scripts/run_campaign.py only: it requires --order and the\n"
               "         --formal-authorization ID that run_campaign.py issues after its preflight\n"
               "         [--numerical-replay 1]   (diagnostic only, untimed RQ3 evidence)\n"
               "       cpulp_bench --print-self-sha256 | --version\n");
}

bool parse_args(int argc, char** argv, Args* out, std::string* err) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--dry-run-plan") {
      out->dry_run_plan = true;
      continue;
    }
    bool known = false;
    for (const char* o : kValueOptions) known = known || a == o;
    if (!known) {
      *err = "unknown option " + a;
      return false;
    }
    if (i + 1 >= argc) {
      *err = "missing value for " + a;
      return false;
    }
    out->kv[a] = argv[++i];
  }
  return true;
}

// ---- session state shared with the not-implemented hook (void stubs _Exit(77)) ----
struct SessionState {
  bool active = false;
  cb::RawWriter* writer = nullptr;
  const cb::BlockPlan* plan = nullptr;
  std::vector<cb::SampleRecord>* pending = nullptr;
  const cb::BlockInputs* inputs = nullptr;
  std::size_t current = 0;                 // index of the call (plan->calls) being run
  std::size_t first_pending_of_current = 0;
  cb::SessionContext session;
  cb::ManifestInput manifest;
  std::string manifest_path;
};
SessionState g_state;

bool check_raw_io(const cpulp::Status& st) {
    if(st.ok()) {
        return true;
    }

    std::fprintf(
        stderr,
        "cpulp_bench: raw writer failed: %s (errno=%d)\n",
        st.site != nullptr ? st.site : "unknown",
        st.sys_errno
    );

    return false;
}

bool flush_pending() {
    bool ok = true;

    for(const cb::SampleRecord& r : *g_state.pending) {
        if(!check_raw_io(g_state.writer->write(r))) {
            ok = false;
            break;
        }
    }

    g_state.pending->clear();
    return ok;
}

// One not_run / invalid row for a call that could not run. A sequence_total_v1 call is one
// sequence, so its row is sample_kind=sequence with sample_index = sequence_index (unique key).
cb::SampleRecord unrun_call_record(const cb::BlockPlan& plan, const cb::PlannedCall& call,
                                   const cb::SessionContext& s, const cb::BlockInputs* inputs,
                                   const cpulp::Status& st) {
  const cb::ConfigRow& row = plan.rows[call.row];
  cb::SampleRecord r = cb::unrun_record(row, s, inputs, call.execution_order, st);
  if (row.scope == cb::Scope::kSequenceTotalV1) {
    r.sample_kind = cb::SampleKind::kSequence;
    r.sample_index = static_cast<std::int64_t>(call.sequence_index);
  }
  return r;
}

// Finalizes the session as not_run after a NOT_IMPLEMENTED stub: rows already produced are
// kept, the current and remaining calls get not_run rows, then the manifest is written.
// (src/ never names the not-implemented enumerator directly, 07 §5.1; the CSV string is used.)
int finalize_not_run(const char* site, std::size_t from_call) {
  for (std::size_t i = from_call; i < g_state.plan->calls.size(); ++i) {
    cb::SampleRecord r = unrun_call_record(*g_state.plan, g_state.plan->calls[i], g_state.session,
                                           g_state.inputs, cpulp::Status{});
    r.error_code = "not_implemented";
    r.error_site = site != nullptr ? site : "";
    g_state.pending->push_back(r);
  }
  const bool written = flush_pending();
  const bool closed = check_raw_io(g_state.writer->close());
  const bool io_ok = written && closed;

  g_state.manifest.session = g_state.session;
  g_state.manifest.end_utc = cb::utc_now_iso8601();
  g_state.manifest.session_status = io_ok ? "not_run" : "invalid";
  g_state.manifest.exit_code = io_ok
      ? cpulp::kExitNotImplemented
      : kExitInvalid;

  g_state.active = false;

  if(!cb::write_manifest(g_state.manifest_path, g_state.manifest).ok()) {
      std::fprintf(stderr, "cpulp_bench: cannot write manifest\n");
      return kExitInvalid;
  }

  return g_state.manifest.exit_code;
}

void on_not_implemented(const char* what) noexcept {
  if (!g_state.active) return;
  try {
    // Rows of the interrupted configuration become not_run; it also gets an explicit row.
    for (std::size_t i = g_state.first_pending_of_current; i < g_state.pending->size(); ++i) {
      cb::SampleRecord& r = (*g_state.pending)[i];
      r.status = cb::RecordStatus::kNotRun;
      r.error_code = "not_implemented";
      r.error_site = what != nullptr ? what : "";
    }
    if(finalize_not_run(what, g_state.current) !=
       cpulp::kExitNotImplemented) {
        std::_Exit(kExitInvalid);
    }
  } catch (...) {
    // Nothing else can be done; the process exits 77 right after this hook.
  }
}

int run(int argc, char** argv) {
  // 1. Self hash before anything else.
  std::string self_sha, err;
  if (!cb::sha256_file_hex("/proc/self/exe", &self_sha, &err)) {
    std::fprintf(stderr, "cpulp_bench: cannot hash /proc/self/exe: %s\n", err.c_str());
    return kExitUsage;
  }
  if (argc == 2 && std::strcmp(argv[1], "--print-self-sha256") == 0) {
    std::printf("%s\n", self_sha.c_str());
    return kExitOk;
  }
  if (argc == 2 && std::strcmp(argv[1], "--version") == 0) {
    std::printf("cpulp_bench api=%s fp32=%s w8a8=%s raw=%s matrix=%s\n", cpulp::kApiContractVersion,
                cpulp::kFp32NumericalContract, cpulp::kW8A8NumericalContract,
                cpulp::kRawSchemaVersion, cpulp::kMatrixVersion);
    return kExitOk;
  }

  // 2. Arguments.
  Args args;
  if (!parse_args(argc, argv, &args, &err)) {
    std::fprintf(stderr, "cpulp_bench: %s\n", err.c_str());
    usage();
    return kExitUsage;
  }
  cb::SessionContext s;
  if (!cb::from_csv(args.get("--mode"), &s.mode)) {
    std::fprintf(stderr, "cpulp_bench: --mode must be e0|pilot|formal|diagnostic\n");
    usage();
    return kExitUsage;
  }
  for (const char* required : {"--artifacts-root", "--output-dir", "--plan", "--block", "--session-id"}) {
    if (!args.has(required)) {
      std::fprintf(stderr, "cpulp_bench: %s is required\n", required);
      return kExitUsage;
    }
  }
  if (args.has("--binary-sha256") && args.get("--binary-sha256") != self_sha) {
    std::fprintf(stderr, "cpulp_bench: REJECT binary_sha256 mismatch: self=%s expected=%s\n",
                 self_sha.c_str(), args.get("--binary-sha256").c_str());
    return kExitUsage;
  }
  cb::InjectNonFinite inject = cb::InjectNonFinite::kNone;
  if (args.has("--e0-inject-nonfinite")) {
    const std::string v = args.get("--e0-inject-nonfinite");
    if (s.mode != cb::Mode::kE0) {
      std::fprintf(stderr, "cpulp_bench: --e0-inject-nonfinite is only allowed with --mode e0\n");
      return kExitUsage;
    }
    if (v == "x-nan") inject = cb::InjectNonFinite::kXNan;
    else if (v == "x-inf") inject = cb::InjectNonFinite::kXInf;
    else if (v == "w-nan") inject = cb::InjectNonFinite::kWNan;
    else if (v == "w-inf") inject = cb::InjectNonFinite::kWInf;
    else {
      std::fprintf(stderr, "cpulp_bench: bad --e0-inject-nonfinite value\n");
      return kExitUsage;
    }
  }

  if (args.has("--e0-inject-affinity-restore")) {
    if (s.mode != cb::Mode::kE0 || args.dry_run_plan ||
        args.get("--e0-inject-affinity-restore") != "1") {
      std::fprintf(stderr,
                   "cpulp_bench: --e0-inject-affinity-restore requires mode e0, value 1, and a real run\n");
      return kExitUsage;
    }

#if !defined(CPULP_FAULT_INJECTION)
    std::fprintf(stderr,
                 "cpulp_bench: affinity restore injection requires CPULP_FAULT_INJECTION=ON\n");
    return kExitUsage;
#endif
  }

  // 3. Artifacts root and output directory (errata C1, 07 §5.2).
  std::string root_c;
  if (!cb::check_artifacts_root(args.get("--artifacts-root"), CPULP_SOURCE_DIR, &root_c, &err)) {
    std::fprintf(stderr, "cpulp_bench: REJECT %s\n", err.c_str());
    return kExitUsage;
  }
  const std::string out_dir = args.get("--output-dir");
  if (!cb::check_output_path(out_dir, root_c, CPULP_SOURCE_DIR, &err)) {
    std::fprintf(stderr, "cpulp_bench: REJECT %s\n", err.c_str());
    return kExitUsage;
  }

  s.campaign_id = args.get("--campaign-id", "adhoc");
  s.replicate_id = args.get("--replicate-id", "r0");
  s.process_block_id = args.get("--block");
  s.session_id = args.get("--session-id");
  s.day_id = args.get("--day-id");
  s.time_window_id = args.get("--time-window-id");
  s.manifest_id = args.get("--manifest-id", s.session_id);
  s.source_rev = args.get("--source-rev");
  s.build_variant_id = args.get("--build-variant-id");
  s.binary_sha256 = self_sha;
  s.e0_group_id = args.get("--e0-group-id");
  const std::string seed_text = args.get("--input-seed", "0");
  const char* seed_end = seed_text.data() + seed_text.size();

  const auto seed_result = std::from_chars(
      seed_text.data(), seed_end, s.input_seed, 10);

  if(seed_result.ec != std::errc{} ||
     seed_result.ptr != seed_end) {
      std::fprintf(stderr,
                   "cpulp_bench: REJECT invalid input seed\\n");
      return kExitUsage;
  }
  s.cpu_map_text = args.get("--cpu-map");
  s.cpu_map_id = args.get("--cpu-map-id");

  if(args.has("--numerical-replay")) {
    if(
        s.mode != cb::Mode::kDiagnostic ||
        args.get("--numerical-replay") != "1" ||
        args.dry_run_plan ||
        args.has("--formal-authorization") ||
        args.has("--order")
    ) {
        std::fprintf(
            stderr,
            "cpulp_bench: numerical replay requires diagnostic mode\n"
        );

        return kExitUsage;
    }

    for(const char* key : {
        "--campaign-id",
        "--replicate-id",
        "--input-seed",
        "--cpu-map",
        "--cpu-map-id",
        "--binary-sha256",
        "--source-rev",
        "--build-variant-id"
    }) {
        if(!args.has(key) || args.get(key).empty()) {
            std::fprintf(
                stderr,
                "cpulp_bench: numerical replay requires %s\n",
                key
            );

            return kExitUsage;
        }
    }
  }

  // 4./5. Plan, order and formal argument checks — all before any file is created.
  const bool formal = s.mode == cb::Mode::kFormal;
  std::vector<std::string> reasons;
  if (formal && args.dry_run_plan) reasons.push_back("--dry-run-plan is not allowed with --mode formal");
#if defined(CPULP_FAULT_INJECTION)
  if (formal) reasons.push_back("binary built with CPULP_FAULT_INJECTION=ON");
#endif
#if defined(CPULP_ENABLE_TRACE)
  if (formal) reasons.push_back("binary built with CPULP_ENABLE_TRACE=ON");
#endif
  if (formal) {
    if (!args.has("--formal-authorization"))
      reasons.push_back("direct --mode formal is unsupported: start formal sessions with scripts/run_campaign.py "
                        "(--formal-authorization is required)");
    for (const char* need : {"--order", "--campaign-id"}) {
      if (!args.has(need)) reasons.push_back(std::string(need) + " is required in formal mode");
    }
  }
  std::vector<cb::ConfigRow> all;
  const cpulp::Status ls = cb::load_config_table(args.get("--plan").c_str(), &all);
  if (!ls.ok()) {
    std::fprintf(stderr, "cpulp_bench: REJECT cannot load plan: %s\n", ls.site);
    return kExitUsage;
  }
  std::string plan_sha;
  if (!cb::sha256_file_hex(args.get("--plan"), &plan_sha, &err)) {
    std::fprintf(stderr, "cpulp_bench: REJECT cannot hash plan: %s\n", err.c_str());
    return kExitUsage;
  }
  // The order text is read once; the same bytes are hashed, validated and executed.
  cb::BlockPlan plan;
  std::string order_text, order_sha;
  if (args.has("--order")) {
    if (!cb::read_text_file(args.get("--order"), &order_text, &err)) {
      std::fprintf(stderr, "cpulp_bench: REJECT cannot read order: %s\n", err.c_str());
      return kExitUsage;
    }
    order_sha = cb::sha256_hex(order_text.data(), order_text.size());
    if (!cb::ordered_block_plan(all, order_text, s.replicate_id, s.process_block_id, &plan, &err)) {
      std::fprintf(stderr, "cpulp_bench: REJECT %s\n", err.c_str());
      return kExitUsage;
    }
  } else if (!formal) {
    if (!cb::default_block_plan(all, s.process_block_id, &plan, &err)) {
      std::fprintf(stderr, "cpulp_bench: REJECT %s\n", err.c_str());
      return kExitUsage;
    }
  }
  if (!reasons.empty()) {
    for (const std::string& r : reasons) std::fprintf(stderr, "cpulp_bench: REJECT formal: %s\n", r.c_str());
    return kExitUsage;
  }
  if (args.dry_run_plan) {
    std::printf("order_source\t%s\nreplicate\t%s\nblock\t%s\ncalls\t%zu\n", plan.order_source.c_str(),
                s.replicate_id.c_str(), s.process_block_id.c_str(), plan.calls.size());
    for (const cb::PlannedCall& c : plan.calls) {
      const cb::ConfigRow& row = plan.rows[c.row];
      std::printf("call\t%lld\t%s\t%s\t%u\n", static_cast<long long>(c.execution_order),
                  row.scope == cb::Scope::kSequenceTotalV1 ? "run_sequence_cell" : "run_config",
                  row.config_id.c_str(), c.sequence_index);
    }
    return kExitOk;
  }
  const std::vector<cb::ConfigRow>& rows = plan.rows;

  if(args.has("--numerical-replay")) {
      cpulp::Status st = cpulp::parse_cpu_map(
          s.cpu_map_text.c_str(), &s.cpu_map
      );

      if(!st.ok()) {
          std::fprintf(
              stderr,
              "cpulp_bench: invalid replay CPU map\n"
          );

          return kExitUsage;
      }

      if(!cb::make_dirs(out_dir, &err)) {
          std::fprintf(
              stderr, "cpulp_bench: %s\n", err.c_str()
          );

          return kExitUsage;
      }

      st = cb::run_numerical_replay(
          rows,
          s,
          plan_sha,
          out_dir + "/numerical_evidence.json"
      );

      if(!st.ok()) {
          std::fprintf(
              stderr,
              "cpulp_bench: numerical replay failed: %s (%s)\n",
              cpulp::to_string(st.code),
              st.site != nullptr ? st.site : "unknown"
          );

          return cb::is_not_implemented(st)
              ? cpulp::kExitNotImplemented
              : kExitInvalid;
      }

      std::printf("NUMERICAL_REPLAY_PASS\n");

      return kExitOk;
  }

  // 6. Output files (exclusive creation).
  for (const char* sub : {"raw", "manifests", "placement"}) {
    if (!cb::make_dirs(out_dir + "/" + sub, &err)) {
      std::fprintf(stderr, "cpulp_bench: %s\n", err.c_str());
      return kExitUsage;
    }
  }
  const std::string raw_path = out_dir + "/raw/" + s.session_id + ".csv";
  const std::string placement_path = out_dir + "/placement/" + s.session_id + ".jsonl";
  cb::RawWriter writer;
  const cpulp::Status raw_open = writer.open(raw_path.c_str(), s);

  if(!raw_open.ok()) {
      check_raw_io(raw_open);
      std::fprintf(stderr, "cpulp_bench: REJECT cannot create %s exclusively (exists?)\n",
                   raw_path.c_str());

      return raw_open.code == cpulp::ErrorCode::kInvalidArgument
          ? kExitUsage
          : kExitInvalid;
  }
  std::unique_ptr<std::FILE, decltype(&std::fclose)> placement_file( std::fopen(placement_path.c_str(), "wx"), &std::fclose);

  if (!placement_file) {
    std::fprintf(
        stderr,
        "cpulp_bench: cannot create %s exclusively\n",
        placement_path.c_str());

    return kExitUsage;
  }   // WP-C1/C2 add CallerPlacement / WorkerAffinityReport records

  std::vector<cb::SampleRecord> pending;
  cb::BlockInputs inputs;
  g_state.writer = &writer;
  g_state.plan = &plan;
  g_state.pending = &pending;
  g_state.inputs = &inputs;
  g_state.session = s;
  g_state.manifest_path = out_dir + "/manifests/" + s.session_id + ".json";
  cb::ManifestInput& mi = g_state.manifest;
  mi.start_utc = cb::utc_now_iso8601();
  mi.clock_period_ns = cb::clock_period_ns();
  mi.clock_min_delta_ns = cb::min_observed_delta_ns(10000);
  mi.order_seed = args.get("--order-seed");
  mi.formal_authorization_id = args.get("--formal-authorization");
  if (args.has("--build-info")) (void)cb::read_text_file(args.get("--build-info"), &mi.build_info_json, &err);
  if (args.has("--platform-json")) (void)cb::read_text_file(args.get("--platform-json"), &mi.platform_json, &err);
  mi.matrix_sha256 = plan_sha;
  mi.order_sha256 = order_sha;
  if (order_sha.empty())
    mi.unknowns.emplace_back("execution_order",
                             "no --order: default plan order (non-formal free order, not block-balanced, 04 §3.5)");
  if (mi.build_info_json.empty()) mi.unknowns.emplace_back("build", "--build-info not provided");
  if (mi.platform_json.empty()) mi.unknowns.emplace_back("platform", "--platform-json not provided (capture_platform.py)");
  if (s.day_id.empty()) mi.unknowns.emplace_back("time.day_id", "not provided by run_campaign.py");
  if (s.time_window_id.empty()) mi.unknowns.emplace_back("time.time_window_id", "time windows not defined yet (DF-09)");
  g_state.active = true;
  cpulp::detail::set_not_implemented_hook(&on_not_implemented);

  // CPU map (WP-C1 parser).
  cpulp::Status st = cpulp::parse_cpu_map(s.cpu_map_text.c_str(), &s.cpu_map);
  g_state.session = s;
  bool any_invalid = false;
  if (st.ok()) {
    st = cb::prepare_block(rows, s, inject, &inputs);
  }
  if (!st.ok()) {
    if (cb::is_not_implemented(st)) {
      return finalize_not_run(st.site, 0);
    }
    // Block-level failure (e.g. kNonFiniteInput, 03 §5): every configuration invalid, no timing.
    for (const cb::PlannedCall& call : plan.calls)
      pending.push_back(unrun_call_record(plan, call, s, &inputs, st));
    any_invalid = true;
  } else {
  #if defined(CPULP_FAULT_INJECTION)
    if (args.has("--e0-inject-affinity-restore")) {
      cpulp::testing::FaultPlan fault{};
      fault.fail_caller_restore = true;
      cpulp::testing::set_fault_plan(fault);
    }
  #endif
    // Exactly one WP call per planned call (M1-R1 F04): no second loop over row.timed.
    for (std::size_t i = 0; i < plan.calls.size(); ++i) {
      g_state.current = i;
      g_state.first_pending_of_current = pending.size();
      const cb::PlannedCall& call = plan.calls[i];
      const cb::ConfigRow& row = rows[call.row];
            cb::PlacementEvidence evidence{};

      const bool is_sequence =
          row.scope == cb::Scope::kSequenceTotalV1;

      const cpulp::Status cs =
          is_sequence
              ? cb::run_sequence_cell(
                    row,
                    s,
                    inputs,
                    call.sequence_index,
                    call.execution_order,
                    &pending,
                    &evidence)
              : cb::run_config(
                    row,
                    s,
                    inputs,
                    call.execution_order,
                    &pending,
                    &evidence);

      // Both main-matrix configurations and E2a sequences
      // emit placement evidence outside their timed intervals.
      const cpulp::Status placement_st = cb::write_placement(
          placement_file.get(),
          row,
          s,
          call.execution_order,
          evidence);

      bool restore_failed = cs.code == cpulp::ErrorCode::kAffinityRestoreFailed;

      const char* restore_code = cpulp::to_string(cpulp::ErrorCode::kAffinityRestoreFailed);

      for(std::size_t j = g_state.first_pending_of_current; j < pending.size(); ++j) {
        if(pending[j].error_code == restore_code) {
          restore_failed = true;
          break;
        }
      }
      if(restore_failed) {
        any_invalid = true;

        for(std::size_t j = i + 1; j < plan.calls.size(); ++j) {
          cb::SampleRecord r = unrun_call_record(
              plan, plan.calls[j], s, &inputs, cpulp::Status{}
          );

          r.status = cb::RecordStatus::kNotRun;
          r.error_code = restore_code;
          r.error_site = "session.aborted_after_affinity_restore_failure";

          pending.push_back(r);
        }

        break;
      }

      // W7: a session with missing placement evidence
      // must not be accepted as a complete measurement.
      if (!placement_st.ok()) {
        any_invalid = true;

        const char* code =
            cpulp::to_string(placement_st.code);

        const char* site =
            placement_st.site != nullptr
                ? placement_st.site
                : "";

        std::fprintf(
            stderr,
            "cpulp_bench: placement sidecar failed: %s\n",
            site);

        // Invalidate the current configuration.
        for (std::size_t j =
                 g_state.first_pending_of_current;
             j < pending.size();
             ++j) {
          cb::SampleRecord& r = pending[j];

          r.status = cb::RecordStatus::kInvalid;

          if (r.error_code == "ok") {
            r.error_code = code;
            r.error_site = site;
            r.sys_errno = placement_st.sys_errno;
          } else {
            r.error_site += ";";
            r.error_site += code;
            r.error_site += ":";
            r.error_site += site;
          }
        }

        // Remaining configurations are not executed.
        for (std::size_t j = i + 1;
             j < plan.calls.size();
             ++j) {
          cb::SampleRecord r =
              unrun_call_record(
                  plan,
                  plan.calls[j],
                  s,
                  &inputs,
                  cpulp::Status{});

          r.status = cb::RecordStatus::kNotRun;
          r.error_code = code;
          r.error_site =
              "session.aborted_after_placement_write_failure";

          pending.push_back(r);
        }

        break;
      }

      if (cb::is_not_implemented(cs)) {
        if (pending.size() == g_state.first_pending_of_current)
          pending.push_back(unrun_call_record(plan, call, s, &inputs, cs));
        return finalize_not_run(cs.site, i + 1);
      }
      if (!cs.ok()) any_invalid = true;
    }
    #if defined(CPULP_FAULT_INJECTION)
      if (args.has("--e0-inject-affinity-restore")) {
        cpulp::testing::clear_fault_plan();
      }
    #endif
    // 04 §2.4: verify block input immutability even after a session abort.
    const cpulp::Status vb = cb::verify_block_inputs(inputs);
    if (!vb.ok()) {
      const char* code = cpulp::to_string(vb.code);
      const char* site = vb.site != nullptr ? vb.site : "";

      for (cb::SampleRecord& r : pending) {
        // Calls skipped after an affinity restore failure contain no measurements.
        if (r.status == cb::RecordStatus::kNotRun &&
            r.error_site == "session.aborted_after_affinity_restore_failure") {
          continue;
        }

        r.status = cb::RecordStatus::kInvalid;

        if (r.error_code == "ok") {
          r.error_code = code;
          r.error_site = site;
          r.sys_errno = vb.sys_errno;
        } else {
          // Preserve the original failure and append the block-level error.
          if (!r.error_site.empty()) {
            r.error_site += ";";
          }

          r.error_site += code;
          r.error_site += ":";
          r.error_site += site;
        }
      }

      any_invalid = true;
    }
  }
  if(!flush_pending()) {
      any_invalid = true;
  }

  if(!check_raw_io(writer.close())) {
      any_invalid = true;
  }

  if (std::fclose(placement_file.release()) != 0) {
    std::fprintf(
        stderr,
        "cpulp_bench: cannot close placement sidecar\n");

    any_invalid = true;
  }

  g_state.active = false;
  mi.session = g_state.session;
  mi.end_utc = cb::utc_now_iso8601();
  mi.session_status = any_invalid ? "invalid" : "complete";
  mi.exit_code = any_invalid ? kExitInvalid : kExitOk;
  if (!cb::write_manifest(g_state.manifest_path, mi).ok()) {
    std::fprintf(stderr, "cpulp_bench: cannot write manifest\n");
    return kExitInvalid;
  }
  return mi.exit_code;
}

}  // namespace

int main(int argc, char** argv) {
  // bench code may throw (std::bad_alloc etc.); exceptions are caught only here (02 C6).
  try {
    return run(argc, argv);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "cpulp_bench: fatal exception: %s\n", e.what());
  } catch (...) {
    std::fprintf(stderr, "cpulp_bench: fatal unknown exception\n");
  }
  return kExitInvalid;
}
