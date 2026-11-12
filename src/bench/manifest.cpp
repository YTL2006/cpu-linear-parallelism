// src/bench/manifest.cpp — Starter (WP-0, owner A). Implemented infrastructure.
// Values that cannot be obtained are written as null and explained in "unknowns" (04 §5.3).
#include "bench/manifest.hpp"

#include <cstdio>
#include <ctime>

#include "bench/json_util.hpp"
#include "cpulp/version.hpp"

namespace cpulp::bench {
namespace {

std::string q(const std::string& s) { return json_quote(s); }
std::string q_or_null(const std::string& s) { return s.empty() ? "null" : json_quote(s); }

// Copies a field from build_info.json if present, else null.
std::string from_build(const JsonValue* bi, const char* dotted) {
  if (bi == nullptr) return "null";
  const JsonValue* v = bi->path(dotted);
  if (v == nullptr) return "null";
  switch (v->type) {
    case JsonValue::Type::kString: return q(v->text);
    case JsonValue::Type::kNumber: return v->text;
    case JsonValue::Type::kBool: return v->boolean ? "true" : "false";
    default: return "null";
  }
}

}  // namespace

std::string utc_now_iso8601() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  gmtime_r(&t, &tm);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

Status write_manifest(const std::string& path, const ManifestInput& in) {
  JsonValue bi;
  const JsonValue* bip = nullptr;
  std::string err;
  if (!in.build_info_json.empty() && parse_json(in.build_info_json, &bi, &err)) bip = &bi;

  const SessionContext& s = in.session;
  std::string o;
  o += "{\n";
  o += "  \"schema_version\": \"manifest_v1\",\n";
  o += "  \"session_id\": " + q(s.session_id) + ", \"campaign_id\": " + q(s.campaign_id) +
       ", \"mode\": " + q(to_csv(s.mode)) + ",\n";
  o += "  \"session_status\": " + q(in.session_status) + ", \"exit_code\": " + std::to_string(in.exit_code) + ",\n";
  // M1-R2 L1: cpulp_bench never certifies formal status; import_results.py validates this id.
  o += "  \"formal_authorization_id\": " + q_or_null(in.formal_authorization_id) + ",\n";
  o += "  \"time\": { \"start_utc\": " + q(in.start_utc) + ", \"end_utc\": " + q(in.end_utc) +
       ", \"day_id\": " + q_or_null(s.day_id) + ", \"time_window_id\": " + q_or_null(s.time_window_id) + " },\n";
  o += "  \"build\": { \"source_rev\": " + q_or_null(s.source_rev) +
       ", \"dirty\": " + from_build(bip, "dirty") +
       ", \"source_tree_sha256\": " + from_build(bip, "source_tree_sha256") +
       ", \"build_variant_id\": " + q_or_null(s.build_variant_id) +
       ", \"preset\": " + from_build(bip, "variant_inputs.cmake.preset") +
       ", \"binary_sha256\": " + q(s.binary_sha256) +
       ", \"compiler\": " + from_build(bip, "variant_inputs.compiler.id") +
       ", \"compiler_version\": " + from_build(bip, "variant_inputs.compiler.version") +
       ", \"cxx_flags\": " + from_build(bip, "variant_inputs.flags.cxx_flags") +
#if defined(CPULP_FAULT_INJECTION)
       ", \"fault_injection\": true" +
#else
       ", \"fault_injection\": false" +
#endif
#if defined(CPULP_ENABLE_TRACE)
       ", \"trace\": true" +
#else
       ", \"trace\": false" +
#endif
       ", \"stub_count\": " + from_build(bip, "stub_count") +
       ", \"e0_group_id\": " + q_or_null(s.e0_group_id) + " },\n";
  o += "  \"contracts\": { \"api\": " + q(kApiContractVersion) + ", \"fp32\": " + q(kFp32NumericalContract) +
       ", \"w8a8\": " + q(kW8A8NumericalContract) + ", \"raw\": " + q(kRawSchemaVersion) +
       ", \"matrix\": " + q(kMatrixVersion) + ", \"matrix_sha256\": " + q_or_null(in.matrix_sha256) +
       ", \"order_sha256\": " + q_or_null(in.order_sha256) + " },\n";
  o += "  \"platform\": " + (in.platform_json.empty() ? std::string("null") : in.platform_json) + ",\n";
  o += "  \"placement\": { \"cpu_map_id\": " + q_or_null(s.cpu_map_id) + ", \"cpu_map\": [";
  for (std::size_t i = 0; i < s.cpu_map.size; ++i) {
    o += (i ? ", " : "") + std::to_string(s.cpu_map.cpu[i]);
  }
  o += "], \"policy\": \"pin_and_verify\" },\n";
  o += "  \"clock\": { \"name\": \"steady_clock\", \"period_ns\": " + std::to_string(in.clock_period_ns) +
       ", \"min_observed_delta_ns\": " + std::to_string(in.clock_min_delta_ns) + " },\n";
  o += "  \"seeds\": { \"input_seed\": " + q(std::to_string(s.input_seed)) +
       ", \"order_seed\": " + q_or_null(in.order_seed) + " },\n";
  o += "  \"unknowns\": [";
  for (std::size_t i = 0; i < in.unknowns.size(); ++i) {
    o += (i ? ", " : "") + std::string("{ \"field\": ") + q(in.unknowns[i].first) +
         ", \"reason\": " + q(in.unknowns[i].second) + " }";
  }
  o += "]\n}\n";

  std::FILE* f = std::fopen(path.c_str(), "wx");
  if (f == nullptr) return Status{ErrorCode::kInvalidArgument, 0, "manifest.open.exclusive"};
  const bool ok = std::fwrite(o.data(), 1, o.size(), f) == o.size();
  const bool closed = std::fclose(f) == 0;
  return ok && closed ? Status{} : Status{ErrorCode::kInternal, 0, "manifest.write"};
}

}  // namespace cpulp::bench
