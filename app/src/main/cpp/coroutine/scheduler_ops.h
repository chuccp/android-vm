#pragma once

#include <cstddef>
#include <cstdint>

namespace dexvm::runtime {

struct VMState;

enum GuestWaitKind {
  kGuestWaitMutex = 1,
  kGuestWaitMonitor = 2,
  kGuestWaitCondition = 3,
  kGuestWaitDeadline = 4,
  kGuestWaitJoin = 5,
};

struct GuestSchedOps {
  bool (*run_main)(void (*entry)(void*, void*), void* arg, unsigned timeout_ms);
  void* (*spawn)(void (*entry)(void*, void*), void* arg, unsigned stack_bytes);
  bool (*wait)(int kind, long long deadline_ms, bool (*pred)(void*), void* arg);
  void (*wake)(void* task, int kind);
  bool (*yield_now)();
  bool (*has_ready)();
  void (*request_stop)();
  void* (*current_task)();
  long long (*now_ms)();
  void (*visit_stacks)(void (*add)(void* base, size_t bytes, void* arg), void* arg);
  bool (*current_stack_bounds)(uintptr_t* low, uintptr_t* high);
};

inline constexpr unsigned kGuestStackBytes = 4u * 1024 * 1024;

const GuestSchedOps* VmSchedBackendOps();
const GuestSchedOps* GuestSched();
void SetGuestSchedOps(const GuestSchedOps* ops);
void SetGuestTaskCompletion(void (*fn)(void* task));
void NotifyGuestTaskEnd(void* task);

using GuestMainFn = bool (*)(VMState& state, void* arg);
bool RunGuestMainImpl(VMState& state, GuestMainFn fn, void* arg);

template <typename Fn>
bool RunGuestMain(VMState& state, Fn fn) {
  return RunGuestMainImpl(
      state, [](VMState& value, void* arg) -> bool {
        return (*static_cast<Fn*>(arg))(value);
      }, &fn);
}

}  // namespace dexvm::runtime
