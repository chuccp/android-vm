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
Value ThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadInterrupt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadOnSpinWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadYield(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafePark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UnsafeUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// Narrow Guest Java Vm*Host seams. Public Thread/monitor/park classes own their
// observable state; these functions only expose GuestTask, scheduler, monitor
// owner-table and per-Thread storage mechanics to those Java classes.
Value VmThreadInitialize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadInitializeMain(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value VmThreadCurrent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadInterrupt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadIsInterrupted(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadYield(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadOnSpinWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadSetDaemon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadGetState(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmMonitorEnter(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMonitorExit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMonitorWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMonitorNotify(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMonitorNotifyAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmMonitorHoldsLock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

Value VmPark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmUnpark(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// Takes and clears the current GuestTask interrupt flag. Used by low-level
// blocking facade waits that cannot consume the Java Thread helper directly.
bool VmTakeCurrentInterrupted();

}  // namespace dexvm::runtime
