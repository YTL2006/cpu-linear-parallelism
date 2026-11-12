// tests/support/probe_job.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "probe_job.hpp"

#include <sched.h>

namespace cpulp::test {

ProbeJob::ProbeJob(const PartitionPlan* plan)
    : plan_(plan),
      rows_(plan->shape.m),
      cols_(plan->shape.n),
      coverage_(new std::atomic<unsigned>[plan->shape.m * plan->shape.n]) {
  reset();
}

ComputeJob ProbeJob::job() const noexcept {
  return ComputeJob{&ProbeJob::region_fn, this, plan_, JobKind::kTestProbe};
}

void ProbeJob::reset() noexcept {
  for (std::size_t e = 0; e < rows_ * cols_; ++e) coverage_[e].store(0, std::memory_order_relaxed);
  for (ProbeRegionObservation& r : regions_) {
    r.executions.store(0, std::memory_order_relaxed);
    r.thread = pthread_t{};
    r.cpu = -1;
  }
  unmatched_.store(0);
}

unsigned ProbeJob::coverage(std::size_t i, std::size_t j) const noexcept {
  return coverage_[i * cols_ + j].load(std::memory_order_acquire);
}

bool ProbeJob::all_covered_exactly_once() const noexcept {
  for (std::size_t e = 0; e < rows_ * cols_; ++e) {
    if (coverage_[e].load(std::memory_order_acquire) != 1u) return false;
  }
  return true;
}

void ProbeJob::region_fn(const void* ctx, const Region& region) noexcept {
  auto* self = const_cast<ProbeJob*>(static_cast<const ProbeJob*>(ctx));
  // Region index is looked up from the region's start, for reporting only.
  std::size_t index = kMaxParticipants;
  for (std::size_t r = 0; r < self->plan_->active_p && r < kMaxParticipants; ++r) {
    const Region& p = self->plan_->regions[r];
    if (p.m_begin == region.m_begin && p.m_end == region.m_end && p.n_begin == region.n_begin &&
        p.n_end == region.n_end) {
      index = r;
      break;
    }
  }
  if (index == kMaxParticipants) {
    self->unmatched_.fetch_add(1);
  } else {
    ProbeRegionObservation& obs = self->regions_[index];
    obs.thread = pthread_self();
    obs.cpu = sched_getcpu();
    obs.executions.fetch_add(1, std::memory_order_acq_rel);
  }
  for (std::size_t i = region.m_begin; i < region.m_end && i < self->rows_; ++i) {
    for (std::size_t j = region.n_begin; j < region.n_end && j < self->cols_; ++j) {
      self->coverage_[i * self->cols_ + j].fetch_add(1, std::memory_order_acq_rel);
    }
  }
  if (index == 0 && self->region0_cb_ != nullptr) self->region0_cb_(self->region0_arg_);
}

}  // namespace cpulp::test
