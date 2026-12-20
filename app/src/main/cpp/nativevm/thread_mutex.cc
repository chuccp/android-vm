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
int GuestThreadManager::MutexAttrInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutex_attributes_[address] = GuestMutexAttributes{};
  return 0;
}

int GuestThreadManager::MutexAttrDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutex_attributes_.erase(address);
  return 0;
}

int GuestThreadManager::MutexAttrSetType(uint64_t address, int type) {
  if (type < 0 || type > 2)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  found->second.type = type;
  return 0;
}

int GuestThreadManager::MutexAttrGetType(uint64_t address, int *type) const {
  if (type == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  *type = found->second.type;
  return 0;
}

int GuestThreadManager::MutexAttrSetProtocol(uint64_t address, int protocol) {
  if (protocol != 0 && protocol != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  found->second.protocol = protocol;
  return 0;
}

int GuestThreadManager::MutexAttrGetProtocol(uint64_t address,
                                             int *protocol) const {
  if (protocol == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  *protocol = found->second.protocol;
  return 0;
}

int GuestThreadManager::MutexAttrSetPshared(uint64_t address, int pshared) {
  if (pshared != 0 && pshared != 1)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  found->second.pshared = pshared;
  return 0;
}

int GuestThreadManager::MutexAttrGetPshared(uint64_t address,
                                            int *pshared) const {
  if (pshared == nullptr)
    return EINVAL;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = mutex_attributes_.find(address);
  if (found == mutex_attributes_.end())
    return EINVAL;
  *pshared = found->second.pshared;
  return 0;
}

int GuestThreadManager::MutexInit(uint64_t address, int type, bool robust,
                                  int protocol) {
  if (address == 0)
    return EINVAL;
  auto state = std::make_shared<GuestMutexState>();
  state->type = type;
  state->protocol = protocol;
  state->robust = robust;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutexes_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::MutexDestroy(uint64_t address) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end())
      return 0;
    state = found->second;
  }
  if (!state->native.try_lock())
    return EBUSY;
  if (state->owner_tid != 0) {
    state->native.unlock();
    return EBUSY;
  }
  state->native.unlock();
  std::lock_guard<std::mutex> lock(sync_mutex_);
  mutexes_.erase(address);
  return 0;
}

int GuestThreadManager::AcquireMutex(
    uint64_t address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline, bool timed,
    bool nonblocking) {
  if (address == 0 || thread == nullptr)
    return EINVAL;
  std::unique_ptr<GuestBlockSafeScope> block_scope;
  if (!nonblocking) block_scope.reset(new GuestBlockSafeScope());
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = mutexes_[address];
    if (!entry)
      entry = std::make_shared<GuestMutexState>();
    state = entry;
  }
  for (;;) {
    if (thread->should_cancel_at_point())
      return ECANCELED;
    if (state->not_recoverable)
      return ENOTRECOVERABLE;
    bool acquired = false;
    if (nonblocking) {
      acquired = state->native.try_lock();
    } else if (timed) {
      acquired = state->native.try_lock_until(
          std::min(deadline, std::chrono::system_clock::now() +
                                 kCancellationPollInterval));
    } else {
      acquired = state->native.try_lock_for(kCancellationPollInterval);
    }
    if (!acquired) {
      if (nonblocking)
        return EBUSY;
      if (timed && std::chrono::system_clock::now() >= deadline) {
        return ETIMEDOUT;
      }
      continue;
    }
    if (state->not_recoverable) {
      state->native.unlock();
      return ENOTRECOVERABLE;
    }
    if (state->owner_tid == thread->tid() && state->type != 1) {
      state->native.unlock();
      return nonblocking ? EBUSY : EDEADLK;
    }
    if (state->owner_tid == thread->tid()) {
      ++state->depth;
    } else {
      state->owner_tid = thread->tid();
      state->depth = 1;
    }
    return state->inconsistent ? EOWNERDEAD : 0;
  }
}

int GuestThreadManager::MutexLock(uint64_t address, GuestThread *thread) {
  return AcquireMutex(address, thread,
                      std::chrono::system_clock::time_point::max(), false,
                      false);
}

int GuestThreadManager::MutexTryLock(uint64_t address, GuestThread *thread) {
  return AcquireMutex(address, thread,
                      std::chrono::system_clock::time_point::max(), false,
                      true);
}

int GuestThreadManager::MutexTimedLock(
    uint64_t address, GuestThread *thread,
    std::chrono::system_clock::time_point deadline) {
  return AcquireMutex(address, thread, deadline, true, false);
}

int GuestThreadManager::MutexUnlock(uint64_t address, GuestThread *thread) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end() || thread == nullptr)
      return EPERM;
    state = found->second;
  }
  if (state->owner_tid != thread->tid() || state->depth == 0)
    return EPERM;
  --state->depth;
  const bool needs_recovery_check =
      state->depth == 0 && state->inconsistent && state->robust;
  if (state->depth == 0) {
    state->owner_tid = 0;
    if (needs_recovery_check) {
      state->inconsistent = false;
      state->not_recoverable = true;
    }
  }
  state->native.unlock();
  return needs_recovery_check ? ENOTRECOVERABLE : 0;
}

int GuestThreadManager::MutexConsistent(uint64_t address, GuestThread *thread) {
  std::shared_ptr<GuestMutexState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = mutexes_.find(address);
    if (found == mutexes_.end() || thread == nullptr)
      return EINVAL;
    state = found->second;
  }
  if (state->owner_tid != thread->tid() || !state->inconsistent) {
    return EPERM;
  }
  state->inconsistent = false;
  return 0;
}

void GuestThreadManager::ReleaseThreadResources(GuestThread *thread) {
  if (thread == nullptr)
    return;
  std::lock_guard<std::mutex> lock(sync_mutex_);
  for (auto &entry : mutexes_) {
    GuestMutexState &state = *entry.second;
    if (state.owner_tid != thread->tid())
      continue;
    const unsigned depth = state.depth;
    state.owner_tid = 0;
    state.depth = 0;
    if (state.robust) {
      state.inconsistent = true;
    }
    for (unsigned i = 0; i < depth; ++i)
      state.native.unlock();
  }
}

int GuestThreadManager::SpinInit(uint64_t address) {
  if (address == 0)
    return EINVAL;
  auto state = std::make_shared<GuestSpinState>();
  std::lock_guard<std::mutex> lock(sync_mutex_);
  spinlocks_[address] = std::move(state);
  return 0;
}

int GuestThreadManager::SpinDestroy(uint64_t address) {
  std::lock_guard<std::mutex> lock(sync_mutex_);
  auto found = spinlocks_.find(address);
  if (found == spinlocks_.end())
    return 0;
  if (found->second->locked.test(std::memory_order_acquire))
    return EBUSY;
  spinlocks_.erase(found);
  return 0;
}

int GuestThreadManager::SpinLock(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = spinlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestSpinState>();
    state = entry;
  }
  while (state->locked.test_and_set(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  return 0;
}

int GuestThreadManager::SpinTryLock(uint64_t address) {
  if (address == 0)
    return EINVAL;
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto &entry = spinlocks_[address];
    if (!entry)
      entry = std::make_shared<GuestSpinState>();
    state = entry;
  }
  return state->locked.test_and_set(std::memory_order_acquire) ? EBUSY : 0;
}

int GuestThreadManager::SpinUnlock(uint64_t address) {
  std::shared_ptr<GuestSpinState> state;
  {
    std::lock_guard<std::mutex> lock(sync_mutex_);
    auto found = spinlocks_.find(address);
    if (found == spinlocks_.end())
      return EINVAL;
    state = found->second;
  }
  if (!state->locked.test(std::memory_order_relaxed))
    return EPERM;
  state->locked.clear(std::memory_order_release);
  return 0;
}

} // namespace dexvm::nativevm
