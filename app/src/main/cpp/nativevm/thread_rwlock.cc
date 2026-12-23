#include "nativevm/vm_thread.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

#include "nativevm/thread_internal.h"


extern "C" void NestVmGuestNativeBlockBegin();
extern "C" void NestVmGuestNativeBlockEnd();
namespace {
struct GuestBlockSafeScope {
  GuestBlockSafeScope() { NestVmGuestNativeBlockBegin(); }
  ~GuestBlockSafeScope() { NestVmGuestNativeBlockEnd(); }
};
}

namespace nestvm::nativevm {
int GuestThreadManager::RwLockInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  rwlocks_[address] = std::make_shared<GuestRwLockState>();
  return 0;
}

int GuestThreadManager::RwLockDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlocks_.find(address);
  if (found == rwlocks_.end())
    return 0;
  std::lock_guard<std::mutex> state_lock(found->second->gate);
  if (found->second->readers != 0 || found->second->writer_tid != 0)
    return EBUSY;
  rwlocks_.erase(found);
  return 0;
}

int GuestThreadManager::RwLockReadLock(uint64_t address, GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = rwlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  GuestBlockSafeScope block_scope;
  if (thread->should_cancel_at_point())
    return ECANCELED;
  if (state->writer_tid == thread->tid())
    return EDEADLK;
  state->changed.wait(lock, [&] {
    return state->writer_tid == 0 || thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point())
    return ECANCELED;
  ++state->readers;
  return 0;
}

int GuestThreadManager::RwLockTimedReadLock(
    uint64_t address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = rwlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  GuestBlockSafeScope block_scope;
  if (thread->should_cancel_at_point())
    return ECANCELED;
  if (state->writer_tid == thread->tid())
    return EDEADLK;
  while (state->writer_tid != 0) {
    if (thread->should_cancel_at_point())
      return ECANCELED;
    if (state->changed.wait_until(lock, deadline) == std::cv_status::timeout &&
        state->writer_tid != 0) {
      return ETIMEDOUT;
    }
  }
  ++state->readers;
  return 0;
}

int GuestThreadManager::RwLockTryReadLock(uint64_t address,
                                          GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = rwlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->writer_tid == thread->tid())
    return EDEADLK;
  if (state->writer_tid != 0)
    return EBUSY;
  ++state->readers;
  return 0;
}

int GuestThreadManager::RwLockWriteLock(uint64_t address, GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = rwlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  GuestBlockSafeScope block_scope;
  if (thread->should_cancel_at_point())
    return ECANCELED;
  if (state->writer_tid == thread->tid())
    return EDEADLK;
  state->changed.wait(lock, [&] {
    return (state->writer_tid == 0 && state->readers == 0) ||
           thread->should_cancel_at_point();
  });
  if (thread->should_cancel_at_point())
    return ECANCELED;
  state->writer_tid = thread->tid();
  return 0;
}

int GuestThreadManager::RwLockTimedWriteLock(
    uint64_t address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = rwlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::unique_lock<std::mutex> lock(state->gate);
  GuestBlockSafeScope block_scope;
  if (thread->should_cancel_at_point())
    return ECANCELED;
  if (state->writer_tid == thread->tid())
    return EDEADLK;
  while (state->writer_tid != 0 || state->readers != 0) {
    if (thread->should_cancel_at_point())
      return ECANCELED;
    if (state->changed.wait_until(lock, deadline) == std::cv_status::timeout &&
        (state->writer_tid != 0 || state->readers != 0)) {
      return ETIMEDOUT;
    }
  }
  state->writer_tid = thread->tid();
  return 0;
}

int GuestThreadManager::RwLockTryWriteLock(uint64_t address,
                                           GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = rwlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestRwLockState>();
    state = entry;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->writer_tid == thread->tid())
    return EDEADLK;
  if (state->writer_tid != 0 || state->readers != 0)
    return EBUSY;
  state->writer_tid = thread->tid();
  return 0;
}

int GuestThreadManager::RwLockUnlock(uint64_t address, GuestThread *thread) {
  if (thread == nullptr)
    return EINVAL;
  std::shared_ptr<GuestRwLockState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = rwlocks_.find(address);
    if (found == rwlocks_.end())
      return EPERM;
    state = found->second;
  }
  std::lock_guard<std::mutex> lock(state->gate);
  if (state->writer_tid == thread->tid()) {
    state->writer_tid = 0;
    state->changed.notify_all();
    return 0;
  }
  if (state->readers == 0)
    return EPERM;
  --state->readers;
  if (state->readers == 0)
    state->changed.notify_all();
  return 0;
}

int GuestThreadManager::RwLockAttrInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  rwlock_attributes_[address] = GuestRwLockAttributes{};
  return 0;
}

int GuestThreadManager::RwLockAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  rwlock_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::RwLockAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end())
    return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::RwLockAttrGetPshared(uint64_t address,
                                             int *pshared) const {
  if (pshared == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end())
    return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::RwLockAttrSetKind(uint64_t address, int kind) {
  if (kind != 0 && kind != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end())
    return EINVAL;
  found->second.kind = kind;
  return 0;
}

int GuestThreadManager::RwLockAttrGetKind(uint64_t address, int *kind) const {
  if (kind == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = rwlock_attributes_.find(address);
  if (found == rwlock_attributes_.end())
    return EINVAL;
  *kind = found->second.kind;
  return 0;
}

} // namespace nestvm::nativevm
