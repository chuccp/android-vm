// VM-owned atomic contract.
//
// C++/OS atomics are implementation backends. Callers use VmMemoryOrder so
// Java-visible ordering remains explicit and can be validated on every ABI.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <type_traits>

namespace nestvm::runtime_lib {

enum class VmMemoryOrder : uint8_t {
  kRelaxed,
  kConsume,
  kAcquire,
  kRelease,
  kAcqRel,
  kSeqCst,
};

constexpr std::memory_order ToHostMemoryOrder(VmMemoryOrder order) noexcept {
  switch (order) {
    case VmMemoryOrder::kRelaxed:
      return std::memory_order_relaxed;
    case VmMemoryOrder::kConsume:
      return std::memory_order_consume;
    case VmMemoryOrder::kAcquire:
      return std::memory_order_acquire;
    case VmMemoryOrder::kRelease:
      return std::memory_order_release;
    case VmMemoryOrder::kAcqRel:
      return std::memory_order_acq_rel;
    case VmMemoryOrder::kSeqCst:
      return std::memory_order_seq_cst;
  }
  std::abort();
}

constexpr bool IsFailureOrderValid(VmMemoryOrder order) noexcept {
  return order != VmMemoryOrder::kRelease &&
         order != VmMemoryOrder::kAcqRel;
}

inline std::memory_order ToHostFailureOrder(VmMemoryOrder order) noexcept {
  if (!IsFailureOrderValid(order)) std::abort();
  return ToHostMemoryOrder(order);
}

template <typename T>
class VmAtomic {
  static_assert(std::is_trivially_copyable_v<T>,
                "VmAtomic requires a trivially copyable value");

 public:
  using value_type = T;

  constexpr VmAtomic() noexcept : value_(T{}) {}
  constexpr explicit VmAtomic(T desired) noexcept : value_(desired) {}

  VmAtomic(const VmAtomic&) = delete;
  VmAtomic& operator=(const VmAtomic&) = delete;

  T Load(VmMemoryOrder order = VmMemoryOrder::kSeqCst) const noexcept {
    return value_.load(ToHostMemoryOrder(order));
  }

  void Store(T desired,
             VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    value_.store(desired, ToHostMemoryOrder(order));
  }

  T Exchange(T desired,
             VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    return value_.exchange(desired, ToHostMemoryOrder(order));
  }

  bool CompareExchangeStrong(
      T& expected, T desired,
      VmMemoryOrder success = VmMemoryOrder::kSeqCst,
      VmMemoryOrder failure = VmMemoryOrder::kSeqCst) noexcept {
    return value_.compare_exchange_strong(
        expected, desired, ToHostMemoryOrder(success),
        ToHostFailureOrder(failure));
  }

  bool CompareExchangeWeak(
      T& expected, T desired,
      VmMemoryOrder success = VmMemoryOrder::kSeqCst,
      VmMemoryOrder failure = VmMemoryOrder::kSeqCst) noexcept {
    return value_.compare_exchange_weak(
        expected, desired, ToHostMemoryOrder(success),
        ToHostFailureOrder(failure));
  }

  template <typename U = T>
    requires std::is_integral_v<U>
  T FetchAdd(T operand,
             VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    return value_.fetch_add(operand, ToHostMemoryOrder(order));
  }

  template <typename U = T>
    requires std::is_integral_v<U>
  T FetchSub(T operand,
             VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    return value_.fetch_sub(operand, ToHostMemoryOrder(order));
  }

  template <typename U = T>
    requires std::is_integral_v<U>
  T FetchAnd(T operand,
             VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    return value_.fetch_and(operand, ToHostMemoryOrder(order));
  }

  template <typename U = T>
    requires std::is_integral_v<U>
  T FetchOr(T operand,
            VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    return value_.fetch_or(operand, ToHostMemoryOrder(order));
  }

  template <typename U = T>
    requires std::is_integral_v<U>
  T FetchXor(T operand,
             VmMemoryOrder order = VmMemoryOrder::kSeqCst) noexcept {
    return value_.fetch_xor(operand, ToHostMemoryOrder(order));
  }

  bool IsLockFree() const noexcept { return value_.is_lock_free(); }
  static constexpr bool IsAlwaysLockFree() noexcept {
    return std::atomic<T>::is_always_lock_free;
  }

 private:
  std::atomic<T> value_;
};

}  // namespace nestvm::runtime_lib
