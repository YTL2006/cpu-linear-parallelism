// src/runtime/spawn.cpp — WP-C2b (primary implementer A, reviewer C): Spawn/Join executor, spawn_start_barrier_v1.
// SKELETON: stub.
#include "runtime/executor_impl.hpp"

namespace cpulp::detail {

Status create_spawn_executor(const ExecutorConfig&, std::unique_ptr<Executor>*) noexcept {
  CPULP_STATUS_STUB("WP-C2b create_spawn_executor");
}

}  // namespace cpulp::detail
