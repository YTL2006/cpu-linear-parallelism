// tests/support/watchdog.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "watchdog.hpp"

#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace cpulp::test {

Watchdog::~Watchdog() {
  stop();
  if (cv_ready_) pthread_cond_destroy(&cv_);
}

void* Watchdog::thread_main(void* arg) {
  auto* self = static_cast<Watchdog*>(arg);
  timespec deadline{};
  clock_gettime(CLOCK_MONOTONIC, &deadline);
  deadline.tv_sec += self->seconds_;
  pthread_mutex_lock(&self->mu_);
  int rc = 0;
  while (!self->stop_ && rc != ETIMEDOUT) rc = pthread_cond_timedwait(&self->cv_, &self->mu_, &deadline);
  const bool stopped = self->stop_;
  pthread_mutex_unlock(&self->mu_);
  if (!stopped) {
    if (self->on_timeout_ != nullptr) self->on_timeout_();
    std::fflush(stdout);
    std::fflush(stderr);
    ::_exit(1);
  }
  return nullptr;
}

void Watchdog::start(long seconds, void (*on_timeout)() noexcept) {
  if (!cv_ready_) {
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    if (pthread_cond_init(&cv_, &attr) != 0) std::abort();
    pthread_condattr_destroy(&attr);
    cv_ready_ = true;
  }
  seconds_ = seconds;
  on_timeout_ = on_timeout;
  stop_ = false;
  if (pthread_create(&thread_, nullptr, &Watchdog::thread_main, this) != 0) {
    std::fprintf(stderr, "watchdog: pthread_create failed\n");
    std::abort();
  }
  running_ = true;
}

void Watchdog::stop() {
  if (!running_) return;
  pthread_mutex_lock(&mu_);
  stop_ = true;
  pthread_cond_broadcast(&cv_);
  pthread_mutex_unlock(&mu_);
  pthread_join(thread_, nullptr);
  running_ = false;
}

}  // namespace cpulp::test
