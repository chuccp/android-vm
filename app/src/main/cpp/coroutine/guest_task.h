// GuestTask / FiberContext / Native pin（docs/art-runtime-v2/04-coroutine-runtime.md
// 14.2 / 14.3 / 14.9；GMP 改造见 docs/multi-carrier-coroutine-implementation.md
// §5.2 / §5.4 / §5.6）
//
// 注意：本头不暴露 ucontext_t。macOS SDK 的 ucontext_t 布局随 feature 宏漂移
// （<sys/_types/_ucontext.h> 仅在 _XOPEN_SOURCE 下嵌入 __mcontext_data），不同
// TU 不一致会 ODR 破坏；ucontext 统一收在 guest_task.cc，经 UContextStorage 使用。
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

#include "runtime_lib/atomic.h"

namespace dexvm::coroutine {

class Scheduler;
class LocalRunQueue;
class GlobalRunQueue;
struct Carrier;
struct Processor;

// 让出原因（14.7 SchedulerLoop switch reason）；定义见 scheduler.h
enum class SwitchReason : uint8_t;

using TimePoint = std::chrono::steady_clock::time_point;

// ---- 六正交状态字段（14.2）----

enum class LifecycleState : uint8_t {
  kCreated,    // 已构造，未入调度
  kRunnable,   // 可运行（含 ready/wait/suspended 中）
  kCompleted,  // 正常结束（含 completed-with-exception）
  kCancelled,  // 已取消
};

enum class ExecutionState : uint8_t {
  kNotRunning,       // 不在任何 carrier 上执行
  kRunningOnCarrier, // 正在某 carrier 上执行
};

enum class WaitState : uint8_t {
  kNone,
  kMutex,      // mutex waiter list
  kMonitor,    // object monitor waiter list
  kCondition,  // condition wait queue
  kIo,         // IOReactor（与 WAIT 同停放路径，IOReactor 后置）
  kDeadline,   // TimerHeap（sleep/deadline）
  kJoin,       // task completion wait channel
  kBinder,     // binder reply wait
  kJniOnLoad,  // SharedLibrary condition wait
};

// 任务位置单所有权（§5.4）：任一时刻任务只属于一个队列 / 一个 P/M / 一个等待集。
enum class TaskLocation : uint8_t {
  kReady,      // 在某个 P 本地队列、runnext、亲和队列或全局 RunQueue
  kRunning,    // 在唯一一个 P/M 上执行
  kWaiting,    // 在 WaitQueue 和可选 TimerHeap
  kSuspended,  // 在 Safepoint 集合
  kCompleted,  // 已换出，允许回收 fiber
};

// Native 分类（§5.2 / §9.6）：替换旧 kPinnedNative 单状态。
enum class NativeState : uint8_t {
  kNone,
  kPinnedFast,      // 有界短时 native：保留 P，不发生 carrier switch
  kBlocking,        // 可能阻塞 OS 线程：必须 handoff P
  kNativeCallback,  // Java→native→Java 回调：复用本 GuestTask，绑定原 M 亲和
};

enum class GcState : uint8_t {
  kRunnable,
  kSafepointRequested,  // 已请求 checkpoint，等待任务在安全边界响应（14.12）
  kSuspended,           // 已停顿，GC root 扫描中
};

enum class ExceptionState : uint8_t {
  kNone,
  kPendingGuestException,  // 普通 Java exception：frame 内 catch 后清回 kNone
};

// 14.7 优先级：P0 lifecycle/startup、P1 main Looper/UI、P2 普通、P3 background
enum class Priority : uint8_t {
  kP0 = 0,
  kP1 = 1,
  kP2 = 2,
  kP3 = 3,
};

// LeaveNative 两条路径（14.9 修订语义）
enum class NativeExit : uint8_t {
  kContinue,  // 普通 native 方法返回：task 继续在当前 carrier 上执行
  kYield,     // native frame 结束同时让出 task
  kFinish,    // native frame 结束同时结束 task
};

// fiber 上下文存储（不透明）：自研被调用者保存寄存器集（aarch64/x86_64，
// 见 coroutine/fiber_switch.S）；bionic 无 ucontext 函数，不使用 ucontext_t。
struct UContextStorage {
  static constexpr size_t kSize = 256;
  alignas(16) uint8_t bytes[kSize];
};

// fiber 上下文操作（实现见 guest_task.cc + fiber_switch.S）
void UContextGet(UContextStorage* save);
void UContextSwap(UContextStorage* save, UContextStorage* target);

// ---- Fiber 栈（14.3 / 14.6）----
// mmap 可用栈 + 低地址 guard page，自研 fiber 切换（fiber_switch.S）保存恢复。
// 固定容量、不搬迁：跨 P/M 迁移只换执行线程，栈地址不变（§5.10）。
struct FiberContext {
  UContextStorage uc{};            // 非运行时保存的寄存器/栈指针
  UContextStorage* link = nullptr; // 兜底返回上下文（正常路径不经由它）

  uint8_t* stack_base = nullptr;  // mmap 基址（含 guard page）
  size_t stack_size = 0;          // 可用栈字节数
  size_t map_size = 0;            // mmap 总字节数（含 guard page）
  uint8_t* guard_page = nullptr;  // 低地址 PROT_NONE 页（可为 nullptr）
  uint64_t stack_generation = 0;  // 栈代（防旧栈引用，14.3）
  bool ready = false;             // fiber 上下文已装好

  // mmap 栈 + guard page 并装入入口上下文；失败返回 false（保持空栈）。
  bool Init(void (*trampoline)(), UContextStorage* fallback_link,
            size_t stack_bytes);
  void TearDown();  // munmap + 复位（完成回收，14.2）
};

// ---- GuestTask（14.2 / §5.4）----
// 状态迁移由本类执行方法 + Scheduler 完成；字段暴露只读访问器供调度/测试观测。
class GuestTask {
 public:
  using Entry = void (*)(GuestTask*, void*);

  GuestTask(Scheduler* scheduler, uint64_t task_id, Entry entry, void* arg,
            Priority priority);
  ~GuestTask();

  GuestTask(const GuestTask&) = delete;
  GuestTask& operator=(const GuestTask&) = delete;

  // ---- 身份 / 状态（14.2）----
  uint64_t task_id() const { return task_id_; }
  LifecycleState lifecycle_state() const { return lifecycle_state_; }
  ExecutionState execution_state() const { return execution_state_; }
  WaitState wait_state() const { return wait_state_; }
  NativeState native_state() const { return native_state_; }
  GcState gc_state() const { return gc_state_; }
  ExceptionState exception_state() const { return exception_state_; }
  Priority priority() const { return priority_; }
  TimePoint deadline() const { return deadline_; }
  Carrier* current_carrier() const { return current_carrier_; }
  const FiberContext& fiber() const { return fiber_; }

  // 入队时刻的全局 pop tick（队列侧 aging 计算用）。
  uint64_t ready_enq_tick() const { return ready_enq_tick_; }
  uint64_t ready_seq() const { return ready_seq_; }

  // ---- GMP 归属（§5.4）----
  TaskLocation location() const { return location_; }
  Carrier* running_on() const { return running_on_.Load(); }
  Processor* queued_on() const { return queued_on_; }
  // 非空 = 仍在 Java→native→Java callback 的 native frame 内，只能在原 M 恢复。
  Carrier* native_affinity() const { return native_affinity_; }

  // 普通 Java exception：frame 内 catch 后清回 kNone（14.2）
  void SetPendingGuestException() {
    exception_state_ = ExceptionState::kPendingGuestException;
  }
  void ClearGuestException() { exception_state_ = ExceptionState::kNone; }
  bool HasPendingGuestException() const {
    return exception_state_ == ExceptionState::kPendingGuestException;
  }

  // ---- 任务侧执行操作 ----
  // 让出执行权（14.7 reason=YIELD）。native 期间不发生 switch：返回 false。
  bool Yield();

  // 安全边界轮询（14.12 / §9.3）：响应 per-task checkpoint 或全局 GC epoch。
  // 返回 true = 本次已响应停顿（恢复后返回）；false = 无请求 / native 中不响应。
  bool PollSafepoint();

  // ---- Native（14.9 / §5.6 / §9.6）----
  // kind 默认 kPinnedFast（保留 P、不发生 carrier switch）；
  // kBlocking 触发 P handoff；kNativeCallback 记录原 M 亲和。
  void EnterNative(NativeState kind = NativeState::kPinnedFast);
  // 离开 native，区分两条路径（14.9 修订语义）：
  //   kContinue：普通 native 返回，task 继续在当前 carrier 上执行；
  //   kYield/kFinish：native 退出同时让出/结束 task。
  void LeaveNative(NativeExit mode);

  // quantum/抢占边界命中 native（14.7 reason=PIN）：换出后调度器不释放 carrier、
  // 不切换 task，立即换回继续该 task 的 native frame。
  void EndQuantumWhilePinned();

  // ---- fiber 入口（仅 fiber 入口 / 调度器调用）----
  void RunEntry();
  [[noreturn]] void FinishFromEntry();

 private:
  friend class Scheduler;
  friend class LocalRunQueue;
  friend class GlobalRunQueue;

  // 装入 fiber 栈 + trampoline（Scheduler::Spawn 调用）。stack_bytes=0 取默认
  // （256KB）；VM guest 解释执行（递归解释器 C++ 栈）走更大栈（Spawn 面扩展）。
  bool InitFiber(size_t stack_bytes = 0);
  void ReclaimFiber();  // 回收 fiber 栈（完成回收，14.2）

  Scheduler* scheduler_;
  uint64_t task_id_;
  Entry entry_;
  void* arg_;

  // 六正交状态字段（14.2）
  LifecycleState lifecycle_state_ = LifecycleState::kCreated;
  ExecutionState execution_state_ = ExecutionState::kNotRunning;
  WaitState wait_state_ = WaitState::kNone;
  NativeState native_state_ = NativeState::kNone;
  GcState gc_state_ = GcState::kRunnable;
  ExceptionState exception_state_ = ExceptionState::kNone;

  Priority priority_;
  TimePoint deadline_ = TimePoint::max();

  FiberContext fiber_;
  Carrier* current_carrier_ = nullptr;

  // ---- GMP 单所有权（§5.4）----
  runtime_lib::VmAtomic<Carrier*> running_on_{nullptr};
  Processor* queued_on_ = nullptr;
  TaskLocation location_ = TaskLocation::kReady;
  Carrier* native_affinity_ = nullptr;

  // ---- 调度器簿记（队列锁 / wait 锁内写）----
  uint64_t ready_seq_ = 0;       // 入队序号（FIFO / aging）
  uint64_t ready_enq_tick_ = 0;  // 入队时 pop_tick（aging）
  bool in_ready_ = false;
  bool in_wait_bucket_ = false;
  bool in_timer_ = false;
  // 换出窗口：从 SwapFromTask 置位到调度侧 HandleSwitchReason 清位。
  // 窗口内的 wake 不得入队（否则别的 Carrier 会恢复一个上下文尚未保存完的
  // fiber），改记 wake_deferred_ 由换出后的调度侧补投（§5.4 单所有权）。
  bool switching_out_ = false;
  bool wake_deferred_ = false;
  uint64_t wait_epoch_ = 0;          // timer 惰性删除代
  SwitchReason pending_reason_{};    // 让出原因（SwapFromTask 写）
};

}  // namespace dexvm::coroutine
