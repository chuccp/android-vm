// Go 风格两级 RunQueue（docs/multi-carrier-coroutine-implementation.md §5.3 / §5.7）
//
//   Processor P0: [G1][G5][G9]   owner push 队尾 / pop 队首（FIFO + 队首 aging）
//                                     |
//                                     +--- 其他 P 从队首批量 steal（不取 runnext）
//   Global RunQueue: [G3][G8]     外部 spawn/wake 注入、溢出与公平调度
//
// 每个队列一把自己的锁（owner 与 thief 走同一同步协议）：owner 端 push/pop 与
// thief 端 steal 只在队列锁内交接任务所有权，任务执行期间不持任何队列锁。
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>

#include "coroutine/guest_task.h"
#include "runtime_lib/atomic.h"
#include "runtime_lib/mutex.h"

namespace dexvm::coroutine {

struct Processor;

// 跨队列共用的调度时钟：aging 用 pop_tick，FIFO 用 enq_seq。
// 本地队列与全局队列口径必须一致，否则同优先级跨队列顺序会漂移。
struct RunQueueClock {
  runtime_lib::VmAtomic<uint64_t> pop_tick{0};
  runtime_lib::VmAtomic<uint64_t> enq_seq{0};
  // 已出队但尚未重新入队/停放/完成的任务数。出队与绑定上 CPU 之间存在
  // 窗口，若不计数，其它 P 会看到「队列空 + 无在跑任务」而提前判定 VM 结束。
  runtime_lib::VmAtomic<uint32_t> in_flight{0};
};

constexpr size_t kPriorityLevels = 4;
constexpr size_t kLocalRunQueueCapacity = 256;  // 每个优先级一个固定容量环形队列
constexpr size_t kMaxStealBatch = 32;
constexpr size_t kMinStealBatch = 2;            // victim 太短不窃取
constexpr uint64_t kAgingInterval = 8;          // 每 8 个 pop 提升一级（防饿死）
constexpr uint64_t kGlobalRunQueueCheckInterval = 61;  // 强制检查全局队列的调度间隔

inline size_t PriorityIndex(Priority p) noexcept {
  return static_cast<size_t>(p);
}

// 队首 aging：等待越久有效优先级越高（数值越小越优先）。
inline uint32_t EffectivePriority(const GuestTask* task,
                                  uint64_t now_tick) noexcept {
  const uint64_t enq = task->ready_enq_tick();
  const uint64_t waited = now_tick > enq ? now_tick - enq : 0;
  const uint64_t boost = waited / kAgingInterval;
  const uint32_t base = static_cast<uint32_t>(task->priority());
  return boost >= base ? 0u : static_cast<uint32_t>(base - boost);
}

// P 的本地 RunQueue：四优先级环形队列 + 独立 runnext 单槽。
class LocalRunQueue {
 public:
  explicit LocalRunQueue(RunQueueClock* clock) noexcept : clock_(clock) {}

  void SetOwner(Processor* owner) noexcept { owner_ = owner; }
  Processor* owner() const noexcept { return owner_; }

  // owner：队尾入队。返回 false = 队列已满，调用方溢出到全局 RunQueue。
  bool PushTail(GuestTask* task);
  // owner：队首出队（最高有效优先级；同级 FIFO）。
  GuestTask* PopHighestPriority();
  // owner：runnext 单槽；槽位被占用时旧任务经 displaced 交还调用方。
  void PushRunNext(GuestTask* task, GuestTask** displaced);
  // runnext 受优先级约束：本地已有更高优先级就绪任务时不取 runnext。
  GuestTask* PopRunNextSubjectToPriority();

  size_t ApproxSize() const noexcept;
  bool Empty() const noexcept { return ApproxSize() == 0; }

  // thief：仅从最高非空优先级的队首批量窃取，不取 runnext，不搬空 victim。
  size_t StealFromHead(size_t max_n, GuestTask** out) noexcept;

 private:
  struct Ring {
    GuestTask* slots[kLocalRunQueueCapacity] = {};
    size_t head = 0;
    size_t tail = 0;
    size_t count = 0;
  };

  void StampLocked(GuestTask* task) noexcept;
  GuestTask* HeadLocked() noexcept;               // 最高优先级队首（不出队）
  GuestTask* PopHighestPriorityLocked() noexcept;
  void DropStaleHeadLocked(Ring& ring) noexcept;

  mutable runtime_lib::VmMutex mu_;
  Ring rings_[kPriorityLevels];
  GuestTask* runnext_ = nullptr;
  Processor* owner_ = nullptr;
  RunQueueClock* clock_;
};

// 全局注入队列：外部 spawn/wake、本地溢出与公平调度注入。
class GlobalRunQueue {
 public:
  explicit GlobalRunQueue(RunQueueClock* clock) noexcept : clock_(clock) {}

  void Push(GuestTask* task);
  GuestTask* Pop();
  size_t Size() const noexcept;
  bool Empty() const noexcept { return Size() == 0; }

 private:
  mutable runtime_lib::VmMutex mu_;
  std::deque<GuestTask*> queues_[kPriorityLevels];
  RunQueueClock* clock_;
};

}  // namespace dexvm::coroutine
