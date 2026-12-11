#pragma once

#include "core/builtins_api/common.h"

namespace dexvm::runtime {

// Guest Java facade intrinsics for VM-owned runtime primitives. Public semantic
// classes live in runtime-lib/src/main/java/java/lang; these functions only own handles,
// memory ordering and calls into app/src/main/cpp/runtime_lib/.
Value VmAtomicCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAtomicGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAtomicSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAtomicGetAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAtomicCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAtomicWeakCompareAndSet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value VmAtomicClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmFenceAcquire(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceAcqRel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceSeqCst(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceSignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmMutexCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMutexLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMutexTryLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMutexUnlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMutexClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmCondVarCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmCondVarAwait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmCondVarAwaitTimeout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmCondVarSignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmCondVarSignalAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmCondVarClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmSharedMutexCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmSharedMutexLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmSharedMutexTryLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmSharedMutexUnlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmSharedMutexLockShared(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value VmSharedMutexTryLockShared(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value VmSharedMutexUnlockShared(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value VmSharedMutexClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmTimerQueueCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmTimerQueueSchedule(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmTimerQueueCancel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmTimerQueuePollExpired(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value VmTimerQueueNextDeadline(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmTimerQueueSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmTimerQueueClear(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmTimerQueueClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value CarrierHandleCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CarrierHandleStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CarrierHandleJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CarrierHandleDetach(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CarrierHandleIsJoinable(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value CarrierHandleIsExternal(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value CarrierHandleThreadId(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CarrierHandleCurrentThreadId(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value CarrierHandleHardwareConcurrency(VMState& state, VObject* self, const Value* args, size_t n,
                                       bool* ok);
Value CarrierHandleClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace dexvm::runtime
