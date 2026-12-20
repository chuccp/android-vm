#include "nativevm/guest_thread.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

#include "nativevm/thread_internal.h"


extern "C" void DexVmGuestNativeBlockBegin();
extern "C" void DexVmGuestNativeBlockEnd();
namespace {
struct GuestBlockSafeScope {
  GuestBlockSafeScope() { DexVmGuestNativeBlockBegin(); }
  ~GuestBlockSafeScope() { DexVmGuestNativeBlockEnd(); }
};
}

namespace dexvm::nativevm {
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

int GuestThreadManager::CondWait(uint64_t cond, uint64_t mutex_address,
                                 GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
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
  condition->native.wait(lock, [&] {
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
  return 0;
}

int GuestThreadManager::CondTimedWait(
    uint64_t cond, uint64_t mutex_address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr)
    return EINVAL;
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
    if (found == conditions_.end())
      return 0;
    state = found->second;
  }
  state->generation.fetch_add(1, std::memory_order_acq_rel);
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
  state->native.notify_all();
  return 0;
}

} // namespace dexvm::nativevm
