// VM-owned condition variable contract.
#pragma once

#include <chrono>
#include <condition_variable>
#include <utility>

#include "runtime_lib/mutex.h"

namespace nestvm::runtime_lib {

class VmCondVar {
 public:
  VmCondVar() = default;
  VmCondVar(const VmCondVar&) = delete;
  VmCondVar& operator=(const VmCondVar&) = delete;

  template <typename Lock>
  void Wait(Lock& lock) { impl_.wait(lock); }

  template <typename Lock, typename Predicate>
  void Wait(Lock& lock, Predicate pred) {
    impl_.wait(lock, std::move(pred));
  }

  template <typename Lock, typename Rep, typename Period>
  std::cv_status WaitFor(
      Lock& lock,
      const std::chrono::duration<Rep, Period>& duration) {
    return impl_.wait_for(lock, duration);
  }

  template <typename Lock, typename Rep, typename Period, typename Predicate>
  bool WaitFor(Lock& lock,
               const std::chrono::duration<Rep, Period>& duration,
               Predicate pred) {
    return impl_.wait_for(lock, duration, std::move(pred));
  }

  template <typename Lock, typename Clock, typename Duration>
  std::cv_status WaitUntil(
      Lock& lock,
      const std::chrono::time_point<Clock, Duration>& deadline) {
    return impl_.wait_until(lock, deadline);
  }

  template <typename Lock, typename Clock, typename Duration,
            typename Predicate>
  bool WaitUntil(Lock& lock,
                 const std::chrono::time_point<Clock, Duration>& deadline,
                 Predicate pred) {
    return impl_.wait_until(lock, deadline, std::move(pred));
  }

  void NotifyOne() noexcept { impl_.notify_one(); }
  void NotifyAll() noexcept { impl_.notify_all(); }

  template <typename Lock>
  void wait(Lock& lock) { Wait(lock); }
  template <typename Lock, typename Predicate>
  void wait(Lock& lock, Predicate pred) {
    Wait(lock, std::move(pred));
  }
  template <typename Lock, typename Rep, typename Period>
  std::cv_status wait_for(
      Lock& lock,
      const std::chrono::duration<Rep, Period>& duration) {
    return WaitFor(lock, duration);
  }
  template <typename Lock, typename Rep, typename Period, typename Predicate>
  bool wait_for(Lock& lock,
                const std::chrono::duration<Rep, Period>& duration,
                Predicate pred) {
    return WaitFor(lock, duration, std::move(pred));
  }
  template <typename Lock, typename Clock, typename Duration>
  std::cv_status wait_until(
      Lock& lock,
      const std::chrono::time_point<Clock, Duration>& deadline) {
    return WaitUntil(lock, deadline);
  }
  template <typename Lock, typename Clock, typename Duration,
            typename Predicate>
  bool wait_until(Lock& lock,
                  const std::chrono::time_point<Clock, Duration>& deadline,
                  Predicate pred) {
    return WaitUntil(lock, deadline, std::move(pred));
  }
  void notify_one() noexcept { NotifyOne(); }
  void notify_all() noexcept { NotifyAll(); }

 private:
  std::condition_variable_any impl_;
};

}  // namespace nestvm::runtime_lib
