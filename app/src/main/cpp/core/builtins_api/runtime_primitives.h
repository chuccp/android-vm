#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

// Guest Java facade intrinsics for VM-owned runtime primitives. Public semantic
// classes live in runtime-lib/src/main/java/java/lang; these functions only own handles,
// memory ordering and calls into app/src/main/cpp/runtime_lib/.
Value VmFenceAcquire(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceAcqRel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceSeqCst(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFenceSignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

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


}  // namespace nestvm::runtime
