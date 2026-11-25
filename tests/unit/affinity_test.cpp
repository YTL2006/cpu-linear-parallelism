// tests/unit/affinity_test.cpp — E0-U-AFF-01 .. E0-U-AFF-07 (7 cases) (05). Owner: C (WP-C1).
#include "cpulp/affinity.hpp"
#include "test_harness.hpp"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <new>
#include <pthread.h>
#include <sched.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

using cpulp::CallerPlacement;
using cpulp::CpuMap;
using cpulp::CpuSet;
using cpulp::ErrorCode;
using cpulp::Status;

CpuSet make_cpu_set(std::initializer_list<int> cpus) {
  CpuSet set{};
  CPU_ZERO(&set.bits);
  for (int c : cpus) {
    if (c >= 0 && c < CPU_SETSIZE) {
      CPU_SET(c, &set.bits);
    }
  }
  return set;
}

std::vector<int> collect_allowed_cpus(const CpuSet& set) {
  std::vector<int> cpus;
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) != 0) {
      cpus.push_back(c);
    }
  }
  return cpus;
}

int find_disallowed_cpu(const CpuSet& set) {
  for (int c = 0; c < CPU_SETSIZE; ++c) {
    if (CPU_ISSET(c, &set.bits) == 0) {
      return c;
    }
  }
  return -1;
}

struct AffinityRestoreGuard {
  CpuSet saved{};
  bool active = false;
  explicit AffinityRestoreGuard(const CpuSet& orig) noexcept : saved(orig), active(true) {}
  ~AffinityRestoreGuard() {
    if (active) {
      (void)cpulp::set_current_thread_affinity(saved);
    }
  }
  AffinityRestoreGuard(const AffinityRestoreGuard&) = delete;
  AffinityRestoreGuard& operator=(const AffinityRestoreGuard&) = delete;
};

struct ReleaseThreadArgs {
  CallerPlacement* placement = nullptr;
  Status result{};
};

void* release_from_other_thread(void* raw) {
  auto* args = static_cast<ReleaseThreadArgs*>(raw);
  args->result = args->placement->release();
  return nullptr;
}

struct AcquireThreadArgs {
  CallerPlacement* placement = nullptr;
  CpuMap map{};
  std::size_t participants = 0;
  Status result{};
};

void* acquire_from_other_thread(void* raw) {
  auto* args = static_cast<AcquireThreadArgs*>(raw);
  args->result = args->placement->acquire(args->map, args->participants);
  return nullptr;
}

void child_destroy_unacquired() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) {
    std::_Exit(1);
  }
  {
    CallerPlacement p;
    if (p.acquired() || p.caller_observed_cpu() != -1) {
      std::_Exit(2);
    }
  }
  CpuSet after{};
  if (!cpulp::get_current_thread_affinity(&after).ok() ||
      CPU_EQUAL(&after.bits, &orig.bits) == 0) {
    std::_Exit(3);
  }
  std::_Exit(0);
}

void child_destroy_acquired_owner() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) {
    std::_Exit(2);
  }
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.empty()) {
    std::_Exit(3);
  }
  CpuMap map{};
  map.size = 1;
  map.cpu[0] = allowed[0];
  {
    CallerPlacement p;
    if (!p.acquire(map, 1).ok()) {
      std::_Exit(4);
    }
    CpuSet pinned{};
    if (!cpulp::get_current_thread_affinity(&pinned).ok() ||
        !cpulp::cpu_set_equals_single(pinned, allowed[0])) {
      std::_Exit(5);
    }
  }
  CpuSet after{};
  if (!cpulp::get_current_thread_affinity(&after).ok() ||
      CPU_EQUAL(&after.bits, &orig.bits) == 0) {
    std::_Exit(6);
  }
  std::_Exit(0);
}

void* non_owner_delete_thread(void* raw) {
  auto* p = static_cast<CallerPlacement*>(raw);
  delete p;
  return nullptr;
}

void child_destroy_acquired_non_owner() {
  CpuSet orig{};
  if (!cpulp::get_current_thread_affinity(&orig).ok()) {
    std::_Exit(2);
  }
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.empty()) {
    std::_Exit(3);
  }
  CpuMap map{};
  map.size = 1;
  map.cpu[0] = allowed[0];

  auto* p = new (std::nothrow) CallerPlacement();
  if (p == nullptr) {
    std::_Exit(4);
  }
  if (!p->acquire(map, 1).ok()) {
    delete p;
    std::_Exit(5);
  }

  pthread_t deleter{};
  if (::pthread_create(&deleter, nullptr, &non_owner_delete_thread, p) != 0) {
    std::_Exit(6);
  }
  (void)::pthread_join(deleter, nullptr);
  std::_Exit(7);
}

int run_death_subcase(const char* case_id, const char* mode, std::string* child_stderr) {
  if (child_stderr != nullptr) {
    child_stderr->clear();
  }
  char self_buf[4096];
  const ssize_t self_len = ::readlink("/proc/self/exe", self_buf, sizeof(self_buf) - 1);
  if (self_len <= 0) {
    return -1;
  }
  self_buf[self_len] = '\0';

  std::string exe_arg(self_buf);
  std::string flag_case = "--case";
  std::string case_arg(case_id);
  std::string flag_variant = "--variant";
  std::string variant_arg = cpulp::test::variant();
  if (variant_arg.empty()) {
    variant_arg = "unspecified";
  }
  char* const argv[] = {
      exe_arg.data(),
      flag_case.data(),
      case_arg.data(),
      flag_variant.data(),
      variant_arg.data(),
      nullptr,
  };

  std::vector<std::string> env_storage;
  if (environ != nullptr) {
    for (char** ep = environ; *ep != nullptr; ++ep) {
      const char* entry = *ep;
      if (std::strncmp(entry, "CPULP_E0_RESULTS_DIR=", 21) == 0 ||
          std::strncmp(entry, "CPULP_DEATH_CHILD=", 18) == 0) {
        continue;
      }
      env_storage.emplace_back(entry);
    }
  }
  env_storage.push_back(std::string("CPULP_DEATH_CHILD=") + mode);

  std::vector<char*> envp;
  envp.reserve(env_storage.size() + 1);
  for (std::string& entry : env_storage) {
    envp.push_back(entry.data());
  }
  envp.push_back(nullptr);

  int fds[2];
  if (::pipe(fds) != 0) {
    return -1;
  }
  std::fflush(stdout);
  std::fflush(stderr);
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(fds[0]);
    ::close(fds[1]);
    return -1;
  }
  if (pid == 0) {
    ::close(fds[0]);
    if (fds[1] != STDERR_FILENO) {
      ::dup2(fds[1], STDERR_FILENO);
      ::close(fds[1]);
    }
    ::execve(exe_arg.c_str(), argv, envp.data());
    ::_exit(127);
  }
  ::close(fds[1]);
  char buf[1024];
  while (true) {
    const ssize_t n = ::read(fds[0], buf, sizeof(buf));
    if (n > 0) {
      if (child_stderr != nullptr) {
        child_stderr->append(buf, static_cast<std::size_t>(n));
      }
    } else if (n == 0) {
      break;
    } else if (errno != EINTR) {
      break;
    }
  }
  ::close(fds[0]);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return status;
}

}  // namespace

CPULP_CASE("E0-U-AFF-01") {
  CpuMap map{};
  CPULP_CHECK_OK(cpulp::parse_cpu_map("0", &map));
  CPULP_CHECK(map.size == 1);
  CPULP_CHECK(map.cpu[0] == 0);

  CPULP_CHECK_OK(cpulp::parse_cpu_map("0,2,4,6", &map));
  CPULP_CHECK(map.size == 4);
  CPULP_CHECK(map.cpu[0] == 0 && map.cpu[1] == 2 && map.cpu[2] == 4 && map.cpu[3] == 6);

  CPULP_CHECK_OK(cpulp::parse_cpu_map("3,1,0", &map));
  CPULP_CHECK(map.size == 3);
  CPULP_CHECK(map.cpu[0] == 3 && map.cpu[1] == 1 && map.cpu[2] == 0);

  // Failure must leave *out untouched.
  const CpuMap sentinel = map;
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0,0", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_CHECK(map.size == sentinel.size && map.cpu[0] == sentinel.cpu[0] &&
              map.cpu[1] == sentinel.cpu[1] && map.cpu[2] == sentinel.cpu[2]);

  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0,2,4,2", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("-1", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0,-1", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0,", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map(",0", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0,,1", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("abc", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0,1a", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map(" 0", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0 ", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("+0", &map), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("99999999", &map), ErrorCode::kAffinityInvalidMap);

  // Boundary: CPU_SETSIZE - 1 succeeds; CPU_SETSIZE fails.
  const std::string max_cpu = std::to_string(CPU_SETSIZE - 1);
  CPULP_CHECK_OK(cpulp::parse_cpu_map(max_cpu.c_str(), &map));
  CPULP_CHECK(map.size == 1 && map.cpu[0] == CPU_SETSIZE - 1);
  const std::string oob_cpu = std::to_string(CPU_SETSIZE);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map(oob_cpu.c_str(), &map), ErrorCode::kAffinityInvalidMap);

  // Boundary: exact kMaxParticipants succeeds; kMaxParticipants + 1 fails.
  std::string exact_max;
  for (std::size_t i = 0; i < cpulp::kMaxParticipants; ++i) {
    if (i > 0) exact_max += ',';
    exact_max += std::to_string(i);
  }
  CPULP_CHECK_OK(cpulp::parse_cpu_map(exact_max.c_str(), &map));
  CPULP_CHECK(map.size == cpulp::kMaxParticipants);
  CPULP_CHECK(map.cpu[0] == 0 && map.cpu[cpulp::kMaxParticipants - 1] ==
                                       static_cast<int>(cpulp::kMaxParticipants - 1));

  std::string too_many = exact_max + "," + std::to_string(cpulp::kMaxParticipants);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map(too_many.c_str(), &map), ErrorCode::kAffinityInvalidMap);

  CPULP_EXPECT_CODE(cpulp::parse_cpu_map(nullptr, &map), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(cpulp::parse_cpu_map("0", nullptr), ErrorCode::kInvalidArgument);
}

CPULP_CASE("E0-U-AFF-02") {
  const CpuSet allowed = make_cpu_set({0, 2, 4, 6});
  CpuMap valid{};
  CPULP_CHECK_OK(cpulp::parse_cpu_map("0,2,4,6", &valid));
  CPULP_CHECK_OK(cpulp::validate_cpu_map(valid, allowed, 4));
  CPULP_CHECK_OK(cpulp::validate_cpu_map(valid, allowed, 2));

  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(valid, allowed, 5), ErrorCode::kAffinityInvalidMap);
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(valid, allowed, 0), ErrorCode::kAffinityInvalidMap);

  CpuMap empty_map{};
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(empty_map, allowed, 1), ErrorCode::kAffinityInvalidMap);

  CpuMap dup{};
  dup.size = 3;
  dup.cpu[0] = 0;
  dup.cpu[1] = 2;
  dup.cpu[2] = 0;
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(dup, allowed, 3), ErrorCode::kAffinityInvalidMap);

  CpuMap disallowed{};
  disallowed.size = 2;
  disallowed.cpu[0] = 0;
  disallowed.cpu[1] = 1;
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(disallowed, allowed, 2), ErrorCode::kAffinityInvalidMap);

  CpuMap neg{};
  neg.size = 1;
  neg.cpu[0] = -1;
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(neg, allowed, 1), ErrorCode::kAffinityInvalidMap);

  CpuMap oob{};
  oob.size = 1;
  oob.cpu[0] = CPU_SETSIZE;
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(oob, allowed, 1), ErrorCode::kAffinityInvalidMap);

  CpuMap oversized{};
  oversized.size = cpulp::kMaxParticipants + 1;
  CPULP_EXPECT_CODE(cpulp::validate_cpu_map(oversized, allowed, 1), ErrorCode::kAffinityInvalidMap);
}

CPULP_CASE("E0-U-AFF-03") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  AffinityRestoreGuard restore(orig);

  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());
  const int first_cpu = allowed[0];

  CpuSet observed{};
  CPULP_CHECK_OK(cpulp::pin_current_thread_and_verify(first_cpu, &observed));
  CPULP_CHECK(cpulp::cpu_set_equals_single(observed, first_cpu));

  CpuSet readback{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&readback));
  CPULP_CHECK(cpulp::cpu_set_equals_single(readback, first_cpu));
  CPULP_CHECK(CPU_EQUAL(&readback.bits, &observed.bits) != 0);

  CPULP_CHECK_OK(cpulp::set_current_thread_affinity(orig));
  CpuSet restored{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&restored));
  CPULP_CHECK(CPU_EQUAL(&restored.bits, &orig.bits) != 0);

  // cpu_set_equals_single negative & boundary checks.
  const CpuSet empty = make_cpu_set({});
  const CpuSet multi = make_cpu_set({0, 1});
  CPULP_CHECK(!cpulp::cpu_set_equals_single(empty, 0));
  CPULP_CHECK(!cpulp::cpu_set_equals_single(multi, 0));
  CPULP_CHECK(!cpulp::cpu_set_equals_single(observed, -1));
  CPULP_CHECK(!cpulp::cpu_set_equals_single(observed, CPU_SETSIZE));
  CPULP_EXPECT_CODE(cpulp::get_current_thread_affinity(nullptr), ErrorCode::kInvalidArgument);
}

CPULP_CASE("E0-U-AFF-04") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  AffinityRestoreGuard restore(orig);

  CpuSet obs{};
  const Status bad_neg = cpulp::pin_current_thread_and_verify(-1, &obs);
  CPULP_CHECK(!bad_neg.ok());
  CpuSet after_neg{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after_neg));
  CPULP_CHECK(CPU_EQUAL(&after_neg.bits, &orig.bits) != 0);

  const int disallowed = find_disallowed_cpu(orig);
  if (disallowed >= 0) {
    const Status st = cpulp::pin_current_thread_and_verify(disallowed, &obs);
    CPULP_CHECK(st.code == ErrorCode::kAffinitySetFailed ||
                st.code == ErrorCode::kAffinityInvalidMap);
    CpuSet after{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&after));
    CPULP_CHECK(CPU_EQUAL(&after.bits, &orig.bits) != 0);
  }

  // Also check when current thread's allowed mask is narrowed to a single CPU.
  const std::vector<int> allowed = collect_allowed_cpus(orig);
  if (allowed.size() >= 2) {
    const CpuSet single0 = make_cpu_set({allowed[0]});
    CPULP_CHECK_OK(cpulp::set_current_thread_affinity(single0));
    CpuMap map{};
    map.size = 1;
    map.cpu[0] = allowed[1];
    CallerPlacement placement;
    CPULP_EXPECT_CODE(placement.acquire(map, 1), ErrorCode::kAffinityInvalidMap);
    CPULP_CHECK(!placement.acquired());
    CpuSet current{};
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&current));
    CPULP_CHECK(CPU_EQUAL(&current.bits, &single0.bits) != 0);
  }
}

CPULP_CASE("E0-U-AFF-05") {
  char buf[256];
  const CpuSet s1 = make_cpu_set({3});
  CPULP_CHECK_OK(cpulp::format_cpu_set(s1, buf, sizeof(buf)));
  CPULP_CHECK(std::strcmp(buf, "3") == 0);
  CpuMap p1{};
  CPULP_CHECK_OK(cpulp::parse_cpu_map(buf, &p1));
  CPULP_CHECK(p1.size == 1 && p1.cpu[0] == 3);

  const CpuSet s2 = make_cpu_set({0, 2, 5, 11});
  CPULP_CHECK_OK(cpulp::format_cpu_set(s2, buf, sizeof(buf)));
  CPULP_CHECK(std::strcmp(buf, "0,2,5,11") == 0);
  CpuMap p2{};
  CPULP_CHECK_OK(cpulp::parse_cpu_map(buf, &p2));
  CPULP_CHECK(p2.size == 4 && p2.cpu[0] == 0 && p2.cpu[1] == 2 && p2.cpu[2] == 5 &&
              p2.cpu[3] == 11);

  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  const int count = CPU_COUNT(&orig.bits);
  if (count > 0 && static_cast<std::size_t>(count) <= cpulp::kMaxParticipants) {
    char live_buf[1024];
    CPULP_CHECK_OK(cpulp::format_cpu_set(orig, live_buf, sizeof(live_buf)));
    CpuMap live_map{};
    CPULP_CHECK_OK(cpulp::parse_cpu_map(live_buf, &live_map));
    CpuSet round_trip{};
    CPU_ZERO(&round_trip.bits);
    for (std::size_t i = 0; i < live_map.size; ++i) {
      CPU_SET(live_map.cpu[i], &round_trip.bits);
    }
    CPULP_CHECK(CPU_EQUAL(&round_trip.bits, &orig.bits) != 0);
  }

  const CpuSet empty = make_cpu_set({});
  CPULP_CHECK_OK(cpulp::format_cpu_set(empty, buf, sizeof(buf)));
  CPULP_CHECK(buf[0] == '\0');

  char small[8];
  CPULP_EXPECT_CODE(cpulp::format_cpu_set(s2, small, sizeof(small)),
                    ErrorCode::kInsufficientCapacity);
  CPULP_EXPECT_CODE(cpulp::format_cpu_set(s2, small, 3), ErrorCode::kInsufficientCapacity);
  CPULP_EXPECT_CODE(cpulp::format_cpu_set(s2, nullptr, sizeof(buf)), ErrorCode::kInvalidArgument);
  CPULP_EXPECT_CODE(cpulp::format_cpu_set(s2, buf, 0), ErrorCode::kInvalidArgument);
}

CPULP_CASE("E0-U-AFF-06") {
  CpuSet orig{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&orig));
  AffinityRestoreGuard restore(orig);

  const std::vector<int> allowed = collect_allowed_cpus(orig);
  CPULP_CHECK(!allowed.empty());

  CallerPlacement placement;
  CPULP_CHECK(!placement.acquired());
  CPULP_CHECK(placement.caller_observed_cpu() == -1);
  CPULP_CHECK_OK(placement.release());

  CpuMap map{};
  const std::size_t p_count = allowed.size() >= 2 ? 2 : 1;
  map.size = p_count;
  for (std::size_t i = 0; i < p_count; ++i) {
    map.cpu[i] = allowed[i];
  }

  CPULP_CHECK_OK(placement.acquire(map, p_count));
  CPULP_CHECK(placement.acquired());
  CPULP_CHECK(placement.caller_observed_cpu() == map.cpu[0]);
  CPULP_CHECK(::pthread_equal(placement.owner_thread(), ::pthread_self()) != 0);
  CPULP_CHECK(CPU_EQUAL(&placement.original_allowed().bits, &orig.bits) != 0);
  CPULP_CHECK(placement.map().size == map.size && placement.map().cpu[0] == map.cpu[0]);

  CpuSet readback{};
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&readback));
  CPULP_CHECK(cpulp::cpu_set_equals_single(readback, map.cpu[0]));

  // Non-owner thread attempting release() must get kWrongThread and leave placement acquired.
  ReleaseThreadArgs args{&placement, Status{}};
  pthread_t other{};
  CPULP_CHECK(::pthread_create(&other, nullptr, &release_from_other_thread, &args) == 0);
  CPULP_CHECK(::pthread_join(other, nullptr) == 0);
  CPULP_EXPECT_CODE(args.result, ErrorCode::kWrongThread);
  CPULP_CHECK(placement.acquired());
  CPULP_CHECK(placement.caller_observed_cpu() == map.cpu[0]);

  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&readback));
  CPULP_CHECK(cpulp::cpu_set_equals_single(readback, map.cpu[0]));

  // Non-owner thread attempting acquire() while acquired must get kWrongThread.
  AcquireThreadArgs acq_args{&placement, map, p_count, Status{}};
  pthread_t other_acq{};
  CPULP_CHECK(::pthread_create(&other_acq, nullptr, &acquire_from_other_thread, &acq_args) == 0);
  CPULP_CHECK(::pthread_join(other_acq, nullptr) == 0);
  CPULP_EXPECT_CODE(acq_args.result, ErrorCode::kWrongThread);
  CPULP_CHECK(placement.acquired());

  // Re-acquiring on owner while already acquired returns kBusy.
  CPULP_EXPECT_CODE(placement.acquire(map, p_count), ErrorCode::kBusy);

  // Owner release restores original mask and repeated release is a no-op.
  CPULP_CHECK_OK(placement.release());
  CPULP_CHECK(!placement.acquired());
  CPULP_CHECK(placement.caller_observed_cpu() == -1);
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&readback));
  CPULP_CHECK(CPU_EQUAL(&readback.bits, &orig.bits) != 0);
  CPULP_CHECK_OK(placement.release());

  // Re-acquiring after release succeeds and releases cleanly again.
  CPULP_CHECK_OK(placement.acquire(map, p_count));
  CPULP_CHECK(placement.acquired());
  CPULP_CHECK_OK(placement.release());
  CPULP_CHECK(!placement.acquired());
  CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&readback));
  CPULP_CHECK(CPU_EQUAL(&readback.bits, &orig.bits) != 0);

  // Illegal maps leave placement not acquired and mask unchanged.
  const int disallowed = find_disallowed_cpu(orig);
  if (disallowed >= 0) {
    CpuMap bad_map{};
    bad_map.size = 2;
    bad_map.cpu[0] = allowed[0];
    bad_map.cpu[1] = disallowed;
    CPULP_EXPECT_CODE(placement.acquire(bad_map, 2), ErrorCode::kAffinityInvalidMap);
    CPULP_CHECK(!placement.acquired());
    CPULP_CHECK(placement.caller_observed_cpu() == -1);
    CPULP_CHECK_OK(cpulp::get_current_thread_affinity(&readback));
    CPULP_CHECK(CPU_EQUAL(&readback.bits, &orig.bits) != 0);
  }
}

CPULP_CASE("E0-U-AFF-07") {
  if (const char* mode = std::getenv("CPULP_DEATH_CHILD")) {
    if (std::strcmp(mode, "unacquired") == 0) child_destroy_unacquired();
    if (std::strcmp(mode, "acquired_owner") == 0) child_destroy_acquired_owner();
    if (std::strcmp(mode, "acquired_non_owner") == 0) child_destroy_acquired_non_owner();
    std::_Exit(99);
  }

  std::string err;
  int st = run_death_subcase("E0-U-AFF-07", "unacquired", &err);
  CPULP_CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);

  err.clear();
  st = run_death_subcase("E0-U-AFF-07", "acquired_owner", &err);
  CPULP_CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);

  err.clear();
  st = run_death_subcase("E0-U-AFF-07", "acquired_non_owner", &err);
  CPULP_CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
  CPULP_CHECK(err.find("CPULP_FAIL_STOP") != std::string::npos);
  CPULP_CHECK(err.find("wrong_thread") != std::string::npos);
}
