// tests/support/watchdog.hpp — turns a hang into a FAIL (05 §1, §2). Owner: A (WP-0 Starter).
// Never used as a synchronization mechanism: on timeout it calls on_timeout() and _exit(1).
// Plain Pthreads (mutex + CLOCK_MONOTONIC condvar + pthread_cond_timedwait) so that every
// blocking call is visible to ThreadSanitizer.
#pragma once

#include <pthread.h>

namespace cpulp::test {

class Watchdog {
 public:
  Watchdog() = default;
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;
  ~Watchdog();
  void start(long seconds, void (*on_timeout)() noexcept);
  void stop();

 private:
  static void* thread_main(void* self);
  pthread_mutex_t mu_ = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t cv_{};
  bool cv_ready_ = false;
  bool stop_ = false;
  bool running_ = false;
  long seconds_ = 60;
  void (*on_timeout_)() noexcept = nullptr;
  pthread_t thread_{};
};

}  // namespace cpulp::test
