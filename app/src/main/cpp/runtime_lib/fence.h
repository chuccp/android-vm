// VM-owned fence contract.
#pragma once

#include <atomic>

#include "runtime_lib/atomic.h"

namespace nestvm::runtime_lib {

class VmFence {
 public:
  VmFence() = delete;

  static void Acquire() noexcept {
    std::atomic_thread_fence(std::memory_order_acquire);
  }

  static void Release() noexcept {
    std::atomic_thread_fence(std::memory_order_release);
  }

  static void AcqRel() noexcept {
    std::atomic_thread_fence(std::memory_order_acq_rel);
  }

  static void SeqCst() noexcept {
    std::atomic_thread_fence(std::memory_order_seq_cst);
  }

  static void Thread(VmMemoryOrder order) noexcept {
    std::atomic_thread_fence(ToHostMemoryOrder(order));
  }

  static void Signal() noexcept {
    std::atomic_signal_fence(std::memory_order_seq_cst);
  }
};

}  // namespace nestvm::runtime_lib
