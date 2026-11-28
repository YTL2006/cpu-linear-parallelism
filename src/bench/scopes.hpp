// src/bench/scopes.hpp — process-block and per-configuration flow (04 §2.3–§2.5).
// Owner: A (WP-0 Starter). All timer reads for single-call scopes live in scopes.cpp.
//
// Signature note (Starter-internal, 01 §3): 02 C6 lists run_config(row, session, RawWriter&).
// The block-shared inputs (X, W, cached references; 04 §2.4) and the execution order are passed
// explicitly, and rows are collected in a vector so the session can be finalized consistently
// (including on a stub exit). No semantic change.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bench/raw_writer.hpp"
#include "bench/types.hpp"
#include "bench/validation.hpp"
#include "bench/placement.hpp"
#include "cpulp/matrix.hpp"


namespace cpulp::bench {

struct BlockInputs {
  std::string family;
  Shape shape;
  Matrix<float> x;               // M x K, generated and first-touched by the main thread
  Matrix<float> w;               // K x N
  std::uint64_t x_hash = 0, w_hash = 0;
  bool ready = false;            // inputs generated, validated and hashed
  ReferenceCache ref;
};

// E0 only (E0-I-OPF32-06): inject a non-finite value into X or W after generation.
enum class InjectNonFinite : std::uint8_t { kNone, kXNan, kXInf, kWNan, kWInf };

bool is_not_implemented(const Status& st) noexcept;

// Base record with every config-level column filled.
SampleRecord base_record(const ConfigRow& row, const SessionContext& session,
                         const BlockInputs* inputs, std::int64_t execution_order);
// One validation_pre row with status not_run / invalid carrying `st` (used when a whole
// configuration could not run).
SampleRecord unrun_record(const ConfigRow& row, const SessionContext& session,
                          const BlockInputs* inputs, std::int64_t execution_order,
                          const Status& st);

// Block start (untimed): generate X, W -> validate_finite -> hash -> references.
Status prepare_block(const std::vector<ConfigRow>& rows, const SessionContext& session,
                     InjectNonFinite inject, BlockInputs* inputs);
// Block end (untimed): recompute X, W hashes; mismatch -> kValidationFailed (04 §2.4).
Status verify_block_inputs(const BlockInputs& inputs);

// Main-matrix configuration (op / cp scopes): setup -> validation_pre -> warmups -> timed ->
// validation_post -> teardown. Appends its rows to *out. UNVERIFIED beyond the first stub.
Status run_config(
    const ConfigRow& row,
    const SessionContext& session,
    const BlockInputs& inputs,
    std::int64_t execution_order,
    std::vector<SampleRecord>* out,
    PlacementEvidence* evidence = nullptr);

}  // namespace cpulp::bench
