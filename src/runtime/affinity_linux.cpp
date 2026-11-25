// src/runtime/affinity_linux.cpp — WP-C1 (owner C): Linux CPU affinity & CallerPlacement (02 C4.1).
#include "cpulp/affinity.hpp"

#include <cerrno>
#include <cstdio>
#include <pthread.h>
#include <sched.h>

#include "core/trace.hpp"
#include "runtime/fault_injection_internal.hpp"

namespace cpulp {

Status get_current_thread_affinity(CpuSet* out) noexcept {
  if (out == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, "affinity.get.null"};
  }
  cpu_set_t bits;
  CPU_ZERO(&bits);
  const int rc = ::pthread_getaffinity_np(::pthread_self(), sizeof(bits), &bits);
  if (rc != 0) {
    return Status{ErrorCode::kInternal, rc, "affinity.get.pthread_getaffinity_np"};
  }
  out->bits = bits;
  return Status{};
}

Status set_current_thread_affinity(const CpuSet& set) noexcept {
  const int rc = ::pthread_setaffinity_np(::pthread_self(), sizeof(set.bits), &set.bits);
  if (rc != 0) {
    return Status{ErrorCode::kAffinitySetFailed, rc, "affinity.set.pthread_setaffinity_np"};
  }
  return Status{};
}

Status pin_current_thread_and_verify(int cpu, CpuSet* observed) noexcept {
  if (cpu < 0 || cpu >= CPU_SETSIZE) {
    return Status{ErrorCode::kAffinitySetFailed, EINVAL, "affinity.pin.range"};
  }
  CpuSet target{};
  CPU_ZERO(&target.bits);
  CPU_SET(cpu, &target.bits);
  Status st = set_current_thread_affinity(target);
  if (!st.ok()) {
    return st;
  }
  CpuSet readback{};
  st = get_current_thread_affinity(&readback);
  if (!st.ok()) {
    return Status{ErrorCode::kAffinityVerifyFailed, st.sys_errno, "affinity.pin.readback"};
  }
  if (observed != nullptr) {
    *observed = readback;
  }
  if (!cpu_set_equals_single(readback, cpu)) {
    return Status{ErrorCode::kAffinityVerifyFailed, 0, "affinity.pin.verify"};
  }
  return Status{};
}

Status validate_cpu_map(const CpuMap& map, const CpuSet& allowed,
                        std::size_t participants_needed) noexcept {
  if (participants_needed == 0 || map.size == 0) {
    return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.validate.participants_zero"};
  }
  if (map.size > kMaxParticipants) {
    return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.validate.map_size"};
  }
  if (map.size < participants_needed) {
    return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.validate.too_short"};
  }
  cpu_set_t seen;
  CPU_ZERO(&seen);
  for (std::size_t i = 0; i < map.size; ++i) {
    const int c = map.cpu[i];
    if (c < 0 || c >= CPU_SETSIZE) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.validate.cpu_range"};
    }
    if (CPU_ISSET(c, &allowed.bits) == 0) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.validate.not_allowed"};
    }
    if (CPU_ISSET(c, &seen) != 0) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.validate.duplicate"};
    }
    CPU_SET(c, &seen);
  }
  return Status{};
}

Status parse_cpu_map(const char* text, CpuMap* out) noexcept {
  if (text == nullptr || out == nullptr) {
    return Status{ErrorCode::kInvalidArgument, 0, "affinity.parse.null"};
  }
  if (text[0] == '\0') {
    return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.parse.empty"};
  }

  CpuMap parsed{};
  cpu_set_t seen;
  CPU_ZERO(&seen);

  const char* p = text;
  while (true) {
    if (*p < '0' || *p > '9') {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.parse.token"};
    }
    int val = 0;
    while (*p >= '0' && *p <= '9') {
      const int digit = *p - '0';
      if (val > (CPU_SETSIZE - 1 - digit) / 10) {
        return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.parse.overflow"};
      }
      val = val * 10 + digit;
      ++p;
    }
    if (CPU_ISSET(val, &seen) != 0) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.parse.duplicate"};
    }
    if (parsed.size >= kMaxParticipants) {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.parse.too_many"};
    }
    CPU_SET(val, &seen);
    parsed.cpu[parsed.size++] = val;
    if (*p == '\0') {
      break;
    }
    if (*p != ',') {
      return Status{ErrorCode::kAffinityInvalidMap, 0, "affinity.parse.separator"};
    }
    ++p;
  }

  *out = parsed;
  return Status{};
}

Status format_cpu_set(const CpuSet& set, char* buffer, std::size_t size) noexcept {
  if (buffer == nullptr || size == 0) {
    return Status{ErrorCode::kInvalidArgument, 0, "affinity.format.buffer"};
  }
  buffer[0] = '\0';
  std::size_t pos = 0;
  bool first = true;
  for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
    if (CPU_ISSET(cpu, &set.bits) == 0) {
      continue;
    }
    if (!first) {
      if (pos + 1 >= size) {
        buffer[0] = '\0';
        return Status{ErrorCode::kInsufficientCapacity, 0, "affinity.format.too_small"};
      }
      buffer[pos++] = ',';
    }
    const int n = std::snprintf(buffer + pos, size - pos, "%d", cpu);
    if (n < 0) {
      buffer[0] = '\0';
      return Status{ErrorCode::kInternal, errno, "affinity.format.snprintf"};
    }
    if (static_cast<std::size_t>(n) >= size - pos) {
      buffer[0] = '\0';
      return Status{ErrorCode::kInsufficientCapacity, 0, "affinity.format.too_small"};
    }
    pos += static_cast<std::size_t>(n);
    first = false;
  }
  buffer[pos] = '\0';
  return Status{};
}

bool cpu_set_equals_single(const CpuSet& set, int cpu) noexcept {
  if (cpu < 0 || cpu >= CPU_SETSIZE) {
    return false;
  }
  return CPU_COUNT(&set.bits) == 1 && CPU_ISSET(cpu, &set.bits) != 0;
}

CallerPlacement::~CallerPlacement() {
  if (!acquired_) {
    return;
  }
  if (::pthread_equal(::pthread_self(), owner_)) {
    const Status st = release();
    if (!st.ok()) {
      fail_stop(st);
    }
  } else {
    fail_stop(Status{ErrorCode::kWrongThread, 0, "caller_placement.dtor.wrong_thread"});
  }
}

Status CallerPlacement::acquire(const CpuMap& map, std::size_t participants) noexcept {
  if (acquired_) {
    if (!::pthread_equal(::pthread_self(), owner_)) {
      return Status{ErrorCode::kWrongThread, 0, "caller_placement.acquire.wrong_thread"};
    }
    return Status{ErrorCode::kBusy, 0, "caller_placement.acquire.already_acquired"};
  }

  CpuSet saved{};
  Status st = get_current_thread_affinity(&saved);
  if (!st.ok()) {
    return st;
  }
  CPULP_TRACE("affinity_save");

  st = validate_cpu_map(map, saved, participants);
  if (!st.ok()) {
    return st;
  }

  CpuSet observed{};
  st = pin_current_thread_and_verify(map.cpu[0], &observed);
  if (!st.ok()) {
    CpuSet current{};
    const Status cur_st = get_current_thread_affinity(&current);
    if (!cur_st.ok() || CPU_EQUAL(&current.bits, &saved.bits) == 0) {
      const Status restore_st = set_current_thread_affinity(saved);
      if (!restore_st.ok()) {
        acquired_ = false;
        observed_cpu_ = -1;
        return Status{ErrorCode::kAffinityRestoreFailed, restore_st.sys_errno,
                      "caller_placement.acquire.restore_set"};
      }
      CpuSet readback{};
      const Status verify_st = get_current_thread_affinity(&readback);
      if (!verify_st.ok() || CPU_EQUAL(&readback.bits, &saved.bits) == 0) {
        acquired_ = false;
        observed_cpu_ = -1;
        return Status{ErrorCode::kAffinityRestoreFailed, verify_st.sys_errno,
                      "caller_placement.acquire.restore_verify"};
      }
    }
    acquired_ = false;
    observed_cpu_ = -1;
    return st;
  }

  original_ = saved;
  map_ = map;
  owner_ = ::pthread_self();
  observed_cpu_ = map.cpu[0];
  acquired_ = true;
  return Status{};
}

Status CallerPlacement::release() noexcept {
  if (!acquired_) {
    return Status{};
  }
  if (!::pthread_equal(::pthread_self(), owner_)) {
    return Status{ErrorCode::kWrongThread, 0, "caller_placement.release.wrong_thread"};
  }

  if (detail::consume_caller_restore_fault()) {
    return Status{ErrorCode::kAffinityRestoreFailed, 0, "caller_placement.release.injected"};
  }

  Status st = set_current_thread_affinity(original_);
  if (!st.ok()) {
    return Status{ErrorCode::kAffinityRestoreFailed, st.sys_errno, "caller_placement.release.set"};
  }

  CpuSet readback{};
  st = get_current_thread_affinity(&readback);
  if (!st.ok() || CPU_EQUAL(&readback.bits, &original_.bits) == 0) {
    return Status{ErrorCode::kAffinityRestoreFailed, st.sys_errno,
                  "caller_placement.release.verify"};
  }

  CPULP_TRACE("affinity_restore");
  acquired_ = false;
  original_ = CpuSet{};
  map_ = CpuMap{};
  owner_ = pthread_t{};
  observed_cpu_ = -1;
  return Status{};
}

bool CallerPlacement::acquired() const noexcept { return acquired_; }

const CpuSet& CallerPlacement::original_allowed() const noexcept { return original_; }

const CpuMap& CallerPlacement::map() const noexcept { return map_; }

pthread_t CallerPlacement::owner_thread() const noexcept { return owner_; }

int CallerPlacement::caller_observed_cpu() const noexcept {
  return acquired_ ? observed_cpu_ : -1;
}

}  // namespace cpulp
