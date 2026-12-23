// Guest Java facade intrinsics for VM-owned runtime primitives.
//
// Public Java classes own argument validation and lifecycle composition. This
// translation unit owns opaque native handles and calls into the self-owned
// runtime_lib primitive implementations.

#include "core/builtins.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <new>

#include "core/builtins_api/runtime_primitives.h"
#include "runtime_lib/primitives.h"

namespace nestvm::runtime {
namespace {

using nestvm::runtime_lib::VmFence;
using nestvm::runtime_lib::VmTimerQueue;
using nestvm::runtime_lib::VmTimerToken;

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

struct TimerQueueHandle {
  VmTimerQueue queue;
};

nestvm::runtime_lib::VmTimerTimePoint TimerDeadline(int64_t nanos) {
  return nestvm::runtime_lib::VmTimerTimePoint(std::chrono::nanoseconds(nanos));
}

}  // namespace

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
  nestvm::runtime_lib::VmExpiredTimer expired;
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
  nestvm::runtime_lib::VmTimerTimePoint deadline;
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

}  // namespace nestvm::runtime
