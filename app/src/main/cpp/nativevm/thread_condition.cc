#include "nativevm/vm_thread.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>
#include <unistd.h>
#include <atomic>
#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "nativevm/thread_internal.h"
#include "runtime_lib/diag_log.h"


extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();
namespace {
struct GuestBlockSafeScope {
  GuestBlockSafeScope() { NestVmGuestNativeBlockBegin(); }
  ~GuestBlockSafeScope() { NestVmGuestNativeBlockEnd(); }
};
}

namespace nestvm::nativevm {
namespace {
std::atomic<int> g_cond_dbg{0};
std::atomic<uint64_t> g_main_wait_cond{0};
void CondDbg(const char* op, uint64_t cond, uint64_t mutex, uint64_t gen) {
#if defined(__ANDROID__)
  if (::nestvm::runtime::VerboseDiagnosticsEnabled() &&
      g_cond_dbg.fetch_add(1, std::memory_order_relaxed) < 600) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmCond",
                        "%s cond=0x%llx mutex=0x%llx gen=%llu", op,
                        (unsigned long long)cond, (unsigned long long)mutex,
                        (unsigned long long)gen);
  }
#else
  (void)op; (void)cond; (void)mutex; (void)gen;
#endif
}
}
int GuestThreadManager::CondInit(uint64_t address) {
  return CondInit(address, 0);
}

int GuestThreadManager::CondInit(uint64_t address, int clock_id) {
  if (address == 0)
    return EINVAL;
  if (clock_id != 0 && clock_id != 1)
    return EINVAL;
  auto state = std::make_shared<GuestCondState>();
  state->clock_id = clock_id;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  conditions_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::CondDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  conditions_.erase(address);
  return 0;
}

int GuestThreadManager::CondGetClock(uint64_t address, int *clock_id) const {
  if (clock_id == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = conditions_.find(address);
  if (found == conditions_.end())
    return EINVAL;
  *clock_id = found->second->clock_id;
  return 0;
}

int GuestThreadManager::CondAttrInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  condition_attributes_[address] = GuestCondAttributes{};
  return 0;
}

int GuestThreadManager::CondAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  condition_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::CondAttrSetClock(uint64_t address, int clock_id) {
  if (clock_id != 0 && clock_id != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end())
    return EINVAL;
  found->second.clock_id = clock_id;
  return 0;
}

int GuestThreadManager::CondAttrGetClock(uint64_t address,
                                         int *clock_id) const {
  if (clock_id == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end())
    return EINVAL;
  *clock_id = found->second.clock_id;
  return 0;
}

int GuestThreadManager::CondAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end())
    return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::CondAttrGetPshared(uint64_t address,
                                           int *pshared) const {
  if (pshared == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = condition_attributes_.find(address);
  if (found == condition_attributes_.end())
    return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

static void CondErr(const char* why, uint64_t cond, uint64_t mutex, uint32_t tid, uint32_t owner, unsigned depth) {
#if defined(__ANDROID__)
  static std::atomic<int> logs{0};
  if (logs.fetch_add(1) < 60) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmCondErr",
                        "%s cond=0x%llx mutex=0x%llx tid=%u owner=%u depth=%u",
                        why, (unsigned long long)cond, (unsigned long long)mutex,
                        tid, owner, depth);
  }
#endif
}
int GuestThreadManager::CondWait(uint64_t cond, uint64_t mutex_address,
                                 GuestThread *thread) {
  if (thread == nullptr) {
    CondErr("thread_null", cond, mutex_address, 0, 0, 0);
    return EINVAL;
  }
  GuestBlockRecordScope block_record(this, thread->tid(), "cond", cond,
                                     mutex_address);
  std::shared_ptr<GuestCondState> condition;
  std::shared_ptr<GuestMutexState> mutex;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &cond_entry = conditions_[cond];
    if (!cond_entry)
      cond_entry = std::make_shared<GuestCondState>();
    condition = cond_entry;
    auto mutex_entry = mutexes_.find(mutex_address);
    if (mutex_entry == mutexes_.end()) {
      CondErr("mutex_missing", cond, mutex_address, thread->tid(), 0, 0);
      return EINVAL;
    }
    mutex = mutex_entry->second;
  }
  if (mutex->owner_tid != thread->tid() || mutex->depth != 1) {
    CondErr("not_owner", cond, mutex_address, thread->tid(), mutex->owner_tid, mutex->depth);
    return EPERM;
  }
  GuestBlockSafeScope block_scope;
  std::unique_lock<std::recursive_timed_mutex> lock(mutex->native,
                                                    std::adopt_lock);
  const uint64_t generation =
      condition->generation.load(std::memory_order_acquire);
  CondDbg("wait_enter", cond, mutex_address, generation);
  if (thread->is_main()) {
    g_main_wait_cond.store(cond, std::memory_order_release);
    __android_log_print(ANDROID_LOG_INFO, "NestVmCondMainEvt",
                        "wait_enter cond=0x%llx mutex=0x%llx gen=%llu",
                        (unsigned long long)cond, (unsigned long long)mutex_address,
                        (unsigned long long)generation);
  }
  mutex->owner_tid = 0;
  mutex->depth = 0;
  condition->native.wait(lock, [&] {
    return condition->generation.load(std::memory_order_acquire) !=
               generation ||
           thread->should_cancel_at_point();
  });
  CondDbg("wait_done", cond, mutex_address,
          condition->generation.load(std::memory_order_acquire));
  if (thread->is_main()) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmCondMainEvt",
                        "wait_done cond=0x%llx gen=%llu",
                        (unsigned long long)cond,
                        (unsigned long long)condition->generation.load(
                            std::memory_order_acquire));
  }
  if (thread->should_cancel_at_point()) {
    CondErr("cancel", cond, mutex_address, thread->tid(), mutex->owner_tid, mutex->depth);
    lock.unlock();
    return ECANCELED;
  }
  mutex->owner_tid = thread->tid();
  mutex->depth = 1;
  lock.release();
  return 0;
}

int GuestThreadManager::CondTimedWait(
    uint64_t cond, uint64_t mutex_address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr)
    return EINVAL;
  GuestBlockRecordScope block_record(this, thread->tid(), "cond", cond,
                                     mutex_address);
  std::shared_ptr<GuestCondState> condition;
  std::shared_ptr<GuestMutexState> mutex;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &cond_entry = conditions_[cond];
    if (!cond_entry)
      cond_entry = std::make_shared<GuestCondState>();
    condition = cond_entry;
    auto mutex_entry = mutexes_.find(mutex_address);
    if (mutex_entry == mutexes_.end())
      return EINVAL;
    mutex = mutex_entry->second;
  }
  if (mutex->owner_tid != thread->tid() || mutex->depth != 1)
    return EPERM;
  GuestBlockSafeScope block_scope;
  std::unique_lock<std::recursive_timed_mutex> lock(mutex->native,
                                                    std::adopt_lock);
  const uint64_t generation =
      condition->generation.load(std::memory_order_acquire);
  mutex->owner_tid = 0;
  mutex->depth = 0;
  const bool completed = condition->native.wait_until(lock, deadline, [&] {
    return condition->generation.load(std::memory_order_acquire) !=
               generation ||
           thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point()) {
    lock.unlock();
    return ECANCELED;
  }
  mutex->owner_tid = thread->tid();
  mutex->depth = 1;
  lock.release();
  return completed && condition->generation.load(std::memory_order_acquire) !=
                          generation
             ? 0
             : ETIMEDOUT;
}

int GuestThreadManager::CondSignal(uint64_t address) {
  std::shared_ptr<GuestCondState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = conditions_.find(address);
    if (found == conditions_.end()) {
      CondDbg("signal_miss", address, 0, 0);
      return 0;
    }
    state = found->second;
  }
  state->generation.fetch_add(1, std::memory_order_acq_rel);
  CondDbg("signal", address, 0, state->generation.load(std::memory_order_acquire));
#if defined(__ANDROID__)
  if (address == g_main_wait_cond.load(std::memory_order_acquire)) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmCondMainEvt",
                        "signal_main cond=0x%llx host_tid=%d gen=%llu",
                        (unsigned long long)address, (int)::gettid(),
                        (unsigned long long)state->generation.load(
                            std::memory_order_acquire));
  }
#endif
  state->native.notify_one();
  return 0;
}

int GuestThreadManager::CondBroadcast(uint64_t address) {
  std::shared_ptr<GuestCondState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = conditions_.find(address);
    if (found == conditions_.end())
      return 0;
    state = found->second;
  }
  state->generation.fetch_add(1, std::memory_order_acq_rel);
  CondDbg("broadcast", address, 0, state->generation.load(std::memory_order_acquire));
  state->native.notify_all();
  return 0;
}

} // namespace nestvm::nativevm
