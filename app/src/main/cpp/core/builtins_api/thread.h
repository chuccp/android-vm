#pragma once

#include "core/builtins_api/common.h"

namespace dexvm::runtime {

ObjHeader* EnsureOomReserve(VMState& state);
long long GuestRunBudgetMs();
const char* GuestRunFailureReason();
void GuestRuntimeReset(VMState* state);
const GuestSchedOps* GuestSched();
void GuestYieldPoint();
void MonitorEnterImpl(VMState& state, ObjHeader* obj);
bool MonitorExitImpl(VMState& state, ObjHeader* obj);
Value ObjNotify(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ObjNotifyAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ObjWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool RunGuestMainImpl(VMState& state, GuestMainFn fn, void* arg);
void SetGuestRunBudgetMs(long long ms);
void SetGuestSchedOps(const GuestSchedOps* ops);
Value ThreadCurrentThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetContextClassLoader(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetDefaultUEH(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetGroup(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetId(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetAllStackTraces(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value ThreadGetUEH(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGroupActiveCount(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGroupGetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGroupGetParent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGroupInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGroupParentOf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGroupUncaughtException(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadInterrupt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadInterrupted(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetState(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadIsDaemon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadIsInterrupted(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadOnSpinWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadRun(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSetContextClassLoader(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSetDaemon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSetDefaultUEH(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSetPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSetUEH(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadYield(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace dexvm::runtime
