// include/cpulp/compute_job.hpp — RegionFn / ComputeJob / typed args (02 C3.1). Owner: A (WP-0).
#pragma once

#include <cstdint>

#include "cpulp/partition.hpp"

namespace cpulp {

// Called by a participant: processes every output of the region over the full K.
// Must be noexcept; must not allocate, lock, wait, or write outside the region.
using RegionFn = void (*)(const void* ctx, const Region& region) noexcept;

enum class JobKind : std::uint8_t { kFp32, kI8, kEmpty, kTestProbe };

struct ComputeJob {
  RegionFn fn = nullptr;               // same pointer for all three executors of a dtype
  const void* ctx = nullptr;           // borrowed: Fp32RegionArgs / I8RegionArgs / nullptr(empty)
  const PartitionPlan* plan = nullptr; // borrowed
  JobKind kind = JobKind::kEmpty;
};

struct Fp32RegionArgs { ConstF32View x; ConstF32View w; F32View y; };
struct I8RegionArgs   { ConstI8View xq; ConstI8View wq; I32View acc; };

// Definitions: src/kernels/fp32_region.cpp (B), src/kernels/i8_region.cpp (A),
// src/runtime/empty_job.cpp (C). args and plan must outlive Executor::run.
ComputeJob make_fp32_job(const Fp32RegionArgs* args, const PartitionPlan* plan) noexcept;
ComputeJob make_i8_job(const I8RegionArgs* args, const PartitionPlan* plan) noexcept;
ComputeJob make_empty_job(const PartitionPlan* plan) noexcept;

// Checks observable fields only (02 C3.1): fn and plan non-null; *plan passes validate_plan;
// kind is a declared JobKind; ctx non-null for kFp32 / kI8 / kTestProbe (may be nullptr for
// kEmpty). The pointee type and lifetime of ctx cannot be checked at run time: jobs must come
// from the matching factory, and args / plan must outlive Executor::run.
// Definition: src/core/compute_job.cpp (A).
Status validate_job(const ComputeJob& job) noexcept;

}  // namespace cpulp
