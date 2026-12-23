#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

ObjHeader* GetRefSlot(VObject* o, VClass* k, const char* name);
VObject* MakeStackTraceElement(VMState& state, VClass* ste_cls, const std::string& cls, const std::string& method, bool* ok);
VObject* SystemErrStream(VMState& state);
Value ThrowableAddSuppressed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void ThrowableCaptureStack(VMState& state, VObject* self);
Value ThrowableFillInStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableGetCause(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableGetLocalizedMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableGetMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableGetSuppressed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableInitCause(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableInitCauseMethod(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableInitMsg(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableInitMsgCause(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AssertionErrorInitObject(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
bool ThrowablePrintRec(VMState& state, VObject* self, VObject* target, std::vector<VObject*>* seen, const char* prefix, bool* ok);
Value ThrowablePrintStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowablePrintStackTraceStream(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowablePrintStackTraceWriter(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool ThrowablePrintTo(VMState& state, VObject* self, VObject* target, bool* ok);
Value ThrowableSetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThrowableToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
