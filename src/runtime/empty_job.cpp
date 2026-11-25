// src/runtime/empty_job.cpp — WP-C2a (owner C): make_empty_job for runtime_empty_v1.
#include "cpulp/compute_job.hpp"

namespace cpulp {
namespace {

void empty_region_fn(const void*, const Region&) noexcept {}

}  // namespace

ComputeJob make_empty_job(const PartitionPlan* plan) noexcept {
  return ComputeJob{&empty_region_fn, nullptr, plan, JobKind::kEmpty};
}

}  // namespace cpulp
