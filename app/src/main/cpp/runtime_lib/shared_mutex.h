// VM-owned shared mutex and shared-lock contract.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>

#include "runtime_lib/mutex.h"

namespace nestvm::runtime_lib {

// VM 自有读写锁（对齐 std::shared_mutex 接口语义：读共享/写独占/写者优先）。
//
// 快路径只用一次原子 CAS 维护 64 位 state（bit63=写持有，[32..46]=等待写者数，
// [47..62]=等待读者数，[0..31]=读者数）：无竞争时不触碰 std::mutex/条件变量，
// 也不做任何系统调用；释放时只有 state 里确有等待者才进入慢路径 notify。
// 旧实现直接包 std::shared_mutex，libc++ 的 unlock 在 state 非零时无条件
// pthread_cond_broadcast，而 Heap::Alloc 每次分配都取独占锁，海量分配下变成
// 每分配 1~2 次 futex_wake 系统调用（perf 显示 try_to_wake_up 占主线程采样近 10%）。
class VmSharedMutex {
 public:
  VmSharedMutex() = default;
  VmSharedMutex(const VmSharedMutex&) = delete;
  VmSharedMutex& operator=(const VmSharedMutex&) = delete;

  void Lock() noexcept { LockExclusive(); }
  bool TryLock() noexcept { return TryLockExclusive(); }
  void Unlock() noexcept { UnlockExclusive(); }

  void LockShared() noexcept { LockSharedImpl(); }
  bool TryLockShared() noexcept { return TryLockSharedImpl(); }
  void UnlockShared() noexcept { UnlockSharedImpl(); }

  void lock() noexcept { Lock(); }
  bool try_lock() noexcept { return TryLock(); }
  void unlock() noexcept { Unlock(); }
  void lock_shared() noexcept { LockShared(); }
  bool try_lock_shared() noexcept { return TryLockShared(); }
  void unlock_shared() noexcept { UnlockShared(); }

 private:
  static constexpr uint64_t kWriterBit = 1ull << 63;
  static constexpr uint64_t kReadersMask = 0xFFFFFFFFull;
  static constexpr int kWritersWaitShift = 32;
  static constexpr uint64_t kWritersWaitInc = 1ull << kWritersWaitShift;
  static constexpr uint64_t kWritersWaitMask = 0x7FFFull << kWritersWaitShift;
  static constexpr int kReadersWaitShift = 47;
  static constexpr uint64_t kReadersWaitInc = 1ull << kReadersWaitShift;
  static constexpr uint64_t kReadersWaitMask = 0xFFFFull << kReadersWaitShift;
  static constexpr uint64_t kMaxReaders = 0x7FFFFFFFull;

  static uint64_t WritersWaiting(uint64_t s) noexcept {
    return (s & kWritersWaitMask) >> kWritersWaitShift;
  }
  static uint64_t ReadersWaiting(uint64_t s) noexcept {
    return (s & kReadersWaitMask) >> kReadersWaitShift;
  }

  static void CpuRelax() noexcept {
#if defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#endif
  }

  // 短自旋重试：普通分配/类查表的临界区只有几十~几百纳秒，多核下等锁线程
  // 自旋几微秒即可拿到锁，不必登记为等待者陷入 futex_wait + 被 notify 唤醒
  // （旧行为每次 unlock 都 notify → 主线程大量采样落在 futex_wake/
  // try_to_wake_up 内核路径）。自旋预算耗尽后才进慢路径登记等待。
  static constexpr int kSpinIters = 128;

  void LockExclusive() noexcept {
    uint64_t s = state_.load(std::memory_order_relaxed);
    if (s == 0 &&
        state_.compare_exchange_strong(s, kWriterBit, std::memory_order_acquire,
                                       std::memory_order_relaxed)) {
      return;
    }
    for (int spin = 0; spin < kSpinIters; ++spin) {
      CpuRelax();
      s = state_.load(std::memory_order_relaxed);
      if (s == 0 &&
          state_.compare_exchange_weak(s, kWriterBit, std::memory_order_acquire,
                                       std::memory_order_relaxed)) {
        return;
      }
    }
    LockExclusiveSlow();
  }

  bool TryLockExclusive() noexcept {
    uint64_t s = state_.load(std::memory_order_relaxed);
    if (s != 0) return false;
    return state_.compare_exchange_strong(s, kWriterBit,
                                          std::memory_order_acquire,
                                          std::memory_order_relaxed);
  }

  __attribute__((noinline)) void LockExclusiveSlow() noexcept {
    std::unique_lock<std::mutex> lk(wait_mu_);
    state_.fetch_add(kWritersWaitInc, std::memory_order_seq_cst);
    for (;;) {
      uint64_t s = state_.load(std::memory_order_seq_cst);
      if ((s & (kWriterBit | kReadersMask)) == 0) {
        const uint64_t ns = s - kWritersWaitInc + kWriterBit;
        if (state_.compare_exchange_strong(s, ns, std::memory_order_acquire,
                                           std::memory_order_seq_cst)) {
          return;
        }
        continue;
      }
      writers_cv_.wait(lk);
    }
  }

  void UnlockExclusive() noexcept {
    uint64_t s = state_.load(std::memory_order_relaxed);
    uint64_t ns;
    for (;;) {
      ns = s & ~kWriterBit;
      if (state_.compare_exchange_strong(s, ns, std::memory_order_release,
                                         std::memory_order_relaxed)) {
        break;
      }
    }
    // 高 32 位全零 => 没有任何等待写者/读者，无需进入慢路径。
    if ((ns >> kWritersWaitShift) != 0) WakeAfterWriterUnlock();
  }

  __attribute__((noinline)) void WakeAfterWriterUnlock() noexcept {
    std::lock_guard<std::mutex> lk(wait_mu_);
    const uint64_t s = state_.load(std::memory_order_seq_cst);
    if ((s & kWriterBit) != 0) return;
    if (WritersWaiting(s) != 0) {
      // 写者优先：先放一个写者进来，它释放时会再唤醒排队读者。
      writers_cv_.notify_one();
    } else if (ReadersWaiting(s) != 0) {
      readers_cv_.notify_all();
    }
  }

  void LockSharedImpl() noexcept {
    uint64_t s = state_.load(std::memory_order_relaxed);
    for (;;) {
      if ((s & kWriterBit) != 0 || (s & kWritersWaitMask) != 0 ||
          (s & kReadersMask) >= kMaxReaders) {
        break;
      }
      if (state_.compare_exchange_weak(s, s + 1, std::memory_order_acquire,
                                       std::memory_order_relaxed)) {
        return;
      }
    }
    for (int spin = 0; spin < kSpinIters; ++spin) {
      CpuRelax();
      s = state_.load(std::memory_order_relaxed);
      if ((s & kWriterBit) == 0 && (s & kWritersWaitMask) == 0 &&
          (s & kReadersMask) < kMaxReaders &&
          state_.compare_exchange_weak(s, s + 1, std::memory_order_acquire,
                                       std::memory_order_relaxed)) {
        return;
      }
    }
    LockSharedSlow();
  }

  bool TryLockSharedImpl() noexcept {
    uint64_t s = state_.load(std::memory_order_relaxed);
    for (;;) {
      if ((s & kWriterBit) != 0 || (s & kWritersWaitMask) != 0 ||
          (s & kReadersMask) >= kMaxReaders) {
        return false;
      }
      if (state_.compare_exchange_weak(s, s + 1, std::memory_order_acquire,
                                       std::memory_order_relaxed)) {
        return true;
      }
    }
  }

  __attribute__((noinline)) void LockSharedSlow() noexcept {
    std::unique_lock<std::mutex> lk(wait_mu_);
    state_.fetch_add(kReadersWaitInc, std::memory_order_seq_cst);
    for (;;) {
      uint64_t s = state_.load(std::memory_order_seq_cst);
      if ((s & kWriterBit) == 0 && (s & kWritersWaitMask) == 0 &&
          (s & kReadersMask) < kMaxReaders) {
        const uint64_t ns = s - kReadersWaitInc + 1;
        if (state_.compare_exchange_strong(s, ns, std::memory_order_acquire,
                                           std::memory_order_seq_cst)) {
          return;
        }
        continue;
      }
      readers_cv_.wait(lk);
    }
  }

  void UnlockSharedImpl() noexcept {
    uint64_t s = state_.load(std::memory_order_relaxed);
    uint64_t ns;
    for (;;) {
      ns = s - 1;
      if (state_.compare_exchange_strong(s, ns, std::memory_order_release,
                                         std::memory_order_relaxed)) {
        break;
      }
    }
    if ((ns & kReadersMask) != 0) return;
    if (WritersWaiting(ns) == 0) return;
    WakeWriterAfterReaderDrain();
  }

  __attribute__((noinline)) void WakeWriterAfterReaderDrain() noexcept {
    std::lock_guard<std::mutex> lk(wait_mu_);
    const uint64_t s = state_.load(std::memory_order_seq_cst);
    if ((s & (kWriterBit | kReadersMask)) != 0) return;
    if (WritersWaiting(s) != 0) writers_cv_.notify_one();
  }

  std::atomic<uint64_t> state_{0};
  std::mutex wait_mu_;
  std::condition_variable writers_cv_;
  std::condition_variable readers_cv_;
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

}  // namespace nestvm::runtime_lib