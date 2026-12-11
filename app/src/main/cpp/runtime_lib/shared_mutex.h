// VM-owned shared mutex and shared-lock contract.
#pragma once

#include <shared_mutex>

#include "runtime_lib/mutex.h"

namespace dexvm::runtime_lib {

class VmSharedMutex {
 public:
  VmSharedMutex() = default;
  VmSharedMutex(const VmSharedMutex&) = delete;
  VmSharedMutex& operator=(const VmSharedMutex&) = delete;

  void Lock() noexcept { impl_.lock(); }
  bool TryLock() noexcept { return impl_.try_lock(); }
  void Unlock() noexcept { impl_.unlock(); }

  void LockShared() noexcept { impl_.lock_shared(); }
  bool TryLockShared() noexcept { return impl_.try_lock_shared(); }
  void UnlockShared() noexcept { impl_.unlock_shared(); }

  void lock() noexcept { Lock(); }
  bool try_lock() noexcept { return TryLock(); }
  void unlock() noexcept { Unlock(); }
  void lock_shared() noexcept { LockShared(); }
  bool try_lock_shared() noexcept { return TryLockShared(); }
  void unlock_shared() noexcept { UnlockShared(); }

 private:
  std::shared_mutex impl_;
};

class VmSharedLock {
 public:
  explicit VmSharedLock(VmSharedMutex& mutex, bool defer = false) noexcept
      : mutex_(&mutex), owns_(false) {
    if (!defer) Lock();
  }

  VmSharedLock(const VmSharedLock&) = delete;
  VmSharedLock& operator=(const VmSharedLock&) = delete;

  VmSharedLock(VmSharedLock&& other) noexcept
      : mutex_(other.mutex_), owns_(other.owns_) {
    other.mutex_ = nullptr;
    other.owns_ = false;
  }

  VmSharedLock& operator=(VmSharedLock&& other) noexcept {
    if (this == &other) return *this;
    if (owns_) Unlock();
    mutex_ = other.mutex_;
    owns_ = other.owns_;
    other.mutex_ = nullptr;
    other.owns_ = false;
    return *this;
  }

  ~VmSharedLock() {
    if (owns_) Unlock();
  }

  void Lock() noexcept {
    if (owns_ || mutex_ == nullptr) return;
    mutex_->LockShared();
    owns_ = true;
  }

  bool TryLock() noexcept {
    if (owns_ || mutex_ == nullptr) return false;
    owns_ = mutex_->TryLockShared();
    return owns_;
  }

  void Unlock() noexcept {
    if (!owns_ || mutex_ == nullptr) return;
    owns_ = false;
    mutex_->UnlockShared();
  }

  void lock() noexcept { Lock(); }
  bool try_lock() noexcept { return TryLock(); }
  void unlock() noexcept { Unlock(); }
  bool OwnsLock() const noexcept { return owns_; }
  explicit operator bool() const noexcept { return owns_; }

 private:
  VmSharedMutex* mutex_;
  bool owns_;
};

using VmSharedMutexUniqueLock = VmUniqueLockT<VmSharedMutex>;

}  // namespace dexvm::runtime_lib
