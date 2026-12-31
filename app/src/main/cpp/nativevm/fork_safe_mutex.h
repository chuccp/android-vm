#pragma once

#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <pthread.h>
#include <thread>

#if defined(__linux__) || defined(__ANDROID__)
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace nestvm::nativevm {

// 递归锁的 fork 安全实现：pthread 递归锁内部记录宿主 tid，fork 子进程后 tid 变化，
// 持锁线程解锁会失败导致后续再次加锁永久死锁。这里用自管状态 + pthread_self()
// 引用（fork 后当前线程的 pthread_t 指针保持不变），并在子进程复位时保留当前线程的
// 持有状态、清掉已消失线程的持有状态。
class ForkSafeRecursiveMutex {
 public:
  ForkSafeRecursiveMutex() = default;
  ForkSafeRecursiveMutex(const ForkSafeRecursiveMutex&) = delete;
  ForkSafeRecursiveMutex& operator=(const ForkSafeRecursiveMutex&) = delete;

  void lock() {
    const uintptr_t self = SelfOwner();
    for (;;) {
      uint32_t state = state_.load(std::memory_order_acquire);
      if (state == 0) {
        if (state_.compare_exchange_strong(state, 3,
                                           std::memory_order_acq_rel,
                                           std::memory_order_acquire)) {
          owner_.store(self, std::memory_order_relaxed);
          depth_ = 1;
          state_.store(1, std::memory_order_release);
          return;
        }
        continue;
      }
      if (state == 1 || state == 2) {
        if (owner_.load(std::memory_order_acquire) == self) {
          ++depth_;
          return;
        }
        if (state == 1) {
          uint32_t expected = 1;
          state_.compare_exchange_strong(expected, 2,
                                         std::memory_order_acq_rel,
                                         std::memory_order_relaxed);
        }
        Wait(state, 2);
        continue;
      }
      // 3: 另一个线程正在完成“占锁并写入 owner”的极短过渡。
      std::this_thread::yield();
    }
  }

  bool try_lock() {
    const uintptr_t self = SelfOwner();
    for (;;) {
      uint32_t state = state_.load(std::memory_order_acquire);
      if (state == 0) {
        if (state_.compare_exchange_strong(state, 3,
                                           std::memory_order_acq_rel,
                                           std::memory_order_acquire)) {
          owner_.store(self, std::memory_order_relaxed);
          depth_ = 1;
          state_.store(1, std::memory_order_release);
          return true;
        }
        continue;
      }
      if (state == 1 || state == 2) {
        if (owner_.load(std::memory_order_acquire) == self) {
          ++depth_;
          return true;
        }
        return false;
      }
      std::this_thread::yield();
    }
  }

  void unlock() {
    const uintptr_t self = SelfOwner();
    if (owner_.load(std::memory_order_relaxed) != self) return;
    if (depth_ > 1) {
      --depth_;
      return;
    }
    depth_ = 0;
    owner_.store(0, std::memory_order_relaxed);
    const uint32_t previous = state_.exchange(0, std::memory_order_release);
    if (previous == 2) Wake();
  }

  // 只能在 fork 子进程（只剩当前线程）中调用。
  void ResetAfterForkChild() {
    const uintptr_t self = SelfOwner();
    if (state_.load(std::memory_order_relaxed) == 0) return;
    if (owner_.load(std::memory_order_relaxed) == self) {
      // 当前线程仍持有：保留 depth，清掉可能继承下来的等待者标记。
      state_.store(1, std::memory_order_relaxed);
    } else {
      owner_.store(0, std::memory_order_relaxed);
      depth_ = 0;
      state_.store(0, std::memory_order_relaxed);
    }
  }

 private:
  static uintptr_t SelfOwner() {
    return static_cast<uintptr_t>(pthread_self());
  }

  void Wait(uint32_t observed, uint32_t expected) {
#if defined(__linux__) || defined(__ANDROID__)
    (void)observed;
    syscall(SYS_futex, reinterpret_cast<uint32_t*>(&state_),
            FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
#else
    (void)observed;
    (void)expected;
    std::this_thread::yield();
#endif
  }

  void Wake() {
#if defined(__linux__) || defined(__ANDROID__)
    // 必须唤醒全部等待者：只唤醒 1 个会丢唤醒。等待者在睡之前把 state_ 从 1
    // 置成 2；解锁时 previous==2 才 Wake(1)。被唤醒的那一个拿锁后 state_ 回到
    // 1（没人再把它置回 2），它解锁时 previous==1 不触发 Wake，剩下的等待者
    // 就再无唤醒来源，永久滞留在一把其实已经空闲的锁上。
    // 实测 dlsym 路径 module_mutex_ 上出现两个等待者，后到者永久睡死，
    // 而它当时持有 3 个 Java monitor，直接拖死 SecurityGuard 初始化与整条
    // 网络请求链（地图瓦片因此一个都发不出去）。
    syscall(SYS_futex, reinterpret_cast<uint32_t*>(&state_),
            FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0);
#endif
  }

  // 0=空闲 1=占用 2=占用且有等待者 3=占锁过渡态。
  std::atomic<uint32_t> state_{0};
  std::atomic<uintptr_t> owner_{0};
  uint32_t depth_ = 0;
};

}  // namespace nestvm::nativevm
