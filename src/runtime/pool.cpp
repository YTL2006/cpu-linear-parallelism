// src/runtime/pool.cpp — WP-C3 (owner C): persistent blocking pool (blocking_condvar_v1),
// destructor policy per 02 C4.2 (R1.1 N01). SKELETON: stub.
#include "runtime/executor_impl.hpp"

namespace cpulp::detail {

Status create_pool_executor(const ExecutorConfig&, std::unique_ptr<Executor>*) noexcept {
  CPULP_STATUS_STUB("WP-C3 create_pool_executor");
}

}  // namespace cpulp::detail
