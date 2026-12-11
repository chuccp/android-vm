// Guest Java facade intrinsics for VM-owned runtime primitives.
//
// Public Java classes own argument validation and lifecycle composition. This
// translation unit owns opaque native handles, GC pinning for VmAtomic values,
// and calls into the self-owned runtime_lib primitive implementations.

#include "core/builtins.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <new>
#include <unordered_map>

#include "core/builtins_api/runtime_primitives.h"
#include "core/builtins_api/thread.h"
#include "memory/heap.h"
#include "runtime_lib/primitives.h"

namespace dexvm::runtime {
namespace {

using dexvm::runtime_lib::CarrierThreadHandle;
using dexvm::runtime_lib::VmAtomic;
using dexvm::runtime_lib::VmCondVar;
using dexvm::runtime_lib::VmFence;
using dexvm::runtime_lib::VmMemoryOrder;
using dexvm::runtime_lib::VmMutex;
using dexvm::runtime_lib::VmSharedMutex;
using dexvm::runtime_lib::VmTimerQueue;
using dexvm::runtime_lib::VmTimerToken;

template <typename T>
T* NativeHandle(const Value* args, size_t n, bool* ok) {
  if (args == nullptr || n == 0 || args[0].l == 0) {
    *ok = false;
    return nullptr;
  }
  return reinterpret_cast<T*>(static_cast<uintptr_t>(args[0].l));
}

template <typename T>
bool RequireHandle(VMState& state, T* handle, bool* ok, const char* name) {
  if (handle != nullptr) return true;
  state.ThrowNew("Ljava/lang/IllegalStateException;",
                 std::string(name) + " handle is closed");
  *ok = false;
  return false;
}

Value LongResult(int64_t value, bool* ok) {
  Value result{};
  result.l = value;
  *ok = true;
  return result;
}

Value BoolResult(bool value, bool* ok) {
  Value result{};
  result.i = value ? 1 : 0;
  *ok = true;
  return result;
}

Value IntResult(int32_t value, bool* ok) {
  Value result{};
  result.i = value;
  *ok = true;
  return result;
}

struct AtomicPinState {
  uint32_t count = 0;
  dexvm::mem::Heap* heap = nullptr;
};

VmMutex g_atomic_pin_mutex;
std::unordered_map<void*, AtomicPinState> g_atomic_pins;

void PinAtomicValue(dexvm::mem::Heap* heap, void* value) {
  if (heap == nullptr || value == nullptr) return;
  dexvm::runtime_lib::VmLockGuard lock(g_atomic_pin_mutex);
  AtomicPinState& pin = g_atomic_pins[value];
  if (pin.count == 0) {
    pin.heap = heap;
    heap->Pin(value);
  }
  ++pin.count;
}

void UnpinAtomicValue(void* value) {
  if (value == nullptr) return;
  dexvm::runtime_lib::VmLockGuard lock(g_atomic_pin_mutex);
  auto it = g_atomic_pins.find(value);
  if (it == g_atomic_pins.end()) return;
  if (it->second.count > 1) {
    --it->second.count;
    return;
  }
  if (it->second.heap != nullptr) it->second.heap->Unpin(value);
  g_atomic_pins.erase(it);
}

struct AtomicHandle {
  explicit AtomicHandle(dexvm::mem::Heap* owner_heap) : heap(owner_heap) {}

  dexvm::mem::Heap* heap = nullptr;
  VmAtomic<void*> value;
};

struct MutexHandle {
  VmMutex mutex;
};

struct CondVarLock {
  explicit CondVarLock(VmMutex& value) : mutex(value) {}

  void lock() { mutex.Lock(); }
  void unlock() { mutex.Unlock(); }

  VmMutex& mutex;
};

struct CondVarHandle {
  VmCondVar condition;
  VmAtomic<uint64_t> signal_epoch{0};
};

struct SharedMutexHandle {
  VmSharedMutex mutex;
};

struct TimerQueueHandle {
  VmTimerQueue queue;
};

struct CarrierHandle {
  CarrierThreadHandle thread;
};

int64_t ThreadIdValue(std::thread::id id) {
  const size_t hashed = std::hash<std::thread::id>{}(id);
  return static_cast<int64_t>(hashed);
}

dexvm::runtime_lib::VmTimerTimePoint TimerDeadline(int64_t nanos) {
  return dexvm::runtime_lib::VmTimerTimePoint(std::chrono::nanoseconds(nanos));
}

}  // namespace

Value VmAtomicCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  AtomicHandle* handle = new (std::nothrow) AtomicHandle(state.heap);
  if (handle == nullptr) {
    ThrowOOM(state, "VmAtomic.nativeCreate");
    *ok = false;
    return Value{};
  }
  void* initial = n > 0 ? static_cast<void*>(args[0].ref) : nullptr;
  PinAtomicValue(state.heap, initial);
  handle->value.Store(initial);
  return LongResult(static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle)), ok);
}

Value VmAtomicGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  AtomicHandle* handle = NativeHandle<AtomicHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmAtomic")) return Value{};
  Value result{};
  result.ref = static_cast<ObjHeader*>(handle->value.Load(VmMemoryOrder::kAcquire));
  *ok = true;
  return result;
}

Value VmAtomicSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  AtomicHandle* handle = NativeHandle<AtomicHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmAtomic") || n < 2) {
    *ok = false;
    return Value{};
  }
  void* next = static_cast<void*>(args[1].ref);
  PinAtomicValue(handle->heap, next);
  void* previous = handle->value.Exchange(next, VmMemoryOrder::kRelease);
  UnpinAtomicValue(previous);
  *ok = true;
  return Value{};
}

Value VmAtomicGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  AtomicHandle* handle = NativeHandle<AtomicHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmAtomic") || n < 2) {
    *ok = false;
    return Value{};
  }
  void* next = static_cast<void*>(args[1].ref);
  PinAtomicValue(handle->heap, next);
  void* previous = handle->value.Exchange(next, VmMemoryOrder::kSeqCst);
  UnpinAtomicValue(previous);
  Value result{};
  result.ref = static_cast<ObjHeader*>(previous);
  *ok = true;
  return result;
}

Value VmAtomicCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  AtomicHandle* handle = NativeHandle<AtomicHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmAtomic") || n < 3) {
    *ok = false;
    return Value{};
  }
  void* expected = static_cast<void*>(args[1].ref);
  void* desired = static_cast<void*>(args[2].ref);
  PinAtomicValue(handle->heap, desired);
  void* observed = expected;
  const bool success = handle->value.CompareExchangeStrong(
      observed, desired, VmMemoryOrder::kSeqCst, VmMemoryOrder::kSeqCst);
  if (success) {
    UnpinAtomicValue(expected);
  } else {
    UnpinAtomicValue(desired);
  }
  return BoolResult(success, ok);
}

Value VmAtomicWeakCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  AtomicHandle* handle = NativeHandle<AtomicHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmAtomic") || n < 3) {
    *ok = false;
    return Value{};
  }
  void* expected = static_cast<void*>(args[1].ref);
  void* desired = static_cast<void*>(args[2].ref);
  PinAtomicValue(handle->heap, desired);
  void* observed = expected;
  const bool success = handle->value.CompareExchangeWeak(
      observed, desired, VmMemoryOrder::kSeqCst, VmMemoryOrder::kSeqCst);
  if (success) {
    UnpinAtomicValue(expected);
  } else {
    UnpinAtomicValue(desired);
  }
  return BoolResult(success, ok);
}

Value VmAtomicClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  AtomicHandle* handle = NativeHandle<AtomicHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmAtomic")) return Value{};
  void* value = handle->value.Load(VmMemoryOrder::kAcquire);
  UnpinAtomicValue(value);
  delete handle;
  *ok = true;
  return Value{};
}

Value VmFenceAcquire(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  VmFence::Acquire();
  *ok = true;
  return Value{};
}

Value VmFenceRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  VmFence::Release();
  *ok = true;
  return Value{};
}

Value VmFenceAcqRel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  VmFence::AcqRel();
  *ok = true;
  return Value{};
}

Value VmFenceSeqCst(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  VmFence::SeqCst();
  *ok = true;
  return Value{};
}

Value VmFenceSignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  VmFence::Signal();
  *ok = true;
  return Value{};
}

Value VmMutexCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  MutexHandle* handle = new (std::nothrow) MutexHandle();
  if (handle == nullptr) {
    ThrowOOM(state, "VmMutex.nativeCreate");
    *ok = false;
    return Value{};
  }
  return LongResult(static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle)), ok);
}

Value VmMutexLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  MutexHandle* handle = NativeHandle<MutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmMutex")) return Value{};
  handle->mutex.Lock();
  *ok = true;
  return Value{};
}

Value VmMutexTryLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  MutexHandle* handle = NativeHandle<MutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmMutex")) return Value{};
  return BoolResult(handle->mutex.TryLock(), ok);
}

Value VmMutexUnlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  MutexHandle* handle = NativeHandle<MutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmMutex")) return Value{};
  handle->mutex.Unlock();
  *ok = true;
  return Value{};
}

Value VmMutexClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  MutexHandle* handle = NativeHandle<MutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmMutex")) return Value{};
  delete handle;
  *ok = true;
  return Value{};
}

Value VmCondVarCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  CondVarHandle* handle = new (std::nothrow) CondVarHandle();
  if (handle == nullptr) {
    ThrowOOM(state, "VmCondVar.nativeCreate");
    *ok = false;
    return Value{};
  }
  return LongResult(static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle)), ok);
}

Value VmCondVarAwait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CondVarHandle* handle = NativeHandle<CondVarHandle>(args, n, ok);
  MutexHandle* mutex = n > 1
                           ? reinterpret_cast<MutexHandle*>(
                                 static_cast<uintptr_t>(args[1].l))
                           : nullptr;
  if (!RequireHandle(state, handle, ok, "VmCondVar") ||
      !RequireHandle(state, mutex, ok, "VmMutex")) {
    return Value{};
  }
  CondVarLock lock(mutex->mutex);
  const uint64_t epoch = handle->signal_epoch.Load(VmMemoryOrder::kAcquire);
  while (handle->signal_epoch.Load(VmMemoryOrder::kAcquire) == epoch) {
    if (VmTakeCurrentInterrupted()) {
      state.ThrowNew("Ljava/lang/InterruptedException;", "condition wait interrupted");
      *ok = false;
      return Value{};
    }
    handle->condition.WaitFor(lock, std::chrono::milliseconds(20));
  }
  *ok = true;
  return Value{};
}

Value VmCondVarAwaitTimeout(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)self;
  CondVarHandle* handle = NativeHandle<CondVarHandle>(args, n, ok);
  MutexHandle* mutex = n > 1
                           ? reinterpret_cast<MutexHandle*>(
                                 static_cast<uintptr_t>(args[1].l))
                           : nullptr;
  if (!RequireHandle(state, handle, ok, "VmCondVar") ||
      !RequireHandle(state, mutex, ok, "VmMutex") || n < 3) {
    *ok = false;
    return Value{};
  }
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(args[2].l);
  CondVarLock lock(mutex->mutex);
  const uint64_t epoch = handle->signal_epoch.Load(VmMemoryOrder::kAcquire);
  while (handle->signal_epoch.Load(VmMemoryOrder::kAcquire) == epoch) {
    if (VmTakeCurrentInterrupted()) {
      state.ThrowNew("Ljava/lang/InterruptedException;", "condition wait interrupted");
      *ok = false;
      return Value{};
    }
    if (std::chrono::steady_clock::now() >= deadline) return BoolResult(false, ok);
    handle->condition.WaitUntil(lock, deadline);
  }
  return BoolResult(true, ok);
}

Value VmCondVarSignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CondVarHandle* handle = NativeHandle<CondVarHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmCondVar")) return Value{};
  handle->signal_epoch.FetchAdd(1, VmMemoryOrder::kRelease);
  handle->condition.NotifyOne();
  *ok = true;
  return Value{};
}

Value VmCondVarSignalAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CondVarHandle* handle = NativeHandle<CondVarHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmCondVar")) return Value{};
  handle->signal_epoch.FetchAdd(1, VmMemoryOrder::kRelease);
  handle->condition.NotifyAll();
  *ok = true;
  return Value{};
}

Value VmCondVarClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CondVarHandle* handle = NativeHandle<CondVarHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmCondVar")) return Value{};
  handle->condition.NotifyAll();
  delete handle;
  *ok = true;
  return Value{};
}

Value VmSharedMutexCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  SharedMutexHandle* handle = new (std::nothrow) SharedMutexHandle();
  if (handle == nullptr) {
    ThrowOOM(state, "VmSharedMutex.nativeCreate");
    *ok = false;
    return Value{};
  }
  return LongResult(static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle)), ok);
}

Value VmSharedMutexLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  handle->mutex.Lock();
  *ok = true;
  return Value{};
}

Value VmSharedMutexTryLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  return BoolResult(handle->mutex.TryLock(), ok);
}

Value VmSharedMutexUnlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  handle->mutex.Unlock();
  *ok = true;
  return Value{};
}

Value VmSharedMutexLockShared(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  handle->mutex.LockShared();
  *ok = true;
  return Value{};
}

Value VmSharedMutexTryLockShared(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  return BoolResult(handle->mutex.TryLockShared(), ok);
}

Value VmSharedMutexUnlockShared(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  handle->mutex.UnlockShared();
  *ok = true;
  return Value{};
}

Value VmSharedMutexClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  SharedMutexHandle* handle = NativeHandle<SharedMutexHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmSharedMutex")) return Value{};
  delete handle;
  *ok = true;
  return Value{};
}

Value VmTimerQueueCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  TimerQueueHandle* handle = new (std::nothrow) TimerQueueHandle();
  if (handle == nullptr) {
    ThrowOOM(state, "VmTimerQueue.nativeCreate");
    *ok = false;
    return Value{};
  }
  return LongResult(static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle)), ok);
}

Value VmTimerQueueSchedule(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmTimerQueue") || n < 4) {
    *ok = false;
    return Value{};
  }
  const VmTimerToken token = handle->queue.Schedule(
      static_cast<uint64_t>(args[1].l), TimerDeadline(args[2].l),
      reinterpret_cast<void*>(static_cast<uintptr_t>(args[3].l)));
  return BoolResult(static_cast<bool>(token), ok);
}

Value VmTimerQueueCancel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmTimerQueue") || n < 2) {
    *ok = false;
    return Value{};
  }
  return BoolResult(handle->queue.CancelKey(static_cast<uint64_t>(args[1].l)), ok);
}

Value VmTimerQueuePollExpired(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  VArray* output = n > 2 ? reinterpret_cast<VArray*>(args[2].ref) : nullptr;
  if (!RequireHandle(state, handle, ok, "VmTimerQueue") || n < 3 ||
      output == nullptr || output->length < 3) {
    *ok = false;
    return Value{};
  }
  dexvm::runtime_lib::VmExpiredTimer expired;
  if (!handle->queue.PopExpired(TimerDeadline(args[1].l), &expired)) {
    return BoolResult(false, ok);
  }
  const int64_t values[3] = {
      static_cast<int64_t>(expired.token.key),
      static_cast<int64_t>(expired.token.generation),
      static_cast<int64_t>(reinterpret_cast<uintptr_t>(expired.payload)),
  };
  std::memcpy(output->data(), values, sizeof(values));
  return BoolResult(true, ok);
}

Value VmTimerQueueNextDeadline(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmTimerQueue")) return Value{};
  dexvm::runtime_lib::VmTimerTimePoint deadline;
  if (!handle->queue.PeekNextDeadline(&deadline)) {
    return LongResult(std::numeric_limits<int64_t>::max(), ok);
  }
  return LongResult(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          deadline.time_since_epoch())
          .count(),
      ok);
}

Value VmTimerQueueSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmTimerQueue")) return Value{};
  return IntResult(static_cast<int32_t>(handle->queue.Size()), ok);
}

Value VmTimerQueueClear(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmTimerQueue")) return Value{};
  handle->queue.Clear();
  *ok = true;
  return Value{};
}

Value VmTimerQueueClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  TimerQueueHandle* handle = NativeHandle<TimerQueueHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "VmTimerQueue")) return Value{};
  handle->queue.Clear();
  delete handle;
  *ok = true;
  return Value{};
}

Value CarrierHandleCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  CarrierHandle* handle = new (std::nothrow) CarrierHandle();
  if (handle == nullptr) {
    ThrowOOM(state, "CarrierThreadHandle.nativeCreate");
    *ok = false;
    return Value{};
  }
  return LongResult(static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle)), ok);
}

Value CarrierHandleStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  state.ThrowNew(
      "Ljava/lang/UnsupportedOperationException;",
      "CarrierThreadHandle.start requires GMP carrier handoff for Guest Java callbacks");
  *ok = false;
  return Value{};
}

Value CarrierHandleJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CarrierHandle* handle = NativeHandle<CarrierHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "CarrierThreadHandle")) return Value{};
  return BoolResult(handle->thread.Join(), ok);
}

Value CarrierHandleDetach(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CarrierHandle* handle = NativeHandle<CarrierHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "CarrierThreadHandle")) return Value{};
  return BoolResult(handle->thread.Detach(), ok);
}

Value CarrierHandleIsJoinable(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  CarrierHandle* handle = NativeHandle<CarrierHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "CarrierThreadHandle")) return Value{};
  return BoolResult(handle->thread.Joinable(), ok);
}

Value CarrierHandleIsExternal(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  CarrierHandle* handle = NativeHandle<CarrierHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "CarrierThreadHandle")) return Value{};
  return BoolResult(handle->thread.IsExternal(), ok);
}

Value CarrierHandleThreadId(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CarrierHandle* handle = NativeHandle<CarrierHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "CarrierThreadHandle")) return Value{};
  return LongResult(ThreadIdValue(handle->thread.Id()), ok);
}

Value CarrierHandleCurrentThreadId(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  return LongResult(ThreadIdValue(CarrierThreadHandle::CurrentId()), ok);
}

Value CarrierHandleHardwareConcurrency(VMState& state, VObject* self, const Value* args, size_t n,
                                       bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  return IntResult(static_cast<int32_t>(CarrierThreadHandle::HardwareConcurrency()), ok);
}

Value CarrierHandleClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  CarrierHandle* handle = NativeHandle<CarrierHandle>(args, n, ok);
  if (!RequireHandle(state, handle, ok, "CarrierThreadHandle")) return Value{};
  if (handle->thread.Joinable()) handle->thread.Join();
  delete handle;
  *ok = true;
  return Value{};
}

}  // namespace dexvm::runtime
