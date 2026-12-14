// Go 风格 GMP 多 Carrier 调度器实现
// （docs/multi-carrier-coroutine-implementation.md §5 / §6 / §9 / §12）
#include "coroutine/scheduler.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "coroutine/scheduler_ops.h"

namespace dexvm::coroutine {

namespace {

#define CHECK(cond)                                                      \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", #cond, __FILE__, \
                   __LINE__);                                            \
      std::abort();                                                      \
    }                                                                    \
  } while (0)

using runtime_lib::VmLockGuard;
using runtime_lib::VmMemoryOrder;
using runtime_lib::VmUniqueLock;

}  // namespace

thread_local GuestTask* Scheduler::tls_current_task_ = nullptr;
thread_local Carrier* Scheduler::tls_current_carrier_ = nullptr;

// ====================================================================
// LocalRunQueue（§5.3 / §5.7）
// ====================================================================

void LocalRunQueue::StampLocked(GuestTask* task) noexcept {
  task->ready_seq_ = clock_->enq_seq.FetchAdd(1, VmMemoryOrder::kRelaxed) + 1;
  task->ready_enq_tick_ = clock_->pop_tick.Load(VmMemoryOrder::kRelaxed);
  task->in_ready_ = true;
  task->queued_on_ = owner_;
  task->location_ = TaskLocation::kReady;
}

void LocalRunQueue::DropStaleHeadLocked(Ring& ring) noexcept {
  while (ring.count > 0) {
    GuestTask* head = ring.slots[ring.head];
    if (head->lifecycle_state_ == LifecycleState::kRunnable) return;
    // 已取消/已完成的任务惰性出队（不参与调度）
    ring.head = (ring.head + 1) % kLocalRunQueueCapacity;
    ring.count--;
    head->in_ready_ = false;
    head->queued_on_ = nullptr;
  }
}

GuestTask* LocalRunQueue::HeadLocked() noexcept {
  for (size_t i = 0; i < kPriorityLevels; ++i) {
    Ring& ring = rings_[i];
    DropStaleHeadLocked(ring);
    if (ring.count > 0) return ring.slots[ring.head];
  }
  return nullptr;
}

GuestTask* LocalRunQueue::PopHighestPriorityLocked() noexcept {
  const uint64_t now = clock_->pop_tick.Load(VmMemoryOrder::kRelaxed);
  GuestTask* best = nullptr;
  uint32_t best_eff = 0;
  Ring* best_ring = nullptr;
  for (size_t i = 0; i < kPriorityLevels; ++i) {
    Ring& ring = rings_[i];
    DropStaleHeadLocked(ring);
    if (ring.count == 0) continue;
    GuestTask* head = ring.slots[ring.head];
    const uint32_t eff = EffectivePriority(head, now);
    if (best == nullptr || eff < best_eff ||
        (eff == best_eff && head->ready_seq_ < best->ready_seq_)) {
      best = head;
      best_eff = eff;
      best_ring = &ring;
    }
  }
  if (best == nullptr) return nullptr;
  best_ring->head = (best_ring->head + 1) % kLocalRunQueueCapacity;
  best_ring->count--;
  best->in_ready_ = false;
  best->queued_on_ = nullptr;
  clock_->pop_tick.FetchAdd(1, VmMemoryOrder::kRelaxed);
  clock_->in_flight.FetchAdd(1, VmMemoryOrder::kAcqRel);
  return best;
}

bool LocalRunQueue::PushTail(GuestTask* task) {
  VmLockGuard lock(mu_);
  CHECK(!task->in_ready_);  // 单所有权：同一任务不得重复入队（§5.4）
  CHECK(task->running_on() == nullptr);  // 运行中的任务不得再入 Ready
  Ring& ring = rings_[PriorityIndex(task->priority_)];
  if (ring.count == kLocalRunQueueCapacity) return false;  // 溢出到全局队列
  ring.slots[ring.tail] = task;
  ring.tail = (ring.tail + 1) % kLocalRunQueueCapacity;
  ring.count++;
  StampLocked(task);
  return true;
}

GuestTask* LocalRunQueue::PopHighestPriority() {
  VmLockGuard lock(mu_);
  return PopHighestPriorityLocked();
}

void LocalRunQueue::PushRunNext(GuestTask* task, GuestTask** displaced) {
  VmLockGuard lock(mu_);
  CHECK(!task->in_ready_);
  CHECK(task->running_on() == nullptr);  // 运行中的任务不得再入 Ready
  if (displaced != nullptr) *displaced = runnext_;
  if (runnext_ != nullptr) {
    // 被替换者交还调用方重新入队：先解除本槽位所有权，否则下一次
    // PushTail / 全局 Push 的单所有权断言会命中。
    runnext_->in_ready_ = false;
    runnext_->queued_on_ = nullptr;
  }
  runnext_ = task;
  StampLocked(task);
}

GuestTask* LocalRunQueue::PopRunNextSubjectToPriority() {
  VmLockGuard lock(mu_);
  if (runnext_ == nullptr) return nullptr;
  // §5.3：runnext 不能绕过更高优先级 Ready 任务
  GuestTask* head = HeadLocked();
  if (head != nullptr &&
      PriorityIndex(head->priority_) < PriorityIndex(runnext_->priority_)) {
    return nullptr;
  }
  GuestTask* task = runnext_;
  runnext_ = nullptr;
  task->in_ready_ = false;
  task->queued_on_ = nullptr;
  clock_->pop_tick.FetchAdd(1, VmMemoryOrder::kRelaxed);
  clock_->in_flight.FetchAdd(1, VmMemoryOrder::kAcqRel);
  return task;
}

size_t LocalRunQueue::ApproxSize() const noexcept {
  VmLockGuard lock(mu_);
  size_t n = runnext_ != nullptr ? 1 : 0;
  for (const Ring& ring : rings_) n += ring.count;
  return n;
}

size_t LocalRunQueue::StealFromHead(size_t max_n, GuestTask** out) noexcept {
  if (max_n == 0) return 0;
  VmLockGuard lock(mu_);
  // 只从最高非空优先级窃取；不取 runnext（§5.7）
  for (size_t i = 0; i < kPriorityLevels; ++i) {
    Ring& ring = rings_[i];
    DropStaleHeadLocked(ring);
    if (ring.count == 0) continue;
    size_t got = 0;
    while (ring.count > 0 && got < max_n) {
      GuestTask* task = ring.slots[ring.head];
      ring.head = (ring.head + 1) % kLocalRunQueueCapacity;
      ring.count--;
      task->in_ready_ = false;
      task->queued_on_ = nullptr;
      // 窃取窗口：任务已离开 victim 队列、尚未进 thief 队列，必须计入在途
      clock_->in_flight.FetchAdd(1, VmMemoryOrder::kAcqRel);
      out[got++] = task;
    }
    return got;
  }
  return 0;
}

// ====================================================================
// GlobalRunQueue
// ====================================================================

void GlobalRunQueue::Push(GuestTask* task) {
  VmLockGuard lock(mu_);
  CHECK(!task->in_ready_);
  CHECK(task->running_on() == nullptr);  // 运行中的任务不得再入 Ready
  task->ready_seq_ = clock_->enq_seq.FetchAdd(1, VmMemoryOrder::kRelaxed) + 1;
  task->ready_enq_tick_ = clock_->pop_tick.Load(VmMemoryOrder::kRelaxed);
  task->in_ready_ = true;
  task->queued_on_ = nullptr;
  task->location_ = TaskLocation::kReady;
  queues_[PriorityIndex(task->priority_)].push_back(task);
}

GuestTask* GlobalRunQueue::Pop() {
  VmLockGuard lock(mu_);
  const uint64_t now = clock_->pop_tick.Load(VmMemoryOrder::kRelaxed);
  size_t best = kPriorityLevels;
  uint32_t best_eff = 0;
  uint64_t best_seq = 0;
  for (size_t i = 0; i < kPriorityLevels; ++i) {
    auto& q = queues_[i];
    while (!q.empty() &&
           q.front()->lifecycle_state_ != LifecycleState::kRunnable) {
      q.front()->in_ready_ = false;
      q.pop_front();
    }
    if (q.empty()) continue;
    GuestTask* head = q.front();
    const uint32_t eff = EffectivePriority(head, now);
    if (best == kPriorityLevels || eff < best_eff ||
        (eff == best_eff && head->ready_seq_ < best_seq)) {
      best = i;
      best_eff = eff;
      best_seq = head->ready_seq_;
    }
  }
  if (best == kPriorityLevels) return nullptr;
  GuestTask* task = queues_[best].front();
  queues_[best].pop_front();
  task->in_ready_ = false;
  task->queued_on_ = nullptr;
  clock_->pop_tick.FetchAdd(1, VmMemoryOrder::kRelaxed);
  clock_->in_flight.FetchAdd(1, VmMemoryOrder::kAcqRel);
  return task;
}

size_t GlobalRunQueue::Size() const noexcept {
  VmLockGuard lock(mu_);
  size_t n = 0;
  for (const auto& q : queues_) n += q.size();
  return n;
}

// ====================================================================
// SchedulerConfig（§17）
// ====================================================================

SchedulerConfig SchedulerConfig::Default() {
  SchedulerConfig config;
  const uint32_t cpu = runtime_lib::CarrierThreadHandle::HardwareConcurrency();
  uint32_t p = cpu > 1 ? cpu - 1 : 1;
  if (p < 2) p = 2;
  if (p > 4) p = 4;
  config.processor_count = p;
  config.base_carrier_count = p;
  uint32_t reserve = p < 2 ? 2 : (p > 4 ? 4 : p);
  config.max_carrier_count = p + reserve;
  return config;
}

SchedulerConfig SchedulerConfig::Flat() {
  SchedulerConfig config;
  config.processor_count = 1;
  config.base_carrier_count = 1;
  config.max_carrier_count = 1;
  config.flat_queue = true;
  return config;
}

SchedulerConfig SchedulerConfig::WithProcessors(uint32_t n) {
  SchedulerConfig config;
  if (n == 0) n = 1;
  config.processor_count = n;
  config.base_carrier_count = n;
  const uint32_t reserve = n < 2 ? 2 : (n > 4 ? 4 : n);
  config.max_carrier_count = n + reserve;
  return config;
}

// ====================================================================
// Scheduler 生命周期
// ====================================================================

Scheduler::Scheduler(const SchedulerConfig& config)
    : config_(config), global_runq_(&clock_) {
  const uint32_t pcount = config_.processor_count == 0 ? 1 : config_.processor_count;
  const uint32_t bcount =
      config_.base_carrier_count == 0 ? pcount : config_.base_carrier_count;
  for (uint32_t i = 0; i < pcount; ++i) {
    auto processor = std::make_unique<Processor>(&clock_);
    processor->processor_id = i;
    processor->local_runq.SetOwner(processor.get());
    idle_processors_.push_back(processor.get());
    processors_.push_back(std::move(processor));
  }
  for (uint32_t i = 0; i < bcount; ++i) {
    auto carrier = std::make_unique<Carrier>();
    carrier->carrier_id = i + 1;
    carriers_.push_back(std::move(carrier));
  }
}

Scheduler::~Scheduler() {
  RequestStop();
  std::vector<Carrier*> snapshot;
  {
    VmLockGuard lock(pool_mu_);
    for (auto& carrier : carriers_) snapshot.push_back(carrier.get());
  }
  // join 必须在 pool_mu_ 之外：Carrier 退出路径要取 pool_mu_ 释放 P
  for (Carrier* carrier : snapshot) {
    if (carrier->owns_host_thread && carrier->host_thread.Joinable()) {
      carrier->host_thread.Join();
    }
  }
  {
    VmLockGuard lock(tasks_mu_);
    tasks_.clear();  // 先回收 task（含 fiber 栈）
  }
}

GuestTask* Scheduler::Spawn(Entry entry, void* arg, Priority priority,
                            size_t stack_bytes) {
  if (stopping_.Load()) return nullptr;
  const uint64_t id = next_task_id_.FetchAdd(1) + 1;
  auto task = std::make_unique<GuestTask>(this, id, entry, arg, priority);
  if (!task->InitFiber(stack_bytes)) return nullptr;
  GuestTask* raw = task.get();
  raw->lifecycle_state_ = LifecycleState::kRunnable;
  raw->location_ = TaskLocation::kReady;
  {
    VmLockGuard lock(tasks_mu_);
    tasks_.push_back(std::move(task));
    live_fiber_stacks_.FetchAdd(1);
  }

  VmLockGuard gate(gate_mu_);
  if (stopping_.Load()) {
    // §12.4：stopping 后到达的新任务不得重新注入
    raw->lifecycle_state_ = LifecycleState::kCancelled;
    return nullptr;
  }
  Carrier* carrier = tls_current_carrier_;
  Processor* processor = carrier != nullptr ? carrier->processor : nullptr;
  if (processor != nullptr && !config_.flat_queue) {
    // 调用线程绑定 P：进 runnext（Go 风格快速路径），被替换者回本地队列
    GuestTask* displaced = nullptr;
    processor->local_runq.PushRunNext(raw, &displaced);
    if (displaced != nullptr && !processor->local_runq.PushTail(displaced)) {
      global_runq_.Push(displaced);
    }
  } else {
    global_runq_.Push(raw);  // 外部 spawn 默认进全局 RunQueue
  }
  NotifyWork();
  return raw;
}

void Scheduler::RequestStop() {
  {
    VmLockGuard lock(safepoint_mu_);
    stop_epoch_.FetchAdd(1);
    stopping_.Store(true);
  }
  work_cv_.NotifyAll();
  safepoint_cv_.NotifyAll();
  pool_cv_.NotifyAll();
}

bool Scheduler::Run(std::chrono::milliseconds timeout) {
  {
    VmLockGuard gate(gate_mu_);
    if (ran_) return !timed_out_.Load();
    ran_ = true;
    stopping_.Store(false);
    finish_requested_.Store(false);
    timed_out_.Store(false);
    run_deadline_ = timeout >= std::chrono::milliseconds::max()
                        ? TimePoint::max()
                        : Now() + timeout;
  }

  Carrier* main_carrier = nullptr;
  {
    VmLockGuard lock(pool_mu_);
    main_carrier = carriers_.front().get();
    // 调用线程复用为 M0（§12.1）
    main_carrier->host_thread = runtime_lib::CarrierThreadHandle::AdoptCurrent();
    main_carrier->owns_host_thread = false;
    for (size_t i = 1; i < carriers_.size(); ++i) {
      Carrier* carrier = carriers_[i].get();
      carrier->host_thread.Start([this, carrier] { CarrierMain(carrier); });
    }
  }

  CarrierMain(main_carrier);

  // join 全部 Carrier（含运行期新增的备用 M）
  for (;;) {
    std::vector<Carrier*> snapshot;
    {
      VmLockGuard lock(pool_mu_);
      for (auto& carrier : carriers_) snapshot.push_back(carrier.get());
    }
    bool joined = false;
    for (Carrier* carrier : snapshot) {
      if (carrier->owns_host_thread && carrier->host_thread.Joinable()) {
        carrier->host_thread.Join();
        joined = true;
      }
    }
    if (!joined) break;
  }
  return !timed_out_.Load();
}

// ====================================================================
// Carrier 主循环（§5.5）
// ====================================================================

void Scheduler::CarrierMain(Carrier* carrier) {
  // 宿主 JNI attach 必须在本线程自己的 pthread 栈上完成（此处尚未切到 fiber 栈）。
  if (const runtime::CarrierThreadHooks* hooks = runtime::CarrierThreadHooksCurrent();
      hooks != nullptr && hooks->on_start != nullptr) {
    hooks->on_start();
  }
  tls_current_carrier_ = carrier;
  tls_current_task_ = nullptr;
  UContextGet(&carrier->scheduler_context);

  for (;;) {
    if (stopping_.Load()) break;
    Processor* processor = carrier->processor;
    if (processor == nullptr) {
      carrier->state.Store(CarrierState::kWaitingForP);
      processor = AcquireProcessor(carrier);
      if (processor == nullptr) break;  // stopping：不再等待 P（§12.2）
    }
    carrier->state.Store(CarrierState::kScheduling);

    SafepointPoll(carrier, processor);
    if (stopping_.Load()) break;

    CheckDueTimers();

    GuestTask* task = FindRunnable(carrier, processor);
    if (task == nullptr) {
      if (AllWorkDone()) {
        TryFinish();
        continue;
      }
      if (run_deadline_ != TimePoint::max() && Now() >= run_deadline_) {
        timed_out_.Store(true);
        RequestStop();
        continue;
      }
      ParkProcessorUntilEventOrTimer(carrier, processor);
      continue;
    }

    SwitchCarrierToTask(carrier, processor, task);
    SwitchReason reason = RunTaskQuantum(carrier, task);
    while (reason == SwitchReason::kPin) {
      // 14.7 PIN：不释放 carrier、不切换 task，继续该 task 的 native frame
      CHECK(carrier->current_task == task);
      CHECK(task->native_state_ != NativeState::kNone);
      CHECK(task->execution_state_ == ExecutionState::kRunningOnCarrier);
      reason = RunTaskQuantum(carrier, task);
    }
    ReleaseCarrier(carrier, processor, task);
    HandleSwitchReason(carrier, processor, task, reason);
  }

  if (const runtime::CarrierThreadHooks* hooks = runtime::CarrierThreadHooksCurrent();
      hooks != nullptr && hooks->on_stop != nullptr) {
    hooks->on_stop();
  }

  Processor* processor = carrier->processor;
  if (processor != nullptr) ReleaseProcessor(carrier, processor);
  carrier->state.Store(CarrierState::kStopped);
  tls_current_task_ = nullptr;
  tls_current_carrier_ = nullptr;
}

GuestTask* Scheduler::FindRunnable(Carrier* carrier, Processor* processor) {
  if (GuestTask* task = PopAffinity(carrier)) return task;

  // §5.3：每 kGlobalRunQueueCheckInterval 次调度强制优先检查全局队列
  const bool fairness_turn =
      (++processor->schedule_tick % kGlobalRunQueueCheckInterval) == 0;
  if (fairness_turn) {
    if (GuestTask* task = global_runq_.Pop()) return task;
  }
  if (GuestTask* task = processor->local_runq.PopRunNextSubjectToPriority()) {
    return task;
  }
  if (GuestTask* task = processor->local_runq.PopHighestPriority()) {
    return task;
  }
  if (GuestTask* task = global_runq_.Pop()) return task;
  return StealFromOtherProcessor(processor);
}

GuestTask* Scheduler::StealFromOtherProcessor(Processor* thief) {
  const size_t count = processors_.size();  // 构造后固定，运行期不变
  if (count <= 1) return nullptr;
  const size_t begin = thief->steal_epoch++ % count;
  GuestTask* batch[kMaxStealBatch];
  for (size_t i = 0; i < count; ++i) {
    Processor* victim = processors_[(begin + i) % count].get();
    if (victim == thief || !victim->online.Load()) continue;
    const size_t victim_size = victim->local_runq.ApproxSize();
    if (victim_size < kMinStealBatch) continue;
    size_t want = (victim_size + 1) / 2;      // 约一半
    if (want > victim_size - 1) want = victim_size - 1;  // 不搬空 victim
    if (want > kMaxStealBatch) want = kMaxStealBatch;
    if (want == 0) continue;
    const size_t got = victim->local_runq.StealFromHead(want, batch);
    if (got == 0) continue;
    steal_count_.FetchAdd(got);
    for (size_t k = 0; k < got; ++k) {
      GuestTask* task = batch[k];
      // 窃取后 thief 取得唯一所有权；本地满则溢出到全局队列
      if (!thief->local_runq.PushTail(task)) global_runq_.Push(task);
    }
    // 窃取窗口结束：任务已重新在队列中，归还窃取期间占用的在途计数
    //（后续真正出队时会重新 +1，避免重复计数导致永远判定有工作）
    clock_.in_flight.FetchSub(static_cast<uint32_t>(got), VmMemoryOrder::kAcqRel);
    return thief->local_runq.PopHighestPriority();
  }
  return nullptr;
}

bool Scheduler::ParkProcessorUntilEventOrTimer(Carrier* carrier,
                                               Processor* processor) {
  if (HasWork()) return true;
  // §5.6：空闲 M 释放 P，否则阻塞 native 返回的 M 会等不到 P（饥饿）。
  // 唤醒后由 CarrierMain 顶部重新 AcquireProcessor。
  ReleaseProcessor(carrier, processor);
  VmUniqueLock lock(work_mu_);
  if (stopping_.Load()) return false;
  // 持 work_mu_ 复查：唤醒方必须先更新队列/计数再取 work_mu_ 递增 epoch
  if (HasWork()) return true;

  TimePoint wake_at = run_deadline_;
  TimePoint next_timer;
  if (timers_.PeekNextDeadline(&next_timer) && next_timer < wake_at) {
    wake_at = next_timer;
  }
  // 1ms 轮询：让空闲 P 能发现其它 P 本地队列里的可窃取任务
  const TimePoint poll = Now() + std::chrono::milliseconds(1);
  if (poll < wake_at) wake_at = poll;
  if (wake_at == TimePoint::max()) {
    work_cv_.Wait(lock);
  } else {
    work_cv_.WaitUntil(lock, wake_at);
  }
  return true;
}

// ====================================================================
// P / M 归属（§5.6）
// ====================================================================

Processor* Scheduler::AcquireProcessor(Carrier* carrier) {
  VmUniqueLock lock(pool_mu_);
  for (;;) {
    if (stopping_.Load()) return nullptr;
    if (!idle_processors_.empty()) {
      Processor* processor = idle_processors_.back();
      idle_processors_.pop_back();
      processor->bound_carrier.Store(carrier);
      processor->current_task = nullptr;
      carrier->processor = processor;
      carrier->state.Store(CarrierState::kScheduling);
      return processor;
    }
    pool_cv_.WaitFor(lock, std::chrono::milliseconds(2));
  }
}

void Scheduler::ReleaseProcessor(Carrier* carrier, Processor* processor) {
  {
    VmLockGuard lock(pool_mu_);
    processor->bound_carrier.Store(nullptr);
    processor->current_task = nullptr;
    idle_processors_.push_back(processor);
    carrier->processor = nullptr;
  }
  pool_cv_.NotifyAll();
  // 空闲 P 不会运行任务：GC epoch 在跑时由释放方代为登记
  if (gc_requested_.Load()) AckProcessor(processor);
}

void Scheduler::EnsureStandbyCarrierLocked() {
  if (stopping_.Load()) return;
  if (idle_processors_.empty()) return;
  if (carriers_.size() >= config_.max_carrier_count) return;  // M 总数上限
  for (const auto& carrier : carriers_) {
    if (carrier->processor == nullptr &&
        carrier->state.Load() == CarrierState::kWaitingForP) {
      return;  // 已有 M 在等 P
    }
  }
  auto carrier = std::make_unique<Carrier>();
  carrier->carrier_id = carriers_.size() + 1;
  Carrier* raw = carrier.get();
  carriers_.push_back(std::move(carrier));
  raw->host_thread.Start([this, raw] { CarrierMain(raw); });
}

void Scheduler::HandoffProcessorForBlockingNative(Carrier* carrier) {
  Processor* processor = carrier->processor;
  blocking_native_count_.FetchAdd(1);
  handoff_count_.FetchAdd(1);
  carrier->state.Store(CarrierState::kBlockedNative);
  if (processor == nullptr) return;
  // §5.6：清 Processor::current_task，Carrier::current_task 仍保留被阻塞任务
  processor->current_task = nullptr;
  ReleaseProcessor(carrier, processor);
  {
    VmLockGuard lock(pool_mu_);
    EnsureStandbyCarrierLocked();
  }
  NotifyWork();
}

void Scheduler::ReacquireProcessorAfterBlockingNative(Carrier* carrier) {
  blocking_native_count_.FetchSub(1);
  safepoint_cv_.NotifyAll();
  if (carrier->processor != nullptr) return;
  Processor* processor = AcquireProcessor(carrier);
  if (processor == nullptr) {
    // stopping：不再等待 P，native 收尾后由调用方继续退出（§12.2）
    carrier->state.Store(CarrierState::kStopping);
    return;
  }
  processor->current_task = carrier->current_task;
  carrier->state.Store(CarrierState::kRunningTask);
  // §9.6：从 native 返回托管执行前先处理待完成的 Safepoint
  while (gc_requested_.Load()) {
    const uint64_t epoch = gc_epoch_.Load();
    AckProcessor(processor);
    VmUniqueLock lock(safepoint_mu_);
    safepoint_cv_.Wait(lock, [this, epoch] {
      return stopping_.Load() || !gc_requested_.Load() ||
             gc_epoch_.Load() != epoch;
    });
    if (stopping_.Load()) break;
  }
}

// ====================================================================
// Task 绑定 / 换出（14.5 / §5.8）
// ====================================================================

void Scheduler::SwitchCarrierToTask(Carrier* carrier, Processor* processor,
                                    GuestTask* task) {
  CHECK(carrier->current_task == nullptr);
  CHECK(task->execution_state_ == ExecutionState::kNotRunning);
  CHECK(task->native_state_ == NativeState::kNone);
  CHECK(task->gc_state_ != GcState::kSuspended);
  CHECK(task->lifecycle_state_ == LifecycleState::kRunnable);

  // §5.4：Ready -> Running 必须原子取得唯一所有权
  Carrier* expected = nullptr;
  CHECK(task->running_on_.CompareExchangeStrong(expected, carrier));

  carrier->current_task = task;
  processor->current_task = task;
  // §7.1/§7.2：本 M 接下来只跑这个 task 的 fiber——把它的执行上下文装到本线程。
  carrier->prev_exec_ctx = nullptr;
  if (const runtime::GuestTaskContextHooks* hooks =
          runtime::GuestTaskContextHooksCurrent();
      hooks != nullptr && hooks->on_bind != nullptr) {
    carrier->prev_exec_ctx = hooks->on_bind(task);
  }
  carrier->state.Store(CarrierState::kRunningTask);
  task->current_carrier_ = carrier;
  task->execution_state_ = ExecutionState::kRunningOnCarrier;
  task->location_ = TaskLocation::kRunning;
  tls_current_task_ = task;
  running_tasks_.FetchAdd(1);
  switch_count_.FetchAdd(1);
}

void Scheduler::ReleaseCarrier(Carrier* carrier, Processor* processor,
                              GuestTask* task) {
  // fiber 已离开本 M：还原任务上下文（此后本线程的槽访问回到调度器上下文）。
  if (const runtime::GuestTaskContextHooks* hooks =
          runtime::GuestTaskContextHooksCurrent();
      hooks != nullptr && hooks->on_unbind != nullptr) {
    hooks->on_unbind(carrier->prev_exec_ctx);
  }
  carrier->prev_exec_ctx = nullptr;
  carrier->current_task = nullptr;
  if (processor != nullptr) processor->current_task = nullptr;
  task->current_carrier_ = nullptr;
  task->running_on_.Store(nullptr);
  carrier->state.Store(carrier->processor != nullptr
                           ? CarrierState::kScheduling
                           : CarrierState::kIdle);
  tls_current_task_ = nullptr;
  release_count_.FetchAdd(1);
}

SwitchReason Scheduler::RunTaskQuantum(Carrier* carrier, GuestTask* task) {
  CHECK(tls_current_task_ == task);
  CHECK(task->fiber_.ready);
  UContextSwap(&carrier->scheduler_context, &task->fiber_.uc);
  return task->pending_reason_;
}

void Scheduler::SwapFromTask(GuestTask* task, SwitchReason reason) {
  CHECK(task == tls_current_task_);
  Carrier* carrier = tls_current_carrier_;
  CHECK(carrier != nullptr);
  {
    // wait_mu_ 同时是「任务状态」锁：wake 路径写 execution_state_ 也在其内
    VmLockGuard lock(wait_mu_);
    task->pending_reason_ = reason;
    if (reason != SwitchReason::kPin) {
      // pin 让出（kPin）保持 carrier 绑定（14.7/14.9）；其余让出离开 carrier
      task->execution_state_ = ExecutionState::kNotRunning;
      task->current_carrier_ = nullptr;
      task->switching_out_ = true;
    }
  }
  UContextSwap(&task->fiber_.uc, &carrier->scheduler_context);
  // 恢复执行后返回调用者（可能已在另一个 Carrier 上，§6.2）
}

void Scheduler::NoteFiberReclaimed() { live_fiber_stacks_.FetchSub(1); }

void Scheduler::HandleSwitchReason(Carrier* carrier, Processor* processor,
                                   GuestTask* task, SwitchReason reason) {
  VmLockGuard lock(wait_mu_);
  // fiber 已完全离开 CPU：解除换出窗口
  task->switching_out_ = false;
  const bool deferred = task->wake_deferred_;
  task->wake_deferred_ = false;
  switch (reason) {
    case SwitchReason::kYield:
      task->location_ = TaskLocation::kReady;
      RequeueLocked(carrier, processor, task);
      break;
    case SwitchReason::kWait:
    case SwitchReason::kIo:
    case SwitchReason::kSleep:
      ParkAfterWaitLocked(task);
      if (deferred) {
        // 换出窗口内到达的 wake：现在补投（任务已不在任何 carrier 上）
        RequeueLocked(carrier, processor, task);
      }
      break;
    case SwitchReason::kDone:
      CompleteTaskLocked(task);
      break;
    case SwitchReason::kSafepoint:
      ParkSuspendedLocked(task);
      break;
    case SwitchReason::kPin:
      CHECK(false);  // CarrierMain 的 while 已消化
      break;
  }
  // 任务已重新入队 / 停放 / 完成：在途窗口结束
  running_tasks_.FetchSub(1);
  clock_.in_flight.FetchSub(1, VmMemoryOrder::kAcqRel);
}

// ====================================================================
// Ready 归属
// ====================================================================

void Scheduler::RequeueLocked(Carrier* carrier, Processor* processor,
                              GuestTask* task) {
  if (task->native_affinity_ != nullptr) {
    // §9.6：callback 任务只投递给原 M，不进其它 P 的 steal 集合
    PushAffinity(task->native_affinity_, task);
    return;
  }
  (void)carrier;
  if (processor == nullptr || config_.flat_queue ||
      !processor->local_runq.PushTail(task)) {
    global_runq_.Push(task);
  }
  NotifyWork();
}

void Scheduler::PushAffinity(Carrier* carrier, GuestTask* task) {
  if (carrier == nullptr || carrier->failed) {
    global_runq_.Push(task);
    NotifyWork();
    return;
  }
  CHECK(!task->in_ready_);                 // 亲和队列也必须保持单所有权
  CHECK(task->running_on() == nullptr);    // 运行中的任务不得再入 Ready
  {
    VmLockGuard lock(carrier->affinity_mu);
    task->ready_seq_ = clock_.enq_seq.FetchAdd(1, VmMemoryOrder::kRelaxed) + 1;
    task->ready_enq_tick_ = clock_.pop_tick.Load(VmMemoryOrder::kRelaxed);
    task->in_ready_ = true;
    task->queued_on_ = nullptr;
    task->location_ = TaskLocation::kReady;
    carrier->affinity_runq.push_back(task);
  }
  affinity_pending_.FetchAdd(1);
  NotifyWork();
}

GuestTask* Scheduler::PopAffinity(Carrier* carrier) {
  GuestTask* task = nullptr;
  {
    VmLockGuard lock(carrier->affinity_mu);
    if (!carrier->affinity_runq.empty()) {
      task = carrier->affinity_runq.front();
      carrier->affinity_runq.pop_front();
      task->in_ready_ = false;
    }
  }
  if (task != nullptr) {
    affinity_pending_.FetchSub(1);
    clock_.in_flight.FetchAdd(1, runtime_lib::VmMemoryOrder::kAcqRel);
  }
  return task;
}

bool Scheduler::HasWork() const {
  if (!global_runq_.Empty()) return true;
  for (const auto& processor : processors_) {
    if (!processor->local_runq.Empty()) return true;
  }
  return affinity_pending_.Load() > 0;
}

bool Scheduler::AllWorkDone() {
  VmLockGuard lock(wait_mu_);
  if (HasWork()) return false;
  if (running_tasks_.Load() > 0) return false;
  if (clock_.in_flight.Load(VmMemoryOrder::kAcquire) > 0) return false;
  if (timers_.Size() != 0) return false;
  if (!suspended_.empty()) return false;
  for (const auto& entry : waiters_) {
    if (!entry.second.empty()) return false;
  }
  return true;
}

void Scheduler::TryFinish() {
  VmLockGuard gate(gate_mu_);
  if (stopping_.Load()) return;
  // gate 内复核：与 Spawn 的入队互斥，避免「判定结束」与「新任务注入」竞争
  if (!AllWorkDone()) return;
  finish_requested_.Store(true);
  stop_epoch_.FetchAdd(1);
  stopping_.Store(true);
  work_cv_.NotifyAll();
  safepoint_cv_.NotifyAll();
  pool_cv_.NotifyAll();
}

void Scheduler::NotifyWork() {
  {
    VmLockGuard lock(work_mu_);
    activity_epoch_.FetchAdd(1, VmMemoryOrder::kRelaxed);
  }
  work_cv_.NotifyAll();
}

// ====================================================================
// WaitQueue / TimerHeap / wait-wake 协议（14.8）
// ====================================================================

GuestTask* Scheduler::CurrentTaskLocked() const {
  GuestTask* task = tls_current_task_;
  CHECK(task != nullptr);  // wait 只能由运行中的 task 发起
  return task;
}

void Scheduler::RegisterWaiterLocked(GuestTask* task, WaitState kind) {
  CHECK(kind != WaitState::kNone);
  CHECK(task->wait_state_ == WaitState::kNone);
  CHECK(!task->in_wait_bucket_ && !task->in_timer_);
  task->wait_state_ = kind;
  task->in_wait_bucket_ = true;
  task->location_ = TaskLocation::kWaiting;
  task->wait_epoch_++;
  waiters_[kind].push_back(task);
}

void Scheduler::RegisterTimerLocked(GuestTask* task, TimePoint deadline) {
  CHECK(!task->in_timer_);
  task->in_timer_ = true;
  task->wait_epoch_++;
  timers_.Schedule(task->task_id_, deadline, task);
}

void Scheduler::RemoveWaiterLocked(GuestTask* task) {
  if (task->in_wait_bucket_) {
    auto it = waiters_.find(task->wait_state_);
    if (it != waiters_.end()) {
      auto& bucket = it->second;
      for (auto vit = bucket.begin(); vit != bucket.end(); ++vit) {
        if (*vit == task) {
          bucket.erase(vit);
          break;
        }
      }
    }
    task->in_wait_bucket_ = false;
  }
  if (task->in_timer_) {
    timers_.CancelKey(task->task_id_);
    task->wait_epoch_++;
    task->in_timer_ = false;
  }
}

bool Scheduler::WakeLocked(GuestTask* waiter, WaitState expected) {
  if (waiter->lifecycle_state_ != LifecycleState::kRunnable) return false;
  if (waiter->wait_state_ != expected) return false;  // 不在等该类事件
  if (!waiter->in_wait_bucket_ && !waiter->in_timer_) return false;
  if (stopping_.Load()) return false;  // §12.4：停止后不再注入

  // 14.8 wake 流程：同一锁内摘除 + 置状态 + ReadyQueue.Push
  RemoveWaiterLocked(waiter);
  waiter->wait_state_ = WaitState::kNone;
  // 不能在这里提前把 execution_state_ 改成 NotRunning：等待注册与
  // SwapFromTask 之间有一小段窗口，任务仍在 CPU 上。若此时被唤醒，
  // QueueWokenLocked 必须仍能看到 running_on_/switching_out_ 并把唤醒
  // 记为 deferred；否则会把正在运行的 fiber 投进 Ready，造成双 carrier
  // 跑同一任务（SwitchCarrierToTask 的 running_on CHECK）。
  QueueWokenLocked(waiter);  // 外部 wake 默认进全局 RunQueue
  return true;
}

void Scheduler::QueueWokenLocked(GuestTask* task) {
  if (task->execution_state_ == ExecutionState::kRunningOnCarrier ||
      task->switching_out_) {
    // 任务还在 CPU 上，或 fiber 上下文尚未保存完：入队会让另一个 Carrier
    // 恢复一个正在换出的 fiber（§5.4 明确禁止）。改由换出后的调度侧补投。
    task->wake_deferred_ = true;
    return;
  }
  if (task->native_affinity_ != nullptr) {
    PushAffinity(task->native_affinity_, task);
  } else {
    global_runq_.Push(task);  // 外部 wake 默认进全局 RunQueue
    NotifyWork();
  }
}

bool Scheduler::Wake(GuestTask* waiter, WaitState expected) {
  VmLockGuard lock(wait_mu_);
  return WakeLocked(waiter, expected);
}

bool Scheduler::WakeAny(GuestTask* waiter) {
  VmLockGuard lock(wait_mu_);
  if (waiter->lifecycle_state_ != LifecycleState::kRunnable) return false;
  if (!waiter->in_wait_bucket_ && !waiter->in_timer_) return false;
  if (stopping_.Load()) return false;
  // 14.8 wake 流程（不校验 kind）：同一锁内摘除 + 置状态 + ReadyQueue.Push
  RemoveWaiterLocked(waiter);
  waiter->wait_state_ = WaitState::kNone;
  QueueWokenLocked(waiter);
  return true;
}

void Scheduler::WaitUntil(TimePoint deadline) {
  VmUniqueLock lock(wait_mu_);
  GuestTask* task = CurrentTaskLocked();
  CHECK(task->native_state_ == NativeState::kNone);  // native 期间不得睡眠
  while (Now() < deadline) {
    task->deadline_ = deadline;
    if (task->wait_state_ == WaitState::kNone) {
      RegisterWaiterLocked(task, WaitState::kDeadline);
    }
    if (!task->in_timer_) {
      RegisterTimerLocked(task, deadline);
    }
    lock.Unlock();
    SwapFromTask(task, SwitchReason::kSleep);
    lock.Lock();
  }
}

void Scheduler::CheckDueTimers() {
  // timers_ 自带锁：先无锁窗口取到期项，再在 wait_mu_ 下迁移到 Ready
  runtime_lib::VmExpiredTimer expired;
  for (;;) {
    if (!timers_.PopExpired(Now(), &expired)) break;
    GuestTask* task = static_cast<GuestTask*>(expired.payload);
    VmLockGuard lock(wait_mu_);
    if (task == nullptr || !task->in_timer_) continue;
    if (task->lifecycle_state_ != LifecycleState::kRunnable) continue;
    // 14.8 wake 流程（deadline 到期）
    RemoveWaiterLocked(task);
    task->wait_state_ = WaitState::kNone;
    QueueWokenLocked(task);
  }
}

void Scheduler::ParkAfterWaitLocked(GuestTask* task) {
  // 14.8 防 lost wake：换出窗口内的 wake 由 QueueWokenLocked 记 deferred，
  // 此处换出已完成（fiber 上下文已保存），可以安全停放或补投。
  if (task->wait_state_ == WaitState::kNone) return;  // 已被摘除，等补投
  CHECK(task->in_wait_bucket_ || task->in_timer_);
  task->location_ = TaskLocation::kWaiting;
}

void Scheduler::ParkSuspendedLocked(GuestTask* task) {
  // 14.12：gc_state 已由 PollSafepoint 置 SUSPENDED
  CHECK(task->gc_state_ == GcState::kSuspended);
  CHECK(task->wait_state_ == WaitState::kNone);
  task->location_ = TaskLocation::kSuspended;
  suspended_.push_back(task);
}

void Scheduler::CompleteTaskLocked(GuestTask* task) {
  CHECK(task->pending_reason_ == SwitchReason::kDone);
  task->lifecycle_state_ = LifecycleState::kCompleted;
  task->execution_state_ = ExecutionState::kNotRunning;
  task->location_ = TaskLocation::kCompleted;
  task->current_carrier_ = nullptr;
  task->ReclaimFiber();  // 回收 fiber 栈
  completed_count_.FetchAdd(1);
}

// ---- GC safepoint（14.12 per-task）----

void Scheduler::RequestCheckpoint(GuestTask* task) {
  VmLockGuard lock(wait_mu_);
  if (task->lifecycle_state_ != LifecycleState::kRunnable) return;
  if (task->gc_state_ != GcState::kRunnable) return;
  // 管理态 RUNNABLE -> 请求停顿；WAITING 任务直接扫 root（14.12），
  // native 任务在返回 managed 时观察（PollSafepoint native 路径）。
  task->gc_state_ = GcState::kSafepointRequested;
}

void Scheduler::ResumeFromSafepoint(GuestTask* task) {
  VmLockGuard lock(wait_mu_);
  CHECK(task->gc_state_ == GcState::kSuspended);
  task->gc_state_ = GcState::kRunnable;
  for (auto it = suspended_.begin(); it != suspended_.end(); ++it) {
    if (*it == task) {
      suspended_.erase(it);
      break;
    }
  }
  global_runq_.Push(task);
  NotifyWork();
}

void Scheduler::ResumeAllSuspendedLocked() {
  for (GuestTask* task : suspended_) {
    task->gc_state_ = GcState::kRunnable;
    global_runq_.Push(task);
  }
  suspended_.clear();
  NotifyWork();
}

// ====================================================================
// 全局 STW 屏障（§9.2 / §9.4）
// ====================================================================

void Scheduler::AckProcessor(Processor* processor) {
  const uint64_t epoch = gc_epoch_.Load();
  uint64_t seen = processor->seen_gc_epoch.Load();
  if (seen == epoch) return;
  // §9.2：每个 P 只对同一 epoch 登记一次（CAS 幂等）；屏障判定按
  // 「全部 P 的 seen_gc_epoch == 当前 epoch」计算，不依赖可被覆盖的计数器，
  // 连续 GC 轮次下不会丢登记。
  if (processor->seen_gc_epoch.CompareExchangeStrong(seen, epoch)) {
    processor->at_safepoint.Store(true);
    safepoint_cv_.NotifyAll();
  }
}

bool Scheduler::AllProcessorsAcked(uint64_t epoch) const {
  for (const auto& processor : processors_) {
    if (processor->seen_gc_epoch.Load() != epoch) return false;
  }
  return true;
}

void Scheduler::SafepointPoll(Carrier* carrier, Processor* processor) {
  (void)carrier;
  for (;;) {
    if (!gc_requested_.Load()) return;
    const uint64_t epoch = gc_epoch_.Load();
    AckProcessor(processor);
    VmUniqueLock lock(safepoint_mu_);
    // 等待本 epoch 结束；醒来时可能已进入新 epoch -> 重新登记（§9.2）
    safepoint_cv_.Wait(lock, [this, epoch] {
      return stopping_.Load() || !gc_requested_.Load() ||
             gc_epoch_.Load() != epoch;
    });
    if (stopping_.Load() || !gc_requested_.Load()) return;
  }
}

bool Scheduler::BeginGcStw() {
  Carrier* carrier = tls_current_carrier_;
  Processor* processor = carrier != nullptr ? carrier->processor : nullptr;
  {
    VmLockGuard lock(safepoint_mu_);
    gc_epoch_.FetchAdd(1);
    gc_requested_.Store(true);
  }
  const uint64_t epoch = gc_epoch_.Load();
  work_cv_.NotifyAll();      // 唤醒空闲 P 参与屏障
  safepoint_cv_.NotifyAll();
  if (processor != nullptr) AckProcessor(processor);
  // 未绑定 P 不会运行任务：由请求方代为登记（绑定方取到 P 后仍会 SafepointPoll）
  for (const auto& p : processors_) {
    if (p->bound_carrier.Load() == nullptr) AckProcessor(p.get());
  }

  VmUniqueLock lock(safepoint_mu_);
  const bool parked = safepoint_cv_.WaitFor(
      lock, std::chrono::milliseconds(config_.safepoint_timeout_ms),
      [this, epoch] {
        return AllProcessorsAcked(epoch) && blocking_native_count_.Load() == 0;
      });
  if (!parked) {
    // §12.3 诊断：未在预算内到达 Safepoint
    std::fprintf(stderr,
                 "[dexvm][gc] safepoint timeout: acked=%u/%u blocking_native=%u "
                 "in_flight=%u epoch=%llu\n",
                 static_cast<unsigned>(parked_processors()), processor_count(),
                 blocking_native_count_.Load(),
                 clock_.in_flight.Load(VmMemoryOrder::kAcquire),
                 static_cast<unsigned long long>(epoch));
    for (const auto& p : processors_) {
      std::fprintf(stderr, "  P%llu seen=%llu at_sp=%d bound=%p\n",
                   static_cast<unsigned long long>(p->processor_id),
                   static_cast<unsigned long long>(p->seen_gc_epoch.Load()),
                   p->at_safepoint.Load() ? 1 : 0,
                   static_cast<void*>(p->bound_carrier.Load()));
    }
  }

  Carrier* expected = nullptr;
  if (!gc_owner_.CompareExchangeStrong(expected, carrier)) {
    // 并发 GC 请求按 epoch 合并：等待现有 owner 完成，不启动第二个 GC
    safepoint_cv_.Wait(lock, [this, epoch] {
      return stopping_.Load() || !gc_requested_.Load() ||
             gc_epoch_.Load() != epoch;
    });
    return false;
  }
  return true;
}

void Scheduler::EndGcStw() {
  {
    VmLockGuard lock(safepoint_mu_);
    gc_owner_.Store(nullptr);
    gc_requested_.Store(false);
    for (auto& processor : processors_) {
      processor->at_safepoint.Store(false);
    }
  }
  {
    VmLockGuard lock(wait_mu_);
    ResumeAllSuspendedLocked();
  }
  safepoint_cv_.NotifyAll();
  work_cv_.NotifyAll();
}

// ====================================================================
// 根枚举（§9.5）
// ====================================================================

void Scheduler::VisitRootRanges(void (*add)(void* base, size_t bytes, void* arg),
                                void* arg) {
  std::vector<Carrier*> carriers;
  {
    VmLockGuard lock(pool_mu_);
    for (auto& carrier : carriers_) carriers.push_back(carrier.get());
  }
  // 全部 Carrier 的调度器换出点（callee-saved 可能持 guest 引用）
  for (Carrier* carrier : carriers) {
    add(carrier->scheduler_context.bytes, sizeof(carrier->scheduler_context.bytes),
        arg);
  }

  // fiber 栈范围在 wait_mu_ 下快照：完成回收（munmap）与枚举互斥，
  // 回调在锁外执行（回调里再注册/注销不得自锁）。
  std::vector<std::pair<void*, size_t>> ranges;
  {
    VmLockGuard lock(wait_mu_);
    VmLockGuard tasks_lock(tasks_mu_);
    for (auto& owned : tasks_) {
      GuestTask* task = owned.get();
      FiberContext& fiber = task->fiber_;
      if (fiber.stack_base != nullptr && fiber.stack_size > 0) {
        // 可用栈区（低地址 guard page PROT_NONE 不可读，须跳过）
        const size_t guard =
            fiber.map_size > fiber.stack_size ? fiber.map_size - fiber.stack_size : 0;
        ranges.emplace_back(fiber.stack_base + guard, fiber.stack_size);
      }
      // fiber 寄存器保存区（换出点 callee-saved 可能持 guest 引用）
      ranges.emplace_back(fiber.uc.bytes, sizeof(fiber.uc.bytes));
    }
  }
  for (const auto& range : ranges) add(range.first, range.second, arg);
}

// ====================================================================
// 观测
// ====================================================================

GuestTask* Scheduler::CurrentTask() { return tls_current_task_; }

Carrier* Scheduler::CurrentCarrier() { return tls_current_carrier_; }

TimePoint Scheduler::Now() { return std::chrono::steady_clock::now(); }

Carrier* Scheduler::carrier() {
  if (tls_current_carrier_ != nullptr) return tls_current_carrier_;
  VmLockGuard lock(pool_mu_);
  return carriers_.empty() ? nullptr : carriers_.front().get();
}

uint32_t Scheduler::carrier_count() const {
  VmLockGuard lock(pool_mu_);
  return static_cast<uint32_t>(carriers_.size());
}

size_t Scheduler::ReadyCount() const {
  size_t n = global_runq_.Size();
  for (const auto& processor : processors_) {
    n += processor->local_runq.ApproxSize();
  }
  return n + affinity_pending_.Load();
}

size_t Scheduler::LiveFiberStacks() const { return live_fiber_stacks_.Load(); }

size_t Scheduler::completed_count() const { return completed_count_.Load(); }

uint64_t Scheduler::switch_count() const { return switch_count_.Load(); }

uint64_t Scheduler::release_count() const { return release_count_.Load(); }

uint64_t Scheduler::steal_count() const { return steal_count_.Load(); }

uint64_t Scheduler::handoff_count() const { return handoff_count_.Load(); }

uint64_t Scheduler::parked_processors() const {
  const uint64_t epoch = gc_epoch_.Load();
  uint64_t n = 0;
  for (const auto& processor : processors_) {
    if (processor->seen_gc_epoch.Load() == epoch) ++n;
  }
  return n;
}

}  // namespace dexvm::coroutine

// ---- VM scheduler 接线（GuestTask/调度接线，docs 04 章 14.2/14.8）----
// core/builtins.cc 的 Thread/Object/Unsafe 内建经 coroutine/scheduler_ops.h
// 调入本实现（Spawn/WaitGen/Wake/Yield 面）。链入本 TU 的二进制
// （thread_wait 冒烟、设备 dexvm_coroutine）调 InstallVmSchedBackend 装载；
// 不链 coroutine/ 的既有宿主测试脚本零改（VM 侧自动退化旧单流）。
namespace {

using dexvm::coroutine::Carrier;
using dexvm::coroutine::FiberContext;
using dexvm::coroutine::GuestTask;
using dexvm::coroutine::Priority;
using dexvm::coroutine::Scheduler;
using dexvm::coroutine::SchedulerConfig;
using dexvm::coroutine::TimePoint;
using dexvm::coroutine::WaitState;

// run_main 的调度配置：per-task 执行上下文（§7.1/§7.2）与 VM 级线程/monitor
// 注册表（§7.3）落地后，VM 后端默认走多 Carrier GMP（§17 推导 P 数）。
//   DEXVM_GMP_PROCESSORS=N  指定 P / Carrier 数
//   DEXVM_GMP_FLAT=1        全部 Ready 任务走全局队列（单队列确定性对照）
//   DEXVM_GMP=0             退回 M1 单 P 扁平调度（回归对照）
SchedulerConfig VmSchedConfig() {
  const char* gmp = std::getenv("DEXVM_GMP");
  if (gmp != nullptr && *gmp == '0') return SchedulerConfig::Flat();
  SchedulerConfig config = SchedulerConfig::Default();
  const char* procs = std::getenv("DEXVM_GMP_PROCESSORS");
  if (procs != nullptr && *procs != '\0') {
    const long n = std::strtol(procs, nullptr, 10);
    if (n <= 0) return SchedulerConfig::Flat();
    config = SchedulerConfig::WithProcessors(static_cast<uint32_t>(n));
  }
  const char* flat = std::getenv("DEXVM_GMP_FLAT");
  if (flat != nullptr && *flat == '1') config.flat_queue = true;
  return config;
}

// 会话内唯一调度器：必须进程级可见——多 Carrier 下 Spawn/Wake/RequestStop/
// BeginGcStw 会从任意 Carrier 线程调进来，thread_local 在那些线程上是 nullptr。
std::atomic<Scheduler*> g_vm_sched{nullptr};
Scheduler* VmSched() { return g_vm_sched.load(std::memory_order_acquire); }

struct VmEntryPayload {
  void (*entry)(void*, void*);
  void* arg;
};

void VmEntryTramp(GuestTask* task, void* raw) {
  VmEntryPayload* p = static_cast<VmEntryPayload*>(raw);
  void (*entry)(void*, void*) = p->entry;
  void* arg = p->arg;
  delete p;
  entry(task, arg);
}

WaitState MapWaitKind(int kind) {
  switch (kind) {
    case 1: return WaitState::kMutex;
    case 2: return WaitState::kMonitor;
    case 3: return WaitState::kCondition;
    case 4: return WaitState::kDeadline;
    case 5: return WaitState::kJoin;
    default: return WaitState::kCondition;
  }
}

bool OpsRunMain(void (*entry)(void*, void*), void* arg, unsigned timeout_ms) {
  Scheduler sched(VmSchedConfig());
  g_vm_sched.store(&sched, std::memory_order_release);
  auto* p = new VmEntryPayload{entry, arg};
  // main GuestTask 与 Thread.start spawn 同口径（kGuestStackBytes=4MB）。
  // 【配套缓解，非根因结论】业务代码不应深递归；若观测到栈深增长/溢出，
  // 根因是语义偏差制造的人工递归或终止条件失效（见 CrashGuard 帧链形态
  // 诊断 + jni_deep 压力）。栈口径只统一，不掩盖：溢出一律经解释器栈护栏
  // 抛 StackOverflowError 归因，不靠加大栈吞掉。
  GuestTask* main_task =
      sched.Spawn(&VmEntryTramp, p, Priority::kP1, dexvm::runtime::kGuestStackBytes);
  if (main_task == nullptr) {
    delete p;
    g_vm_sched.store(nullptr, std::memory_order_release);
    return false;
  }
  bool ok = sched.Run(std::chrono::milliseconds(timeout_ms));
  g_vm_sched.store(nullptr, std::memory_order_release);
  return ok;
}

void* OpsSpawn(void (*entry)(void*, void*), void* arg, unsigned stack_bytes) {
  Scheduler* s = VmSched();
  if (s == nullptr) return nullptr;
  auto* p = new VmEntryPayload{entry, arg};
  GuestTask* task = s->Spawn(&VmEntryTramp, p, Priority::kP2, stack_bytes);
  if (task == nullptr) delete p;
  return task;
}

bool OpsWait(int kind, long long deadline_ms, bool (*pred)(void*), void* arg) {
  Scheduler* s = VmSched();
  if (s == nullptr) return pred(arg);
  // deadline_ms = now_ms() 约定的绝对单调时刻（与 TimePoint 同 steady epoch）；
  // <0 = 无期限。
  TimePoint dl = deadline_ms < 0
                     ? TimePoint::max()
                     : TimePoint(std::chrono::milliseconds(deadline_ms));
  return s->WaitGen(MapWaitKind(kind), dl, [&] { return pred(arg); });
}

void OpsWake(void* task, int kind) {
  Scheduler* s = VmSched();
  if (s == nullptr || task == nullptr) return;
  GuestTask* t = static_cast<GuestTask*>(task);
  if (kind == 0) {
    s->WakeAny(t);
  } else {
    s->Wake(t, MapWaitKind(kind));
  }
}

bool OpsYieldNow() {
  GuestTask* t = Scheduler::CurrentTask();
  if (t == nullptr || VmSched() == nullptr) return false;
  return t->Yield();
}

bool OpsHasReady() {
  Scheduler* s = VmSched();
  return s != nullptr && s->ReadyCount() > 0;
}

void OpsRequestStop() {
  if (Scheduler* s = VmSched(); s != nullptr) s->RequestStop();
}

void* OpsCurrentTask() { return Scheduler::CurrentTask(); }

void OpsVisitStacks(void (*add)(void* base, size_t bytes, void* arg), void* arg) {
  if (Scheduler* s = VmSched(); s != nullptr) s->VisitRootRanges(add, arg);
}

// 全局 STW：GC owner 选举 + 等待全部 Carrier 到达同一 epoch（§9.4）。
bool OpsBeginGcStw() {
  Scheduler* s = VmSched();
  return s != nullptr ? s->BeginGcStw() : true;
}

void OpsEndGcStw() {
  if (Scheduler* s = VmSched(); s != nullptr) s->EndGcStw();
}

// 当前 guest task 的 fiber 栈边界（解释器 StackOverflowError 预检消费）：
// low = guard 页下沿（可用栈底），high = mmap 顶端。非 task 上下文 = false。
bool OpsCurrentStackBounds(uintptr_t* low, uintptr_t* high) {
  GuestTask* t = Scheduler::CurrentTask();
  if (t == nullptr) return false;
  const FiberContext& f = t->fiber();
  if (f.stack_base == nullptr) return false;
  if (low != nullptr) {
    *low = reinterpret_cast<uintptr_t>(f.guard_page != nullptr ? f.guard_page
                                                              : f.stack_base);
  }
  if (high != nullptr) *high = reinterpret_cast<uintptr_t>(f.stack_base + f.map_size);
  return true;
}

long long OpsNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             Scheduler::Now().time_since_epoch())
      .count();
}

}  // namespace

namespace dexvm::runtime {

// 接线表出口：消费方（thread_wait 冒烟 / jni/runtime_contract 设备考）自行
// SetGuestSchedOps(VmSchedBackendOps()) 装载——本 TU 不引用 builtins.cc 符号，
// 既有宿主脚本（不链 builtins 的 coroutine_tests 等）零改。
namespace {

runtime_lib::VmAtomic<const GuestTaskContextHooks*> g_task_ctx_hooks{nullptr};
runtime_lib::VmAtomic<const CarrierThreadHooks*> g_carrier_hooks{nullptr};

}  // namespace

void SetGuestTaskContextHooks(const GuestTaskContextHooks* hooks) {
  g_task_ctx_hooks.Store(hooks, runtime_lib::VmMemoryOrder::kRelease);
}

const GuestTaskContextHooks* GuestTaskContextHooksCurrent() {
  return g_task_ctx_hooks.Load(runtime_lib::VmMemoryOrder::kAcquire);
}

void SetCarrierThreadHooks(const CarrierThreadHooks* hooks) {
  g_carrier_hooks.Store(hooks, runtime_lib::VmMemoryOrder::kRelease);
}

const CarrierThreadHooks* CarrierThreadHooksCurrent() {
  return g_carrier_hooks.Load(runtime_lib::VmMemoryOrder::kAcquire);
}

const GuestSchedOps* VmSchedBackendOps() {
  static const GuestSchedOps kOps = {
      &OpsRunMain,  &OpsSpawn,     &OpsWait,      &OpsWake,       &OpsYieldNow,
      &OpsHasReady, &OpsRequestStop, &OpsCurrentTask, &OpsNowMs, &OpsVisitStacks,
      &OpsCurrentStackBounds, &OpsBeginGcStw, &OpsEndGcStw,
  };
  return &kOps;
}

}  // namespace dexvm::runtime
