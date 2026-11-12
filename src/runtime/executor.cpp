// src/runtime/executor.cpp — WP-C2a (owner C): make_executor, base state machine, pre-check
// order (kWrongThread -> lifecycle -> kBusy -> job/plan), owner-thread recording.
// SKELETON: stub.
#include "cpulp/executor.hpp"
#include "runtime/executor_impl.hpp"

namespace cpulp {

Status make_executor(const ExecutorConfig&, std::unique_ptr<Executor>*) noexcept {
  CPULP_STATUS_STUB("WP-C2a make_executor");
}

}  // namespace cpulp
