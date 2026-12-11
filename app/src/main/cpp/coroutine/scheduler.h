// Go 风格 GMP 多 Carrier 调度器
// （docs/multi-carrier-coroutine-implementation.md §5 / §6 / §9 / §12）
//
//   G = GuestTask + 固定容量 fiber 栈
//   M = Carrier（真实 OS 线程 + 执行资源）
//   P = Processor（调度上下文 + 本地 RunQueue + schedule loop）
//
// 每个绑定 P 的 Carrier 跑自己的 ScheduleLoop；P 之间只通过 steal 协议交接
// 任务，外部 spawn/wake 进全局 RunQueue。共享状态按域分锁，不使用一把总锁：
//
//   锁顺序（只能按此方向嵌套，反向嵌套 = 死锁）
//     1. safepoint_mu_   （GC / stop 屏障）
//     2. pool_mu_        （P/M 归属与备用 M 创建）
//     3. wait_mu_        （WaitQueue + 任务等待态 + 完成/停放）
//     4. tasks_mu_       （task 所有权表）
//     5. 队列锁           （GlobalRunQueue / LocalRunQueue / affinity_mu）
//     6. work_mu_        （activity epoch + 空闲唤醒）
//     7. timers_ 内部锁   （只在 wait_mu_ 下或无锁窗口内调用）
//
// 硬规则：任务执行期间不持有任何调度器锁；NotifyWork() 不得在队列锁内调用。
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <unordered_map>
#include <vector>

#include "coroutine/guest_task.h"
#include "coroutine/run_queue.h"
#include "runtime_lib/atomic.h"
#include "runtime_lib/carrier_thread.h"
#include "runtime_lib/condition_variable.h"
#include "runtime_lib/mutex.h"
#include "runtime_lib/timer_queue.h"

namespace dexvm::coroutine {

// 让出原因（14.7 SchedulerLoop switch reason；kSafepoint 为 14.12 停顿路径）
enum class SwitchReason : uint8_t {
  kYield,      // explicit coroutine yield
  kWait,       // wait/wake 协议让出（14.8）
  kIo,         // IO 等待（与 kWait 同停放路径）
  kSleep,      // sleep/deadline -> TimerHeap（14.8）
  kPin,        // quantum 边界命中 native（14.9）：不释放 carrier
  kDone,       // task 结束
  kSafepoint,  // GC checkpoint 停顿（14.12）
};

// Carrier state（§5.2）：一次性替换旧 kIdle/kReady/kRunningTask/
// kPinnedToTask/kStopping，不并存两套枚举。
enum class CarrierState : uint8_t {
  kIdle,           // 没有绑定 P
  kWaitingForP,    // native 已返回 / 刚启动，等待取得 P
  kScheduling,     // 绑定 P，正在 ScheduleLoop
  kRunningTask,    // 绑定 P，正在执行 GuestTask
  kBlockedNative,  // 已释放 P，阻塞在 native/syscall
  kStopping,
  kStopped,
};

struct Processor;

// Carrier：宿主执行资源（M）。
struct Carrier {
  uint64_t carrier_id = 0;
  runtime_lib::CarrierThreadHandle host_thread;
  bool owns_host_thread = true;
  UContextStorage scheduler_context{};  // 本 M 的调度器换出点（§9.5 根扫描）
  Processor* processor = nullptr;       // 归属交接点修改（pool_mu_）
  GuestTask* current_task = nullptr;    // fiber 栈仍绑定在本 M 的任务
  runtime_lib::VmAtomic<NativeState> native_state{NativeState::kNone};
  uint32_t native_pin_count = 0;
  runtime_lib::VmAtomic<CarrierState> state{CarrierState::kIdle};
  // 亲和投递队列：native_affinity 任务的唯一 Ready 归属，不参与 steal。
  runtime_lib::VmMutex affinity_mu;
  std::deque<GuestTask*> affinity_runq;
  bool failed = false;  // §12.5 fatal failure：不再分派 / 不再被 steal
  uint64_t failure_task_id = 0;
  // 任务执行上下文装卸（§7.1/§7.2）：本 M 绑定任务前安装的任务私有上下文，
  // 以及换出后要还原的此前句柄（经 GuestTaskContextHooks 接缝，core 侧拥有）。
  void* prev_exec_ctx = nullptr;

  bool pinned() const noexcept { return native_pin_count > 0; }
};

// Processor：调度资源（P）。
struct Processor {
  uint64_t processor_id = 0;
  runtime_lib::VmAtomic<Carrier*> bound_carrier{nullptr};
  LocalRunQueue local_runq;
  GuestTask* current_task = nullptr;  // 当前由本 P 推进的任务（owner 独占写）
  uint64_t schedule_tick = 0;
  runtime_lib::VmAtomic<bool> at_safepoint{false};
  uint64_t steal_epoch = 0;
  runtime_lib::VmAtomic<uint64_t> seen_gc_epoch{0};
  runtime_lib::VmAtomic<bool> online{true};

  explicit Processor(RunQueueClock* clock) : local_runq(clock) {}
};

// §17 最终运行配置。
struct SchedulerConfig {
  uint32_t processor_count = 0;     // 0 = min(max(2, cpu-1), 4)
  uint32_t base_carrier_count = 0;  // 0 = processor_count
  uint32_t max_carrier_count = 0;   // 0 = base + native_blocking_reserve
  uint32_t safepoint_timeout_ms = 5000;
  // 兼容 M1 单队列语义：全部 Ready 任务走全局 RunQueue（单 P 确定性回归用）。
  bool flat_queue = false;

  static SchedulerConfig Default();
  // 单 P + 扁平队列：等价旧 M1 调度器语义（priority + FIFO + aging）。
  static SchedulerConfig Flat();
  static SchedulerConfig WithProcessors(uint32_t n);
};

class Scheduler {
 public:
  using Entry = GuestTask::Entry;

  explicit Scheduler(const SchedulerConfig& config = SchedulerConfig::Default());
  ~Scheduler();

  Scheduler(const Scheduler&) = delete;
  Scheduler& operator=(const Scheduler&) = delete;

  // 创建 GuestTask（lifecycle kCreated -> kRunnable）。
  // 调用线程绑定 P 时进 runnext，否则进全局 RunQueue（§5.2）。
  GuestTask* Spawn(Entry entry, void* arg, Priority priority = Priority::kP2,
                   size_t stack_bytes = 0);

  // 启动全部常驻 Carrier 并等待整个 VM 结束（§12.1）。
  // 调用线程复用为 M0。返回 true = 正常结束；false = 预算超时。
  bool Run(std::chrono::milliseconds timeout = std::chrono::milliseconds(30000));
  void RequestStop();

  // ---- wait / wake 协议（14.8）----
  // 等待：锁内查谓词 -> 注册 waiter + 置状态 -> 让出 -> 唤醒后锁内复查（防 lost wake）。
  // pred 在 wait 锁内调用，不得再调用调度器接口。
  template <typename Pred>
  void WaitWhile(WaitState kind, Pred&& pred) {
    runtime_lib::VmUniqueLock lock(wait_mu_);
    GuestTask* task = CurrentTaskLocked();
    while (!pred()) {
      RegisterWaiterLocked(task, kind);
      lock.Unlock();
      SwapFromTask(task, kind == WaitState::kIo ? SwitchReason::kIo
                                                : SwitchReason::kWait);
      lock.Lock();
    }
  }

  // 通用可超时等待（14.8 wait/wake + TimerHeap 复合）：谓词成立返回 true；
  // deadline（TimePoint::max() = 无期限）到期且谓词未成立返回 false。
  template <typename Pred>
  bool WaitGen(WaitState kind, TimePoint deadline, Pred&& pred) {
    runtime_lib::VmUniqueLock lock(wait_mu_);
    GuestTask* task = CurrentTaskLocked();
    for (;;) {
      if (pred()) return true;
      if (deadline != TimePoint::max() && Now() >= deadline) return false;
      RegisterWaiterLocked(task, kind);
      if (deadline != TimePoint::max()) {
        task->deadline_ = deadline;
        RegisterTimerLocked(task, deadline);
      }
      lock.Unlock();
      SwapFromTask(task, deadline == TimePoint::max()
                              ? (kind == WaitState::kIo ? SwitchReason::kIo
                                                        : SwitchReason::kWait)
                              : SwitchReason::kSleep);
      lock.Lock();
    }
  }

  // 睡眠到 deadline（14.8 sleep/deadline -> TimerHeap）。
  void WaitUntil(TimePoint deadline);

  // wake：摘除 waiter + 置状态 + ReadyQueue.Push，全部在同一锁内（防 lost wake）。
  bool Wake(GuestTask* waiter, WaitState expected);
  // 任意 kind 唤醒（interrupt/unpark 语义）：不校验 wait_state。
  bool WakeAny(GuestTask* waiter);

  // 锁内变更谓词状态并 wake（14.8：wake 与谓词变更同锁）。
  template <typename Mutate>
  bool UpdateAndWake(GuestTask* waiter, WaitState expected, Mutate&& mutate) {
    runtime_lib::VmLockGuard lock(wait_mu_);
    mutate();
    return WakeLocked(waiter, expected);
  }

  // ---- GC safepoint（14.12 per-task）----
  void RequestCheckpoint(GuestTask* task);
  void ResumeFromSafepoint(GuestTask* task);

  // ---- 全局 STW 屏障（§9.2 / §9.4）----
  // 请求新 epoch 并等待全部 P parked + 阻塞 native 静默；CAS 抢到 gc_owner
  // 返回 true（调用方执行 Mark/Sweep），否则等待他人完成后返回 false。
  bool BeginGcStw();
  void EndGcStw();
  bool GcRequested() const {
    return gc_requested_.Load(runtime_lib::VmMemoryOrder::kAcquire);
  }

  // ---- GC 保守栈扫描根枚举（§9.5）----
  // 全部 Carrier 的 scheduler_context + 全部存活 GuestTask 的 fiber 可用栈
  // （跳过低地址 guard page）+ 每个 fiber 的寄存器保存区。
  void VisitRootRanges(void (*add)(void* base, size_t bytes, void* arg),
                       void* arg);

  // ---- 观测（测试 / 诊断）----
  Carrier* carrier();                 // 当前线程 Carrier；非 Carrier 线程回退 M0
  const SchedulerConfig& config() const { return config_; }
  uint32_t processor_count() const { return static_cast<uint32_t>(processors_.size()); }
  uint32_t carrier_count() const;
  size_t ReadyCount() const;
  size_t LiveFiberStacks() const;
  size_t completed_count() const;
  uint64_t switch_count() const;   // SwitchCarrierToTask 次数
  uint64_t release_count() const;  // ReleaseCarrier 次数
  uint64_t steal_count() const;    // 成功窃取的任务数
  uint64_t handoff_count() const;  // 阻塞 native P handoff 次数
  uint64_t parked_processors() const;
  bool timed_out() const { return timed_out_.Load(); }

  // 当前正在执行的 task（carrier 绑定；非执行线程为 nullptr）
  static GuestTask* CurrentTask();
  static Carrier* CurrentCarrier();
  static TimePoint Now();

 private:
  friend class GuestTask;

  // ---- 任务侧让出 ----
  void SwapFromTask(GuestTask* task, SwitchReason reason);
  void NoteFiberReclaimed();

  // ---- carrier / processor 归属（§5.6）----
  void CarrierMain(Carrier* carrier);
  GuestTask* FindRunnable(Carrier* carrier, Processor* processor);
  GuestTask* StealFromOtherProcessor(Processor* thief);
  bool ParkProcessorUntilEventOrTimer(Carrier* carrier, Processor* processor);
  Processor* AcquireProcessor(Carrier* carrier);
  void ReleaseProcessor(Carrier* carrier, Processor* processor);
  void EnsureStandbyCarrierLocked();
  void HandoffProcessorForBlockingNative(Carrier* carrier);
  void ReacquireProcessorAfterBlockingNative(Carrier* carrier);

  // ---- task 绑定（14.5 / §5.8）----
  void SwitchCarrierToTask(Carrier* carrier, Processor* processor,
                           GuestTask* task);
  void ReleaseCarrier(Carrier* carrier, Processor* processor,
                      GuestTask* task);
  SwitchReason RunTaskQuantum(Carrier* carrier, GuestTask* task);
  void HandleSwitchReason(Carrier* carrier, Processor* processor,
                          GuestTask* task, SwitchReason reason);

  // ---- 队列 ----
  void RequeueLocked(Carrier* carrier, Processor* processor, GuestTask* task);
  void PushAffinity(Carrier* carrier, GuestTask* task);
  GuestTask* PopAffinity(Carrier* carrier);
  bool HasWork() const;
  bool AllWorkDone();
  void TryFinish();
  void NotifyWork();

  // ---- 锁内簿记（调用方持 wait_mu_）----
  GuestTask* CurrentTaskLocked() const;
  void RegisterWaiterLocked(GuestTask* task, WaitState kind);
  void RegisterTimerLocked(GuestTask* task, TimePoint deadline);
  void RemoveWaiterLocked(GuestTask* task);
  bool WakeLocked(GuestTask* waiter, WaitState expected);
  // wake 入队入口：任务仍在 carrier 上或正处于换出窗口时改记 deferred。
  void QueueWokenLocked(GuestTask* task);
  void ParkAfterWaitLocked(GuestTask* task);
  void ParkSuspendedLocked(GuestTask* task);
  void CompleteTaskLocked(GuestTask* task);
  void ResumeAllSuspendedLocked();

  // ---- safepoint（§9.2）----
  void SafepointPoll(Carrier* carrier, Processor* processor);
  void AckProcessor(Processor* processor);
  bool AllProcessorsAcked(uint64_t epoch) const;
  void CheckDueTimers();

  const SchedulerConfig config_;

  // ---- 共享调度状态（分域同步，§5.2）----
  RunQueueClock clock_;
  GlobalRunQueue global_runq_;
  runtime_lib::VmTimerQueue timers_;

  mutable runtime_lib::VmMutex wait_mu_;
  std::unordered_map<WaitState, std::vector<GuestTask*>> waiters_;
  std::vector<GuestTask*> suspended_;

  runtime_lib::VmMutex tasks_mu_;
  std::vector<std::unique_ptr<GuestTask>> tasks_;  // 所有权（保留至析构）
  runtime_lib::VmAtomic<size_t> live_fiber_stacks_{0};
  runtime_lib::VmAtomic<size_t> completed_count_{0};
  runtime_lib::VmAtomic<uint64_t> next_task_id_{0};

  mutable runtime_lib::VmMutex pool_mu_;
  runtime_lib::VmCondVar pool_cv_;
  std::vector<std::unique_ptr<Processor>> processors_;
  std::vector<Processor*> idle_processors_;
  std::vector<std::unique_ptr<Carrier>> carriers_;
  std::vector<Carrier*> idle_carriers_;

  runtime_lib::VmMutex work_mu_;
  runtime_lib::VmCondVar work_cv_;
  runtime_lib::VmAtomic<uint64_t> activity_epoch_{0};
  runtime_lib::VmAtomic<uint32_t> affinity_pending_{0};

  // 结束判定闸门：与 Spawn 入队互斥，避免「判定无工作」与「新任务注入」竞争。
  // 锁顺序：gate_mu_ -> wait_mu_ -> 队列锁 -> work_mu_。
  runtime_lib::VmMutex gate_mu_;
  bool ran_ = false;

  runtime_lib::VmMutex safepoint_mu_;
  runtime_lib::VmCondVar safepoint_cv_;
  runtime_lib::VmAtomic<uint64_t> gc_epoch_{0};
  runtime_lib::VmAtomic<bool> gc_requested_{false};
  runtime_lib::VmAtomic<Carrier*> gc_owner_{nullptr};
  runtime_lib::VmAtomic<uint32_t> blocking_native_count_{0};

  runtime_lib::VmAtomic<bool> stopping_{false};
  runtime_lib::VmAtomic<uint64_t> stop_epoch_{0};
  runtime_lib::VmAtomic<bool> finish_requested_{false};
  runtime_lib::VmAtomic<bool> timed_out_{false};
  // 在途任务数：覆盖「已 pop 出队 -> 已重新入队/停放/完成」整个窗口，
  // 不只是「正在 CPU 上」。换出与重入队之间若被判为无工作会提前停 VM。
  runtime_lib::VmAtomic<uint32_t> running_tasks_{0};
  runtime_lib::VmAtomic<uint64_t> switch_count_{0};
  runtime_lib::VmAtomic<uint64_t> release_count_{0};
  runtime_lib::VmAtomic<uint64_t> steal_count_{0};
  runtime_lib::VmAtomic<uint64_t> handoff_count_{0};

  TimePoint run_deadline_ = TimePoint::max();

  static thread_local GuestTask* tls_current_task_;
  static thread_local Carrier* tls_current_carrier_;
};

}  // namespace dexvm::coroutine
