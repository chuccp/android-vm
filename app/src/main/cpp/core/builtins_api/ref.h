#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value RefClear(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefFalse(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefInit1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefInit2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefNoop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefQueuePoll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
