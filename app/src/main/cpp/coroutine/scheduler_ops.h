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
  // 全局 STW 屏障（docs §9.4）：begin 阻塞至全部 Carrier 到达同一 GC epoch 并
  // CAS 选举 owner（返回 false = 已有 owner，调用方不得 Mark/Sweep）；
  // end 推进 resume 并唤醒全部 Carrier。未接线（nullptr）= 单流同步 GC。
  bool (*begin_gc_stw)();
  void (*end_gc_stw)();
};

// 任务执行上下文装卸（docs §7.1 / §7.2）：调度器把 GuestTask 绑定到 Carrier /
// 从 Carrier 换出时回调 core 侧，使 pending_exception / frame_stack / 抛点回溯
// 等任务私有槽随任务迁移。coroutine/ 不依赖 core/，故经本接缝回调。
struct GuestTaskContextHooks {
  // 装上该任务的上下文；返回此前安装在该 Carrier 线程上的句柄（可 nullptr）。
  void* (*on_bind)(void* task);
  // 还原此前安装的句柄（与 on_bind 返回值配对）。
  void (*on_unbind)(void* prev_ctx);
};
void SetGuestTaskContextHooks(const GuestTaskContextHooks* hooks);
const GuestTaskContextHooks* GuestTaskContextHooksCurrent();

// Carrier OS 线程生命周期（宿主 JNI attach 的时机）：CarrierMain 在线程自己的
// pthread 栈上回调 on_start（此刻尚未切到任何 fiber 栈），退出前回调 on_stop。
// fiber 栈是 VM 自己 mmap 的，ART 的 Thread::Init 会用 pthread 栈界校验当前 SP，
// 在 fiber 栈上 AttachCurrentThread 会触发 CHECK 并 abort，故 attach 只能在这里做。
// coroutine/ 不依赖宿主 JNI，经本接缝回调。
struct CarrierThreadHooks {
  void (*on_start)();
  void (*on_stop)();
};
void SetCarrierThreadHooks(const CarrierThreadHooks* hooks);
const CarrierThreadHooks* CarrierThreadHooksCurrent();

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
