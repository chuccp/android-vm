// VM-owned mutex and unique-lock contract.
#pragma once

#include <mutex>

namespace nestvm::runtime_lib {

class VmMutex {
 public:
  VmMutex() = default;
  VmMutex(const VmMutex&) = delete;
  VmMutex& operator=(const VmMutex&) = delete;

  void Lock() noexcept { impl_.lock(); }
  bool TryLock() noexcept { return impl_.try_lock(); }
  void Unlock() noexcept { impl_.unlock(); }

  void lock() noexcept { Lock(); }
  bool try_lock() noexcept { return TryLock(); }
  void unlock() noexcept { Unlock(); }

 private:
  std::mutex impl_;
};

template <typename MutexT>
class VmUniqueLockT {
 public:
  explicit VmUniqueLockT(MutexT& mutex, bool defer = false) noexcept
      : mutex_(&mutex), owns_(false) {
    if (!defer) Lock();
  }

  VmUniqueLockT(const VmUniqueLockT&) = delete;
  VmUniqueLockT& operator=(const VmUniqueLockT&) = delete;

  VmUniqueLockT(VmUniqueLockT&& other) noexcept
      : mutex_(other.mutex_), owns_(other.owns_) {
    other.mutex_ = nullptr;
    other.owns_ = false;
  }

  VmUniqueLockT& operator=(VmUniqueLockT&& other) noexcept {
    if (this == &other) return *this;
    if (owns_) Unlock();
    mutex_ = other.mutex_;
    owns_ = other.owns_;
    other.mutex_ = nullptr;
    other.owns_ = false;
    return *this;
  }

  ~VmUniqueLockT() {
    if (owns_) Unlock();
  }

  void Lock() noexcept {
    if (owns_ || mutex_ == nullptr) return;
    mutex_->Lock();
    owns_ = true;
  }

  bool TryLock() noexcept {
    if (owns_) return false;
    if (mutex_ == nullptr) return false;
    owns_ = mutex_->TryLock();
    return owns_;
  }

  void Unlock() noexcept {
    if (!owns_ || mutex_ == nullptr) return;
    owns_ = false;
    mutex_->Unlock();
  }

  void lock() noexcept { Lock(); }
  bool try_lock() noexcept { return TryLock(); }
  void unlock() noexcept { Unlock(); }

  bool OwnsLock() const noexcept { return owns_; }
  explicit operator bool() const noexcept { return owns_; }

 private:
  MutexT* mutex_;
  bool owns_;
};

using VmUniqueLock = VmUniqueLockT<VmMutex>;

class VmLockGuard {
 public:
  explicit VmLockGuard(VmMutex& mutex) noexcept : mutex_(&mutex) {
    mutex_->Lock();
  }

  VmLockGuard(const VmLockGuard&) = delete;
  VmLockGuard& operator=(const VmLockGuard&) = delete;

  ~VmLockGuard() {
    if (mutex_ != nullptr) mutex_->Unlock();
  }

 private:
  VmMutex* mutex_;
};

}  // namespace nestvm::runtime_lib
