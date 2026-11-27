// src/bench/cleanup_guard.hpp — Runner Phase 2 W2 (owner A).
// Internal RAII guard for benchmark resource cleanup.
#pragma once

#include <memory>

#include "cpulp/affinity.hpp"
#include "cpulp/executor.hpp"
#include "cpulp/status.hpp"

namespace cpulp::bench {

template <typename Buffers>
class CleanupGuard {
 public:
  CleanupGuard(CallerPlacement& placement,
               std::unique_ptr<Executor>& executor,
               std::unique_ptr<Buffers>& buf) noexcept
      : placement_(placement),
        executor_(executor),
        buf_(buf) {}

  CleanupGuard(const CleanupGuard&) = delete;
  CleanupGuard& operator=(const CleanupGuard&) = delete;

  ~CleanupGuard() noexcept {
    if (!armed_) return;

    const Status st = finish();
    if (!st.ok()) fail_stop(st);
  }

  Status finish() noexcept {
    if (!armed_) return Status{};

    // T1: stop executor before destroying any resources.
    if (executor_) {
      const Status st = executor_->stop();
      if (!st.ok()) fail_stop(st);
    }

    // T2: release executor and owned buffers.
    executor_.reset();
    buf_.reset();

    // T3: restore caller affinity last.
    const Status st = placement_.release();

    armed_ = false;

    return st;
  }

 private:
  CallerPlacement& placement_;
  std::unique_ptr<Executor>& executor_;
  std::unique_ptr<Buffers>& buf_;

  bool armed_ = true;
};

}  // namespace cpulp::bench