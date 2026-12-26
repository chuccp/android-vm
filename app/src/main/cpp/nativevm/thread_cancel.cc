#include "nativevm/vm_thread.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

#include "nativevm/thread_internal.h"

namespace nestvm::nativevm {

namespace {

constexpr int kCancelEnable = 0;
constexpr int kCancelDisable = 1;
constexpr int kCancelDeferred = 0;
constexpr int kCancelAsynchronous = 1;

} // namespace

int GuestThreadManager::Cancel(GuestThread *thread) {
  if (thread == nullptr)
    return ESRCH;
  thread->cancellation_requested_.store(true, std::memory_order_release);
  BumpNativeCancellationEpoch();
  thread->completion_cv_.notify_all();
  futex_table_.Cancel(thread);
  NotifyCancellationWaiters();
  return 0;
}

int GuestThreadManager::TestCancel(GuestThread *thread) const {
  return thread != nullptr && thread->should_cancel_at_point() ? ECANCELED : 0;
}

int GuestThreadManager::SetCancelState(GuestThread *thread, int state,
                                       int *old_state) {
  if (thread == nullptr)
    return ESRCH;
  if (state != kCancelEnable && state != kCancelDisable)
    return EINVAL;
  if (old_state != nullptr) {
    *old_state =
        thread->cancellation_enabled() ? kCancelEnable : kCancelDisable;
  }
  thread->cancellation_enabled_.store(state == kCancelEnable,
                                      std::memory_order_release);
  BumpNativeCancellationEpoch();
  return 0;
}

int GuestThreadManager::SetCancelType(GuestThread *thread, int type,
                                      int *old_type) {
  if (thread == nullptr)
    return ESRCH;
  if (type != kCancelDeferred && type != kCancelAsynchronous)
    return EINVAL;
  if (old_type != nullptr) {
    *old_type = thread->asynchronous_cancellation() ? kCancelAsynchronous
                                                    : kCancelDeferred;
  }
  thread->asynchronous_cancellation_.store(type == kCancelAsynchronous,
                                           std::memory_order_release);
  BumpNativeCancellationEpoch();
  return 0;
}

int GuestThreadManager::PushCleanup(GuestThread *thread, uint64_t node,
                                    uint64_t routine, uint64_t argument) {
  if (thread == nullptr)
    return ESRCH;
  if (node == 0 || routine == 0)
    return EINVAL;
  uint64_t previous = 0;
  {
    std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
    if (!thread->cleanup_handlers_.empty()) {
      previous = thread->cleanup_handlers_.back().node;
    }
  }
  if (!address_space_.WriteU64(node, previous) ||
      !address_space_.WriteU64(node + 8, routine) ||
      !address_space_.WriteU64(node + 16, argument)) {
    return EFAULT;
  }
  std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
  thread->cleanup_handlers_.push_back({node, routine, argument});
  return 0;
}

int GuestThreadManager::PopCleanup(GuestThread *thread, uint64_t node,
                                   bool execute, A64Cpu &cpu,
                                   std::string *error) {
  if (thread == nullptr)
    return ESRCH;
  GuestCleanupHandler handler;
  {
    std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
    if (thread->cleanup_handlers_.empty() ||
        thread->cleanup_handlers_.back().node != node) {
      return EINVAL;
    }
    handler = thread->cleanup_handlers_.back();
    thread->cleanup_handlers_.pop_back();
  }
  if (!execute)
    return 0;
  A64CallResult result = cpu.CallNested(handler.routine, {handler.argument});
  if (!result.ok) {
    if (error != nullptr)
      *error = result.error;
    return EINVAL;
  }
  return 0;
}

bool GuestThreadManager::RunCleanupHandlers(GuestThread *thread, A64Cpu &cpu,
                                            std::string *error) {
  if (thread == nullptr)
    return false;
  const bool cancellation_was_enabled = thread->cancellation_enabled();
  thread->cancellation_enabled_.store(false, std::memory_order_release);
  for (;;) {
    GuestCleanupHandler handler;
    {
      std::lock_guard<std::mutex> lock(thread->cleanup_mutex_);
      if (thread->cleanup_handlers_.empty())
        break;
      handler = thread->cleanup_handlers_.back();
      thread->cleanup_handlers_.pop_back();
    }
    A64CallResult result = cpu.CallNested(handler.routine, {handler.argument});
    if (!result.ok) {
      thread->cancellation_enabled_.store(cancellation_was_enabled,
                                          std::memory_order_release);
      if (error != nullptr)
        *error = result.error;
      return false;
    }
  }
  thread->cancellation_enabled_.store(cancellation_was_enabled,
                                      std::memory_order_release);
  return true;
}

} // namespace nestvm::nativevm
