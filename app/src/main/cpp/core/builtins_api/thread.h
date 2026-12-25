#pragma once

#include <cstddef>

#include "core/vm_types.h"

namespace nestvm::runtime {

// guest 线程栈尺寸：一个 guest Java 线程对应一个宿主 OS 线程（4MB 栈）。
inline constexpr unsigned kGuestStackBytes = 4u * 1024 * 1024;
using GuestMainFn = bool (*)(VMState& state, void* arg);
bool RunGuestMainImpl(VMState& state, GuestMainFn fn, void* arg);
template <typename Fn>
bool RunGuestMain(VMState& state, Fn fn) {
  return RunGuestMainImpl(
      state, [](VMState& s, void* arg) { return (*static_cast<Fn*>(arg))(s); }, &fn);
}

ObjHeader* EnsureOomReserve(VMState& state);
long long GuestRunBudgetMs();
const char* GuestRunFailureReason();
void GuestRuntimeReset(VMState* state);
VObject* MainThreadPeer(VMState& state);
void GuestYieldPoint();
void MonitorEnterImpl(VMState& state, ObjHeader* obj);
bool MonitorExitImpl(VMState& state, ObjHeader* obj);
Value ObjNotify(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ObjNotifyAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ObjWait(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RefQueueRemoveBlocking(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
void SetGuestRunBudgetMs(long long ms);
Value ThreadCurrentThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThreadGetStackTrace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void DumpJavaStackForDiag(const char* tag);
void DumpAllGuestThreadStacksForDiag(const char* tag);
void MaybeStartAllThreadDumpDiag();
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
// observable state; these functions only expose OS-thread runtime, monitor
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
Value VmThreadSetPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadIsAlive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmThreadGetState(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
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

// GC 根扫描：记录当前宿主线程的活跃栈顶（仅扫描 [sp, stack_high)，
// 对齐 ART 只扫描活跃栈帧而非整条 4MB OS 栈）。仅在进入安全点/阻塞前调用。
void RecordCurrentGuestStackTopForGc();

}  // namespace nestvm::runtime
