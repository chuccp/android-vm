// java.lang.Thread / LockSupport 热路径 intrinsic。
// 协程调度（kotlinx.coroutines）高频调用 Thread.currentThread/interrupted 与
// LockSupport.parkNanos；runtime-lib Java 包装层每次都要多走一次解释器
// invoke + 字段/静态方法派发，1 vCPU 下单次 park 往返成本显著。
// 这里直接绑定到既有 VmThread/UnsafePark seam，语义完全等价。

#include "core/builtins_runtime_hot.h"
#include "core/builtins_runtime_hot_internal.h"
#include "core/vm_types.h"

#include <cstddef>
#include "core/object_access.h"
#include "core/builtins_api/thread.h"

namespace nestvm::runtime {

// 定义在 builtins_thread.cc（同 namespace）。
Value VmThreadCurrent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadIsInterrupted(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

namespace {

using hot_internal::BindMethod;

Value ThreadCurrentThreadIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  return VmThreadCurrent(state, self, args, n, ok);
}

Value ThreadInterruptedIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  Value current = VmThreadCurrent(state, self, args, n, ok);
  if (!*ok) return Value{};
  Value is_args[2];
  is_args[0] = current;
  is_args[1].i = 1;  // static interrupted() 清除当前线程标志
  return VmThreadIsInterrupted(state, self, is_args, 2, ok);
}

Value ThreadIsInterruptedIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok) {
  Value is_args[2];
  is_args[0].ref = reinterpret_cast<ObjHeader*>(self);
  is_args[1].i = 0;
  return VmThreadIsInterrupted(state, self, is_args, 2, ok);
}

Value LockSupportParkIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  Value park_args[2];
  park_args[0].i = 0;
  park_args[1].l = 0;
  return UnsafePark(state, self, park_args, 2, ok);
}

Value LockSupportParkNanosIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  const int64_t nanos = n > 0 ? args[0].l : 0;
  if (nanos <= 0) {
    *ok = true;
    return Value{};
  }
  Value park_args[2];
  park_args[0].i = 0;
  park_args[1].l = nanos;
  return UnsafePark(state, self, park_args, 2, ok);
}

Value LockSupportParkUntilIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  Value park_args[2];
  park_args[0].i = 1;
  park_args[1].l = n > 0 ? args[0].l : 0;
  return UnsafePark(state, self, park_args, 2, ok);
}

Value LockSupportUnparkIntrinsic(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  return UnsafeUnpark(state, self, args, n, ok);
}

// ---- android.os.Message.obtain() 池化快路径 ----
struct MessageShape {
  VClass* klass = nullptr;
  VField* s_pool = nullptr;
  VField* s_pool_size = nullptr;
  VField* next = nullptr;
  VField* flags = nullptr;
};

const MessageShape* MessageShapeFor(VClass* klass) {
  static thread_local MessageShape cache[4];
  static size_t cursor = 0;
  for (auto& entry : cache) {
    if (entry.klass == klass) return &entry;
  }
  VField* s_pool = object_access::FindStaticField(klass, "sPool");
  VField* s_pool_size = object_access::FindStaticField(klass, "sPoolSize");
  VField* next = object_access::FindInstanceFieldLit(klass, "next");
  VField* flags = object_access::FindInstanceFieldLit(klass, "flags");
  if (s_pool == nullptr || s_pool_size == nullptr || next == nullptr || flags == nullptr) {
    return nullptr;
  }
  MessageShape& slot = cache[cursor++ % 4];
  slot.klass = klass;
  slot.s_pool = s_pool;
  slot.s_pool_size = s_pool_size;
  slot.next = next;
  slot.flags = flags;
  return &slot;
}

Value MessageObtain(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self; (void)args; (void)n;
  if (ok != nullptr) *ok = true;
  if (state.linker == nullptr) { if (ok != nullptr) *ok = false; return Value{}; }
  static thread_local ClassLinker* cached_linker = nullptr;
  static thread_local VClass* cached_klass = nullptr;
  if (state.linker != cached_linker) {
    cached_linker = state.linker;
    cached_klass = state.linker->FindClass("Landroid/os/Message;");
  }
  VClass* klass = cached_klass;
  if (klass == nullptr) {
    state.ThrowNew("Ljava/lang/NoClassDefFoundError;", "android.os.Message");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  const MessageShape* shape = MessageShapeFor(klass);
  if (shape == nullptr) {
    state.ThrowNew("Ljava/lang/InternalError;", "Message layout");
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  // 必须与 guest Java 的 synchronized (Message.class) 使用同一 monitor：
  // Java recycleUnchecked() 在持有该 monitor 时把 Message 入 sPool，此快路径
  // 若无锁摘取，两个线程会拿到同一个 Message，随后 enqueue 抛
  // IllegalStateException("This message is already in use.")（高德图片线程实测）。
  ObjHeader* monitor = reinterpret_cast<ObjHeader*>(klass);
  MonitorEnterImpl(state, monitor);
  VField* pool_field = shape->s_pool;
  VObject* pool = reinterpret_cast<VObject*>(
      pool_field->declaring->static_storage[pool_field->offset].ref);
  Value r{};
  if (pool != nullptr) {
    ObjHeader* next = object_access::GetRefField(pool, shape->next->offset);
    pool_field->declaring->static_storage[pool_field->offset].ref = next;
    VField* size_field = shape->s_pool_size;
    const int32_t size = size_field->declaring->static_storage[size_field->offset].i;
    size_field->declaring->static_storage[size_field->offset].i = size > 0 ? size - 1 : 0;
    object_access::SetRefField(pool, shape->next->offset, nullptr);
    object_access::SetIField(pool, shape->flags->offset, 0);
    r.ref = reinterpret_cast<ObjHeader*>(pool);
    MonitorExitImpl(state, monitor);
    return r;
  }
  VObject* fresh = state.linker->AllocObject(klass);
  if (fresh == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "Message");
    MonitorExitImpl(state, monitor);
    if (ok != nullptr) *ok = false;
    return Value{};
  }
  r.ref = reinterpret_cast<ObjHeader*>(fresh);
  MonitorExitImpl(state, monitor);
  return r;
}

}  // namespace

bool BindRuntimeThreadIntrinsics(VClass* klass, const std::string& desc) {
  if (desc == "Ljava/lang/Thread;") {
    BindMethod(klass, "currentThread", {}, "Ljava/lang/Thread;", ThreadCurrentThreadIntrinsic);
    BindMethod(klass, "interrupted", {}, "Z", ThreadInterruptedIntrinsic);
    BindMethod(klass, "isInterrupted", {}, "Z", ThreadIsInterruptedIntrinsic);
    return true;
  }
  if (desc == "Landroid/os/Message;") {
    BindMethod(klass, "obtain", {}, "Landroid/os/Message;", MessageObtain);
    return true;
  }
  if (desc == "Ljava/util/concurrent/locks/LockSupport;") {
    BindMethod(klass, "park", {}, "V", LockSupportParkIntrinsic);
    BindMethod(klass, "parkNanos", {"J"}, "V", LockSupportParkNanosIntrinsic);
    BindMethod(klass, "parkUntil", {"J"}, "V", LockSupportParkUntilIntrinsic);
    BindMethod(klass, "unpark", {"Ljava/lang/Thread;"}, "V", LockSupportUnparkIntrinsic);
    return true;
  }
  return false;
}

}  // namespace nestvm::runtime
