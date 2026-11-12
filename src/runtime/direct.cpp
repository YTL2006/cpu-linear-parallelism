// src/runtime/direct.cpp — WP-C2a (owner C): Direct executor (capacity 1). SKELETON: stub.
#include "runtime/executor_impl.hpp"

namespace cpulp::detail {

Status create_direct_executor(const ExecutorConfig&, std::unique_ptr<Executor>*) noexcept {
  CPULP_STATUS_STUB("WP-C2a create_direct_executor");
}

}  // namespace cpulp::detail
