// src/runtime/executor_impl.hpp — internal (not public API). Owner: C (WP-C2a).
// WP-0 placeholder: per-strategy factories so that direct.cpp / spawn.cpp / pool.cpp stay in
// separate files owned by C2a / C2b / C3. C may restructure these internals freely (01 §3).
#pragma once

#include <memory>

#include "cpulp/executor.hpp"

namespace cpulp::detail {
Status create_direct_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;  // WP-C2a
Status create_spawn_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;   // WP-C2b
Status create_pool_executor(const ExecutorConfig& config, std::unique_ptr<Executor>* out) noexcept;    // WP-C3
}  // namespace cpulp::detail
