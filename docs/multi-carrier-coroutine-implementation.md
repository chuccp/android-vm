# Go 风格 GMP 多 Carrier 协程运行时最终方案

> 状态：native primitives 已接入 Scheduler；Thread 家族和
> `VmAtomic/VmFence/VmMutex/VmCondVar/VmSharedMutex/VmTimerQueue/
> CarrierThreadHandle` facade 已完成 native seam 绑定并迁移到
> `runtime-lib/src/main/java/java/lang`；完整 GMP 多 Carrier 调度仍未切换
>
> 目标：把单 Guest App 内“1 个 OS 线程 + M 个 fiber”的托管 Java
> 调度模型升级为参考 Go Runtime GMP 设计的“N 个 OS 线程 +
> M 个 fiber”的 M:N 调度模型。
>
> 依据：[`vm-host-seam-architecture.md`](vm-host-seam-architecture.md)（LOCKED v1.5）。
> 本文与该文冲突时以该文为准；涉及分层、owner、facade、handle 和验收门禁的判断
> 不得自行改写。

## 1. 结论

最终采用完整 Go 风格 GMP：每个 P 拥有独立调度循环和本地 RunQueue，
P 之间启用 work stealing；阻塞 native 的 M 释放 P，GuestTask 可跨 P/M
迁移，执行上下文、JNI、ThreadLocal 和 GC 状态随任务移动。

这不是简单地把 `Carrier carrier_` 改成数组。当前 Heap、ClassLinker、
monitor、解释器帧、JNI 注册表和 GC 都依赖单执行流假设，必须同时补齐
并发协议、Safepoint 和 GC 锁交接。Fiber 仍使用固定容量栈，GC 仍使用 STW。

## 2. 范围与边界

### 2.1 本方案范围

- 单个 Guest App 内的 DEX/Java `Thread` 可并行执行。
- 保留现有 stackful fiber 和独立固定容量栈。
- 使用 GMP、本地/全局 RunQueue、work stealing 和 M/P handoff。
- 支持 Java `Thread`、Object monitor、LockSupport 和 timer 的并发语义。
- 支持跨 P/M 迁移、GC Safepoint、native callback 和 VM shutdown。
- Processor/Carrier 数量可配置；单 P 仅用于故障对照。

### 2.2 方案边界

- GC 采用 STW mark-sweep，不在本方案中实现并发标记、写屏障和 mark assist。
- Fiber 栈不采用 Go 式复制或动态增长。
- 不要求 Java `Thread` 永久绑定某个 OS 线程。
- 不重写所有 Android Framework API 的线程语义。
- 不承诺与 ART 完全相同的 GC 停顿和线程调度指标。
- 不把 Guest Native `pthread` 与 Guest Java `Thread` 强行合并为同一张线程表。
- `System.exit`、Runtime halt 和 shutdown hook 由 AppProcessManager 的 Guest
  进程生命周期处理，不在 GMP 调度器内伪造 Linux 进程退出。

### 2.3 低层实现所有权

Java 语义由本 VM 实现，不能把行为委托给宿主 ART/JVM 的 `Thread`、
monitor、ThreadLocal、GC 或内存模型。宿主 OS 和编译器只提供机器后端。

| 能力 | 本 VM 自有实现 | 宿主只提供 |
| --- | --- | --- |
| Java Thread | Guest Java 状态机 + GuestTask/Carrier/P 执行机 | OS 线程创建/销毁 |
| 调度 | RunQueue、timer、wait/wake、fairness | futex/condvar 唤醒原语 |
| 上下文切换 | `fiber_switch.S` 保存/恢复寄存器 | 栈映射系统调用 |
| 原子/内存序 | Java 可见的 atomic、fence、barrier 契约 | CAS、LL/SC、CPU fence 指令 |
| monitor | owner、重入计数、waiter、wait/notify | 等待队列唤醒后端 |
| ThreadLocal | Guest Thread 持有的 Java map | 无 |
| GC/Ref | mark、sweep、ReferenceProcessor | mmap/munmap |
| JNI | JNIEnv、handle table、Attach/Detach | 宿主 native call 入口 |

容器、内存分配器和宿主 syscall 可以使用 C++/OS 基础设施，但不得把它们的
默认并发语义直接当作 Java 语义。所有关键原语必须通过 VM-owned wrapper
暴露，例如 `VmAtomic<T>`、`VmFence`、`VmMutex`、`VmCondVar`、`VmSharedMutex`
和 `VmTimerQueue`，并为 AArch64/x86_64 后端分别验证。

STL 容器只承担存储职责；入队、唤醒、内存序、任务所有权和超时语义仍由
VM wrapper 明确定义。`CarrierThreadHandle` 可以创建真实 OS 线程，但 Java
Thread 的身份、句柄、TLS、JNIEnv 和生命周期不由宿主线程对象决定。

#### 2.3.1 Native runtime-lib 落位

下列类型是 C++ 的 native VM runtime-lib，不是 Guest Java 基础 APK：

```text
app/src/main/cpp/runtime_lib/
  primitives.h         -> umbrella include
  atomic.h              -> VmAtomic<T>
  fence.h               -> VmFence
  mutex.h               -> VmMutex
  condition_variable.h  -> VmCondVar
  shared_mutex.h        -> VmSharedMutex
  timer_queue.h         -> VmTimerQueue
  carrier_thread.h      -> CarrierThreadHandle
```

这些文件由独立 CMake target `dexvm_runtime_primitives` 编译，随后链接到
`dexvm_coroutine` 和最终 `libdexvm.so`。

当前已落地：

- native primitive headers/source、umbrella `primitives.h` 和
  `dexvm_runtime_primitives` target；
- Scheduler 已使用 `VmMutex`、`VmCondVar` 和 `VmTimerQueue`；
- arm64-v8a 与 x86_64 的 `dexvm_coroutine`、完整 `libdexvm.so` 均构建通过；
- `VmAtomic/VmFence/VmMutex/VmCondVar/VmSharedMutex/VmTimerQueue/
  CarrierThreadHandle` 的 Guest Java facade 已加入 `runtime-lib`;
- 全部 facade native 方法已由 `BindWellKnownNatives` 绑定到
  `core/builtins_runtime_primitives.cc`;
- `VmAtomic` 的 Guest 引用值在 native 原子槽内通过 Heap pin/unpin 保活;
- `VmTimerQueue` 使用 VM 单调时钟 deadline 和 generation cancellation;
- `CarrierThreadHandle.start(Runnable)` 在 GMP handoff 落地前明确抛
  `UnsupportedOperationException`，不会把 Guest Java 回调错误地跑在未接管的
  OS 线程上。

明确边界：

- `runtime-lib/src/main/java` 是 Guest Java 基础 APK，不承载 C++ 模板或
  OS mutex；
- 普通非并发 JDK/Android SDK 数据类可按需通过宿主反射加载；
- `Thread`、monitor、AQS、锁、Condition、同步器、阻塞队列和原子类属于
  Java 并发语义，**MUST** 作为 Guest DEX owner 在 VM 中解释执行；
- JUC/并发类 **MUST NOT** 通过 host-backed method 在宿主 ART 上执行；它们
  只能消费 VM-owned `VmAtomic/VmFence/VmMutex/VmCondVar`、monitor 和
  `LockSupport` parking 原语；
- `runtime-lib` 只保留直接调用窄 VM seam 的并发 owner，以及这些
  owner/facade 必需的最小支撑闭包；
- Guest Java 编译壳按锁定架构统一放在
  `runtime-lib/src/main/java/java/lang/`：
  `VmAtomic.java`、`VmFence.java`、`VmMutex.java`、`VmCondVar.java`、
  `VmSharedMutex.java`、`VmTimerQueue.java`、`CarrierThreadHandle.java`；
- 这些类型不是 Android API，不允许再放入 `android.os`；
- 这些 Java 类只持有 native handle 或声明 intrinsic 方法，不复制状态机；
- `coroutine/`、`core/`、`memory/` 只能消费这些 wrapper，不能各自复制 CAS、
  fence、mutex、timer 或 Carrier 线程实现；
- `VmAtomic/VmFence` 表达 Java 可见内存序，宿主 intrinsic 只是后端；
- `VmTimerQueue` 使用 VM deadline/epoch，不复用宿主 Java scheduler；
- `CarrierThreadHandle` 封装 OS 线程生命周期，不把宿主线程身份暴露为
  Java Thread；
- Guest Java 若需要访问相关能力，只能通过窄 `Vm*` bridge，不得直接链接
  C++ 类型。

Thread 家族已经采用同一模式完成切换：

- `java.lang.Thread`、`ThreadGroup`、`Thread.State`、UEH、`ThreadDeath`、
  `ThreadLocal`、`InheritableThreadLocal`、`ThreadLocalRandom`、
  `LockSupport` 均由 runtime-lib Guest Java 提供；
- name/priority/group/daemon/target/context loader、started 状态、join 和
  UEH 派发由 Java 持有；
- `VmThreadHost` 只暴露 current task、start/spawn、join wait、interrupt、
  state/stack/thread snapshot 和 per-Thread 随机种子槽；
- `VmMonitorHost` 暴露 owner/waiter/reentrant wait 机制，`VmParkHost`
  暴露 permit wait/wake 与 blocker 存储；
- C++ 只保留 GuestTask、Carrier、scheduler、monitor 侧表、park/wake、
  native cleanup、JNI 和 GC 等执行机器内部机制；
- `builtin_classes.def` 不再登记上述公开 Thread 类型，C++ 也不再创建同名
  类；不存在第二套公开状态机。

该规则适用于所有 Guest Java 可观察面：字段、状态机、参数校验和组合逻辑
归 `runtime-lib` Java；`Vm*Host` 只声明 VM/host seam。GuestTask、GC、Heap、
monitor owner 表、JNI handle、调度和内存序等执行机器内部机制继续留在
native。不能用“Java 能写”作为把 GC 或 Scheduler 搬进 Guest Java 的理由。

#### 2.3.2 Thread 与并发 facade 的最终归属

| Guest 可观察面 | Java owner | Native seam | 当前状态 |
| --- | --- | --- | --- |
| `Thread` | 构造、name/priority/group/daemon/context loader、started、join、UEH | `VmThreadHost` | 已完成 |
| `Thread.State` | Java enum；native 只返回状态码 | `VmThreadHost.getState` | 已完成 |
| `ThreadGroup` | 父子关系、成员、active/enumerate、UEH 委派 | active thread snapshot | 已完成 |
| `ThreadDeath` | Java `Error` 类型 | termination diagnostics | 已完成 |
| `LockSupport` | permit/blocker/超时和中断组合 | `VmParkHost` | 已完成 |
| `ThreadLocal` / `InheritableThreadLocal` | weak-key map、childValue、remove | Thread 生命周期清理 | 已完成 |
| `ThreadLocalRandom` | 种子、probe、mix/LCG 算法 | per-Thread seed/probe 槽 | 已完成 |
| `HandlerThread` | Looper 建立、阻塞派发、quit/quitSafely、tid 生命周期 | `Thread.start` + `Looper` + monitor wait/wake | 已完成 |
| `Object.wait/notify/notifyAll` | `Object` bootstrap 调用面保留 intrinsic | `VmMonitorHost`/monitor owner 表 | 已接线 |
| `Unsafe.park/unpark` | Unsafe 低层 native 面 | GuestTask park permit/wake | 已完成 |
| `VmAtomic<T>` | Java 句柄和关闭状态 | `VmAtomic<void*>` + Heap pin | 已完成 |
| `VmFence` | 静态方法签名 | acquire/release/acq_rel/seq_cst | 已完成 |
| `VmMutex` | Java 句柄和关闭状态 | `VmMutex` | 已完成 |
| `VmCondVar` | Java 句柄、timeout 和 interruption facade | `VmCondVar` + `VmMutex` | 已完成低层语义 |
| `VmSharedMutex` | Java 句柄和关闭状态 | `VmSharedMutex` | 已完成 |
| `VmTimerQueue` | Java 句柄、long[] 输出校验 | `VmTimerQueue` | 已完成 |
| `CarrierThreadHandle` | OS 线程句柄生命周期 | `CarrierThreadHandle` | 已完成；Guest Java start 待 GMP |

`Object` 与 `Unsafe` 是 VM bootstrap/执行机根类型，不能像普通 Guest API
那样整体替换成 Java 类。它们的公开调用面仍为窄 intrinsic，但实际状态的唯一
owner 分别是 monitor 侧表和 GuestTask park 状态，不能另建 Java 或 C++ 影子
状态机。

`VmCondVar.await` 是低层 OS 阻塞接缝，只供 VM 内部线程或未来 GMP Carrier
使用。当前单个 managed Carrier 上若由 GuestTask 直接无限等待，会阻塞其他
GuestTask，因此普通 Guest 并发 API 必须继续使用 `Object.wait`、
`LockSupport` 或 Java `java.util.concurrent` 组合语义。

线程与并发 facade 的完成判据：

- 公开类只有一个 owner，同名描述符不同时出现在 builtin manifest 和 lib；
- Guest APK 实际包含 Java owner 和 facade 类；
- 每个 native 方法都有 intrinsic 绑定，不允许运行期才暴露
  `UnsatisfiedLinkError`；
- C++ 不按字段名或字段偏移读取 `theCurrentThread`、`allThreads`、
  `nativeHandle` 等普通公开 Java 类；Java 状态通过 seam 参数或 getter/setter
  传递，D8 重排字段不影响 native 行为；
- guest thread 终止时唤醒 joiner、移出 registry、清理 ThreadLocal；
- arm64-v8a、x86_64 构建通过，设备 harness 覆盖 Thread、monitor、park、
  ThreadLocal、ThreadLocalRandom、原子、mutex、timer 和 carrier guard。

2026-12-11 的当前验证快照：

- `runtime-lib` guest APK 构建通过；
- Thread 家族和七个并发 facade 均进入 DEX；
- DEX native 方法数量与 `BindWellKnownNatives` 绑定表逐类一致；
- arm64-v8a、x86_64 完整 `libdexvm.so` 链接通过；
- x86_64 `dexvm_thread_wait_smoke` 设备 harness 构建通过；
- 设备侧执行结果以 README「当前状态」和对应测试脚本输出为准，本文不单独声明
  设备探针结论；多 Carrier 切换后必须重新执行 Thread、monitor、park、GC 和
  Kotlin 协程设备回归。

#### 2.3.3 与 View 分层模式的对应关系

View 当前的分层是：

```text
runtime-lib/.../View.java        Guest public/protected 状态与语义
runtime-lib/.../VmViewHost.java  窄 native intrinsic seam
builtins_vm_view_host.cc         LinkClass 后绑定 VmViewHost intrinsic
framework_view/render             C++ traversal、物化、输入和绘制
```

这套模式不适用于 `VmAtomic/VmMutex/VmTimerQueue`：

- 它们是 VM 内部执行原语，没有 Guest Java 公共 API；
- 按锁定架构 §3.1，VM internal facade 类固定放在
  `runtime-lib/src/main/java/java/lang/`，不得放入 `android.os`，也不得在 lib
  复制公开状态机；
- 状态和机器实现放在 native runtime-lib
  `app/src/main/cpp/runtime_lib/`；
- VM internal facade 放在
  `runtime-lib/src/main/java/java/lang/`，方法由 intrinsic 转发；
- Thread 的 Guest Java seam 位于
  `runtime-lib/src/main/java/java/lang/VmThreadHost.java`；
- monitor/park seam 位于 `java/lang/VmMonitorHost.java` 和
  `java/util/concurrent/locks/VmParkHost.java`；
- Scheduler、Heap、monitor、JNI 和 coroutine 直接消费 C++ wrapper；
- 若将来某个 Android Java API 确实需要专用能力，再新增类似
  `VmViewHost` 的窄 Guest Java facade，由 intrinsic 注册，不导出 C++ 类型。

## 3. 当前基线

### 3.1 调度器

当前 [`Scheduler`](../app/src/main/cpp/coroutine/scheduler.h) 包含：

- 一个 `Carrier carrier_`；
- 一个 `UContextStorage sched_uc_`；
- 一个共享 ReadyQueue、WaitQueue 和 TimerHeap；
- 一个 `Run()` 调度循环；
- 一个线程局部的 `tls_current_task_`。

任务通过 [`fiber_switch.S`](../app/src/main/cpp/coroutine/fiber_switch.S)
在任务栈和调度器栈之间切换。因此 fiber 本身已经具备跨 Carrier 恢复的
基础，但任务状态、VM 状态和全局侧表尚不满足并发访问。

### 3.2 当前单流假设

以下位置明确依赖单 Carrier：

- [`scheduler.h`](../app/src/main/cpp/coroutine/scheduler.h) 只有一个
  `Carrier` 和一个调度器上下文。
- [`gc.cc`](../app/src/main/cpp/core/gc.cc) 假设除当前任务外，其他任务
  都已经停在 fiber 换出点。
- [`heap.h`](../app/src/main/cpp/memory/heap.h) 的分配表和空闲链没有锁。
- [`interpreter.h`](../app/src/main/cpp/core/interpreter.h) 的
  `pending_exception` 和 `frame_stack` 是 VM 级共享字段。
- [`builtins_thread.cc`](../app/src/main/cpp/core/builtins_thread.cc) 的
 Ready/Resolve/Join/Monitor 侧表大多被声明为 `thread_local`。
- [`scheduler_ops.h`](../app/src/main/cpp/coroutine/scheduler_ops.h) 的
  backend 当前通过线程局部指针接线。

另外，当前 `ReadyPopLocked()` 每次都遍历所有优先级队列和其中全部任务，
再通过第二轮遍历删除目标任务，复杂度为 O(M)。Go 风格方案会改成：

- P 本地 RunQueue；
- 全局注入 RunQueue；
- 队首/队尾所有权；
- 从其他 P 批量窃取任务；
- 不再由每个调度决策扫描全部任务。

## 4. 目标架构

```text
                 +-------------------------------+
                 |     Global Scheduler State    |
                 | global runq / wait / timer    |
                 | safepoint / stop              |
                 +-------------------------------+
                          ^           ^
              外部注入     |           |     外部注入
                          |           |
                 +----------------+ +----------------+
                 | Processor P0   | | Processor P1   |
                 | local RunQueue | | local RunQueue |
                 | schedule loop  | | schedule loop  |
                 +----------------+ +----------------+
                          |  steal tasks  |
                          +<------------->+
                          |           |
                 +----------------+ +----------------+
                 | Carrier M0     | | Carrier M1     |
                 | OS thread      | | OS thread      |
                 +----------------+ +----------------+
                          |           |
                 +----------------+ +----------------+
                 | GuestTask G0   | | GuestTask G1   |
                 | fiber          | | fiber          |
                 +----------------+ +----------------+
```

约束：

- GuestTask、Processor 和 Carrier 不是永久一一绑定关系。
- 每个 P 同时最多运行一个 G；每个 M 同时最多绑定一个 P。
- 一个 G 同时只有一个可运行位置或一个等待状态；不得重复入队。
- Local RunQueue 只允许 owner P 操作或 thief 按 steal 协议访问。
- Fiber 换出完成前，任何其他 M 都不得恢复或回收其栈。

## 5. 最终调度模型

### 5.1 GMP 映射

参考 Go Runtime 的 GMP 模型，但保留当前 VM 的 stackful fiber 和 Java
`Thread` 语义。

| Go | 本 VM | 职责 |
| --- | --- | --- |
| `G` goroutine | `GuestTask` + fiber | 托管执行实例 |
| `M` machine | `Carrier` | 真实 OS 线程和执行资源 |
| `P` processor | `Processor` | 调度上下文、本地 RunQueue、调度循环 |
| global run queue | 全局注入队列 | 接收外部 spawn/wake、过度负载和公平调度任务 |
| scheduler | 每个 P 的 schedule loop | 自行选择下一个 G，并参与 work stealing |

目标不是复刻 Go 的所有细节，而是复刻三个关键机制：

1. 每个 P 有本地运行队列，避免所有调度都争用一把全局锁；
2. P 之间通过 work stealing 均衡负载；
3. 任务在任一 P/M 上恢复，线程身份、TLS 和执行上下文随任务安装。

Go 的多调度循环不是多个互不知情的调度器。所有 P 最终共享同一套 VM
Heap、WaitQueue、Timer、停止协议和 Safepoint 状态。

### 5.2 Processor、Carrier 与全局状态

核心数据结构：

```cpp
struct Processor {
  uint64_t processor_id;
  Carrier* bound_carrier = nullptr;
  LocalRunQueue local_runq;
  GuestTask* current_task = nullptr;
  uint64_t schedule_tick = 0;
  VmAtomic<bool> at_safepoint{false};
  uint64_t steal_epoch = 0;
  VmAtomic<uint64_t> seen_gc_epoch{0};
};

enum class CarrierState {
  kIdle,          // 没有绑定 P
  kWaitingForP,   // native 已返回，等待重新取得 P
  kScheduling,    // 绑定 P，正在 ScheduleLoop
  kRunningTask,   // 绑定 P，正在执行 GuestTask
  kBlockedNative, // 已释放 P，阻塞在 native/syscall
  kStopping,
  kStopped,
};
```

该枚举替换 `coroutine/scheduler.h` 现有的 `CarrierState`
（`kIdle/kReady/kRunningTask/kPinnedToTask/kStopping`）；实现时必须一次性替换，
不能并存两套同名枚举。

```cpp

enum class NativeState {
  kNone,
  kPinnedFast,      // 有界、短时 native，可保留 P
  kBlocking,        // 可能阻塞 OS 线程，必须 handoff P
  kNativeCallback,  // native 回调托管 Java，复用当前 GuestTask
};

struct Carrier {
  uint64_t carrier_id;
  CarrierThreadHandle host_thread;
  bool owns_host_thread = true;
  UContextStorage scheduler_context;
  AffinityRunQueue affinity_runq;
  Processor* processor = nullptr;
  GuestTask* current_task = nullptr;
  VmAtomic<NativeState> native_state{NativeState::kNone};
  uint32_t native_pin_count = 0;
  VmAtomic<CarrierState> state{CarrierState::kIdle};
};

struct GlobalSchedulerState {
  RunQueue global_runq;
  WaitQueues wait_queues;
  TimerHeap timers;

  VmMutex carrier_pool_mu;
  VmCondVar carrier_pool_cv;
  VmMutex inject_mu;
  VmCondVar inject_cv;

  std::vector<Carrier*> idle_carriers;
  std::vector<Processor*> idle_processors;
  std::vector<Carrier*> all_carriers;
  std::vector<Processor*> processors;

  VmAtomic<bool> stopping{false};
  VmAtomic<bool> gc_requested{false};
  VmAtomic<uint64_t> stop_epoch{0};
  VmAtomic<uint64_t> activity_epoch{0};
  VmAtomic<uint32_t> blocking_native_count{0};
};
```

所有权规则：

- P 的本地 RunQueue 由其 owner P 正常 push/pop；
- 其他 P 只能通过 steal 协议从对端队列头部批量取任务；
- 外部 spawn/wake 默认先进入全局 RunQueue；
- P 在本地队列为空时先检查全局 RunQueue，再尝试 work stealing；
- `Processor::current_task` 表示当前由该 P 推进的 DEX 执行；
- `Carrier::current_task` 表示当前 fiber 栈仍绑定在该 M 上的 GuestTask；
- 正常执行时两者相同；native handoff 后 `Processor::current_task=nullptr`，
  但 `Carrier::current_task` 仍保留被 native 阻塞的 GuestTask；
- `Processor::current_task`、`Carrier::current_task` 和 `Carrier::processor`
  只能在明确的所有权交接点修改；
- WaitQueue、TimerHeap 和 Safepoint 状态由全局锁或原子状态机保护。

`GlobalSchedulerState` 不使用一把总锁。`global_runq`、`wait_queues`、
`timers`、Carrier 池和注入唤醒分别使用自己的同步域，且不能在 GuestTask
执行期间持有。任何跨域操作都必须遵循第 8 节的锁顺序。

常驻 M 数默认等于 P 数；M 在阻塞 native 时释放 P，空闲 M 或受控新建的
备用 M 接管该 P。托管 `wait/sleep/park` 通过 fiber 换出实现，不占用额外
OS 线程。

### 5.3 本地 RunQueue 与全局 RunQueue

当前 [`ReadyPopLocked()`](../app/src/main/cpp/coroutine/scheduler.cc)
会遍历全部优先级队列和任务，再遍历一次删除目标任务，复杂度为 O(M)。
多 P 下不能继续采用“所有 P 对同一容器全表扫描”的结构。

目标采用两级 RunQueue：

```text
Processor P0: [G1][G5][G9]  <- owner push/pop 尾部
                                  |
                                  +--- 其他 P 从头批量 steal

Processor P1: [G2][G7]       <- owner push/pop 尾部

Global RunQueue: [G3][G8]     <- 外部 spawn/wake 和公平调度注入
```

本地队列使用：

- 每个优先级一个固定容量环形队列，默认容量 256，可全局配置；
- owner 从尾部 push/pop；
- thief 从头部一次窃取约一半任务；
- 本地队列满时溢出到全局 RunQueue；
- `runnext` 使用独立单槽，不占普通环形队列容量。

本地队列同时包含 Go 风格 `runnext` 快速路径：

- 当前 G 执行完后立即优先运行最近创建的一个 G；
- `runnext` 不进入普通本地队列；
- steal 时通常不窃取 `runnext`，降低短任务迁移成本。
- `runnext` 不能绕过更高优先级 Ready 任务；高优先级任务可以忽略或替换
  当前 `runnext`，被替换任务回到对应优先级本地队列。

仍保留 VM 的 P0-P3 优先级扩展，公平规则为：

- 每个 P 使用四个优先级本地队列；
- 正常调度选择本地最高非空优先级；
- aging 通过队首提升完成；
- 每执行若干次高优先级任务，至少检查一次全局队列或低优先级队首；
- 不允许高优先级队列无限饿死其他 P 或全局注入任务。
- 每 `kGlobalRunQueueCheckInterval = 61` 次调度强制优先检查一次全局
  RunQueue，防止本地任务持续非空导致全局注入任务长期得不到执行。

### 5.4 任务状态

`GuestTask` 需要明确记录位置和归属：

```cpp
enum class TaskLocation {
  kReady,
  kRunning,
  kWaiting,
  kSuspended,
  kCompleted,
};

struct GuestTask {
  VmAtomic<Carrier*> running_on{nullptr};
  Carrier* native_affinity = nullptr;
  Processor* queued_on = nullptr;
  TaskLocation location = TaskLocation::kReady;
  ExecutionContext execution;
};
```

任务位置采用单所有权规则：

- Ready：只存在于一个 P 的本地队列，或全局 RunQueue；
- Running：只在一个 P/M 上执行；
- Waiting：只存在于一个 WaitQueue 和可选 TimerHeap；
- Suspended：只存在于 Safepoint 集合；
- Completed：已经换出，允许回收 fiber。

`native_affinity` 在普通托管执行中为空。只有 Java→native→Java callback
尚未退出 native frame 时指向原 M，用于阻止跨 M 恢复。

从 Ready 转为 Running 时，必须原子地取得任务所有权。任何其他 P 在 steal
前都必须确认任务仍属于对端队列；抢到后要立即建立新的单所有权，防止：

- 任务同时在 ReadyQueue 和 WaitQueue；
- 任务已经完成但 fiber 仍被另一个 Carrier 恢复；
- 任务被两个 Carrier 同时选中；
- 外部线程 wake 后，任务又因旧谓词被重新停放。

### 5.5 每个 P 的 Schedule Loop

每个绑定 P 的 Carrier 都执行自己的调度路径：

```cpp
void ScheduleLoop(Carrier* m, Processor* p) {
  InstallCarrierTls(m, p);

  for (;;) {
    if (EnterSafepointIfRequested(m)) {
      LeaveSafepoint(m);
    }
    if (Stopping()) return;

    CheckDueTimersAndPromoteWaiters();

    GuestTask* g = m->affinity_runq.PopReady();
    const bool fairness_turn =
        (++p->schedule_tick % kGlobalRunQueueCheckInterval) == 0;
    if (g == nullptr && fairness_turn) {
      g = PopGlobalRunQueue();
    }
    if (g == nullptr) {
      g = PopRunNextSubjectToPriority(p);
    }
    if (g == nullptr) {
      g = p->local_runq.PopHighestPriority();
    }
    if (g == nullptr) {
      g = PopGlobalRunQueue();
    }
    if (g == nullptr) {
      g = StealFromOtherProcessor(p);
    }
    if (g == nullptr) {
      ParkProcessorUntilEventOrTimer(p);
      if (Stopping()) return;
      continue;
    }

    BindTaskToProcessor(p, m, g);
    const SwitchReason reason = SwapIntoTask(m, g);
    UnbindTaskFromProcessor(p, m, g);
    HandleSwitchReason(m, p, g, reason);
  }
}
```

这个循环只处理单个 P 的状态和当前 G。P 之间不共享本地 RunQueue 的
owner 端，只通过明确定义的 steal 协议交接任务。

Go 中每个 M 也会反复进入类似的 `schedule/findRunnable/execute` 路径；
并不是所有调度都由一个中央线程完成。

### 5.6 Carrier 与 Processor 的绑定

Carrier 是执行资源，Processor 是调度资源。正常运行时，每个活跃 Carrier
绑定一个 P：

```text
M0 <-> P0
M1 <-> P1
M2 <-> P2
```

绑定不是永久关系。native 阻塞时执行 handoff：

1. M0 标记当前 GuestTask 进入 native；
2. M0 保存可恢复状态，设置 `NativeState::kBlocking` 并记录 native pin；
3. M0 清空 `Processor::current_task`，从 P0 解绑，把 P0 放入空闲 P 列表；
4. 空闲 M2 取得 P0，继续运行 P0 本地 RunQueue；
5. M0 阻塞结束后进入空闲 M 池等待新的 P；
6. 如果有空闲 P，立即绑定；否则等待其他 M 释放 P。

如果没有空闲 M，且 native 阻塞数没有达到上限，可以创建备用 M。M 总数量
必须设上限，不能因为大量 native 阻塞无限创建 OS 线程。

每次绑定或解绑必须：

- 更新 `Carrier::processor` 和 `Processor::bound_carrier`；
- 正常任务执行时同时设置 `Carrier::current_task` 和
  `Processor::current_task`；
- 安装当前 Carrier 的 `scheduler_context`；
- 安装当前 Processor ID 和当前 GuestTask TLS；
- 清理旧 P 的 owner/current 状态；
- 保证新 M 恢复 fiber 前，旧 M 已完全停止访问该任务。

托管 `wait/sleep/park` 不需要 handoff：GuestTask 直接换出，M 保留 P 并继续
运行其他 GuestTask。只有真正阻塞 OS 线程的 native/syscall 才释放 P。

### 5.7 Work Stealing

当 P 本地队列、全局队列和 timer 都没有可运行任务时，P 尝试从其他 P
窃取。

窃取算法：

```cpp
GuestTask* StealFromOtherProcessor(Processor* thief) {
  const size_t begin = StartOffset(thief->steal_epoch++);
  for (size_t i = 0; i < processor_count - 1; ++i) {
    Processor* victim = processors[(begin + i) % processor_count];
    if (victim == thief) continue;

    const size_t victim_size = victim->local_runq.ApproxSize();
    if (victim_size < kMinStealBatch) continue;

    const size_t n = ChooseStealCount(victim_size);
    auto stolen = victim->local_runq.TryStealFromHead(n);
    if (!stolen.empty()) {
      thief->local_runq.PushStolenBatch(std::move(stolen));
      // 超出 thief 本地容量的部分按原顺序进入全局 RunQueue。
      return thief->local_runq.PopHighestPriority();
    }
  }
  return nullptr;
}
```

关键要求：

- owner 和 thief 使用同一队列同步协议，通常是原子头尾 + 单生产者边界；
- steal 从队首取，降低与 owner 尾部操作的冲突；
- 一次窃取多个任务，摊销同步成本；
- victim 队列太短时不窃取；
- 通过 `steal_epoch` 轮转起点，避免总从同一个 P 开始；
- `native_affinity != nullptr` 的 callback GuestTask 不参与 steal；
- 被窃取任务迁移后，必须重新安装任务执行上下文。

最终实现使用锁保护的固定容量环形队列与批量偷取协议。队列满时通过全局
RunQueue 承接溢出，不通过扩容本地队列改变 owner/thief 边界。

有多个优先级队列时，steal 也必须保持优先级边界：

- 先尝试 victim 的最高非空优先级；
- 同优先级只从队首批量窃取；
- 不允许为了取得任务而搬空 victim 队列；
- 被 steal 的任务进入 thief 对应优先级队列；
- 全局队列持续有任务时，也不能无限绕过本地高优先级任务。

### 5.8 调度所有权规则

允许多个调度循环，但每个调度循环只能处理自己拥有的状态：

| 资源 | owner | 其他 P 的访问方式 |
| --- | --- | --- |
| P 本地 RunQueue | owner P | 只能 steal |
| `Processor::current` | 该 P/M | 不可直接修改 |
| `GuestTask` Running 状态 | 当前 M/P | 不可抢占 |
| 全局 RunQueue | 全局锁/MPSC | push/pop 必须同步 |
| WaitQueue | 全局锁或分片锁 | 仅通过 wake/wait 协议 |
| TimerHeap | timer manager | 仅通过 deadline API |
| Safepoint 状态 | 全局 stop barrier | 原子状态 + condition variable |

明确禁止：

- P 直接扫描其他 P 的完整本地队列；
- 多个 P 同时把同一个任务放入 Ready；
- 一个 P 在另一个 P 仍运行时恢复同一个 fiber；
- 多个 Timer 检查者重复消费同一条 timer；
- 多个 P 各自维护独立的 Safepoint 判定。

### 5.9 与 Go Runtime 的差异

本方案参考 GMP 的职责划分和 work stealing，但不直接照搬 Go 的全部实现：

| 项目 | Go Runtime | 本 VM 最终方案 |
| --- | --- | --- |
| G 栈 | 可增长的 goroutine 栈 | 固定容量且不可搬迁的 fiber 栈 |
| 抢占 | 支持异步抢占 | 解释器回边和显式安全点协作让出 |
| M/P handoff | 阻塞时通常可释放 P | 阻塞 native 时释放 P，由空闲或备用 M 接管 |
| GC | 并发标记、写屏障、mark assist | 非移动 mark-sweep，STW |
| 系统监控 | `sysmon` 负责抢占、网络轮询等 | timer manager、宿主 bridge 和独立 stop 协调 |
| 优先级 | 主要使用 runnext/公平调度 | 保留 VM P0-P3，增加 aging |
| RunQueue | 高度优化的本地/全局队列 | 固定容量本地环形队列 + 全局队列 + 批量 work stealing |

这些差异必须保留在实现中，不能用 Go 的概念掩盖当前 VM 的协作式调度和
STW GC 边界。

### 5.10 Fiber 栈策略

当前 VM 是 stackful fiber，每个 `GuestTask` 在创建时分配一块固定容量的
栈，生命周期内不扩栈、不搬迁：

- [`FiberContext::Init()`](../app/src/main/cpp/coroutine/guest_task.cc)
  通过一次 `mmap` 分配 `stack_bytes` 可用栈和一页 guard page；
- 主 GuestTask 和 Java `Thread.start()` 使用
  [`kGuestStackBytes = 4 MiB`](../app/src/main/cpp/coroutine/scheduler_ops.h)；
- 通用 `Scheduler::Spawn()` 未显式指定时默认使用 256 KiB；
- 栈低地址有一页 `PROT_NONE` guard page；
- 超出容量时由解释器预检抛 `StackOverflowError`，不能自动继续增长。

“固定容量”不等于启动时提交 4 MiB 物理内存。匿名 `mmap` 页通常按访问
触发分配，固定的是虚拟地址范围和最大可用容量。

固定栈不阻碍 M:N 调度：

- fiber 上下文只保存栈指针和 callee-saved 寄存器；
- 栈映射独立于执行它的 Carrier；
- GuestTask 被另一个 P/M 恢复时栈地址无需变化；
- GC 仍可枚举整块可用栈和寄存器保存区。

### 5.10.1 为什么不直接采用 Go 栈复制

Go 在 goroutine 栈接近上限时可以分配更大的新栈，复制内容并改写旧栈上的
指针。该方法要求 runtime 精确知道：

- 栈上每个指针的位置和类型；
- 哪些值是 managed reference；
- 哪些 C++ 中间帧和 JNI 引用可以安全重定位；
- 所有指向旧栈对象的引用。

当前 VM 的解释器会在 fiber 栈上形成 C++ 调用帧，并使用保守栈扫描、raw
pointer、JNI local handle 和 guest native ABI。直接复制并释放旧栈会让
C++ 栈指针和 native/JNI 引用悬空，因此不能照搬 Go 的实现。

从 Java 语义看，固定上限也更接近 Android ART：Java Thread 栈达到上限时
应抛出 `StackOverflowError`，而不是像 goroutine 一样自动扩容。

本方案采用固定容量并按任务类型配置栈；普通 VM 解释任务使用 4 MiB。
Go 式动态增长或栈复制不属于本方案，因为它需要精确栈图、栈引用重写和
JNI/native frame 重定位，不能与 GMP 调度改造混在一起。

## 6. M:N 任务调度与迁移

### 6.1 目标：可迁移的 M:N

Go 风格的 G 不永久绑定 M 或 P。GuestTask 的目标生命周期是：

```text
创建
  -> 进入创建者 P 的 runnext/本地队列或全局队列
  -> 被某个 P 选中
  -> 在 M 上运行
  -> yield/wait/sleep 后换出
  -> 重新进入原 P、全局队列或被其他 P steal
  -> 在任意 M/P 恢复
  -> 完成并回收 fiber
```

因此不应把 `GuestTask::owner` 设计成永久 Carrier。只记录：

- 当前是否 Running；
- 当前哪个 P/M 正在执行；
- 当前位于哪个本地或全局队列；
- 是否位于 WaitQueue/TimerHeap；
- 是否已 Safepoint 换出。

### 6.2 迁移协议

任务从 P0/M0 迁移到 P1/M1：

1. M0 保存 fiber 上下文并停止访问 GuestTask；
2. P0 根据 switch reason 决定任务进入本地队列、全局队列或 WaitQueue；
3. 若进入 P0 本地队列，P1 只能通过 steal 取得；
4. P1 steal 成功后获得唯一所有权；
5. M1 安装 `tls_current_task`、JNIEnv、栈边界和 ExecutionContext；
6. M1 恢复 fiber。

异常、帧、JNI、ThreadLocal、栈边界、Safepoint 和 monitor owner 等状态必须
跟随 GuestTask；完整清单与安装规则见第 7 节，不能只存在于 M/P 线程局部。

## 7. 必须拆分的任务私有状态

多 Carrier 下，以下状态不能继续只放在全局 `VMState` 或
`thread_local` 中。

### 7.1 执行上下文

新增或整理 `ExecutionContext`，至少包含：

- 当前方法；
- `pending_exception`；
- `frame_stack`；
- 最近异常回溯；
- JNI local reference frame；
- JNI attached 状态；
- 当前 scheduler task；
- 栈边界；
- 正在执行的 Safepoint 状态；
- 当前 `VMState*`。

每个 `GuestTask` 拥有自己的 `ExecutionContext`。Carrier 切换任务时，
同时安装对应的执行上下文。

### 7.2 异常与帧

当前 `VMState::pending_exception` 和 `VMState::frame_stack` 是共享字段。
多任务并行后必须改为：

```text
GuestTask -> ExecutionContext -> pending_exception / frame_stack
```

GC 进行根扫描时，从所有存活任务聚合帧；解释器执行时只访问当前任务的帧。
不能一边由 Carrier A push frame，一边由 Carrier B 对同一 vector 做
`push_back/resize`。

### 7.3 JNI 与 native 身份

以下映射应迁移到 VM 级共享注册表，而不是线程局部表：

- `task -> GuestThreadCtx`
- `Thread object -> GuestThreadCtx`
- `VObject* -> MonitorRec`
- default uncaught exception handler
- main thread context
- tid 计数器和线程终止状态
- Java `ThreadLocal`、`InheritableThreadLocal` 和 ContextClassLoader
- Scheduler stack provider
- external GC root visitor 注册表
- JNI local/global/weak handle 的 task/M 归属

读取高频路径可以使用线程局部缓存，但缓存失效和跨 Carrier 更新必须能
回到共享注册表。

Java thread-local 数据必须归属于 GuestThread/GuestTask，不能直接使用承载
它的宿主 `thread_local` 存储。Carrier TLS 只保存当前 M/P、SchedulerContext
和快速缓存；GuestTask 换成 M 后必须安装该任务自己的 Java ThreadLocal。
`InheritableThreadLocal` 和 ContextClassLoader 在 Thread 构造时继承并形成
快照，不能在 start 时重新读取父线程当前值；`remove()` 必须清除本任务条目，
线程终止也必须释放整张表和 JNI local frame。
`ThreadLocal.initialValue()` 只在首次访问时调用；
`InheritableThreadLocal.childValue()` 在创建线程时调用。异常或 suppress
访问语义不能被调度器吞掉。

每个 GuestThread 拥有独立 ThreadLocalMap；ThreadLocal key 的弱引用清理、
value 的 GC root 和 stale entry 清理必须按 Java 实现语义处理，不能把 value
错误共享到同一个 M 上的其他 GuestTask。

Host-side C++ `thread_local` 属于 M，不自动随 GuestTask 迁移。任何会被
Guest 观察到的 per-thread 状态都必须保存在 GuestThread/ExecutionContext；
宿主 native library 若依赖自己的 `thread_local`，只能在 native frame
存续期间使用，或通过 M affinity 保持到该调用完整返回。

当前 `SetGlobalStackProvider()`、`g_external_root_visitors` 和部分 thread
context 映射仍带 `thread_local` 语义。每个 M 可以缓存所在 P 的上下文，
但 GC owner 必须能从 VM 级注册表枚举全部 M/P/Task 的栈和根，不能只看到
自己线程安装的那一份。

Guest native pthread 或 JNI Attach 线程进入 Java 时必须经过托管入口：

1. 如果调用来自已有托管 Java Thread，则复用当前 GuestTask、
   `Thread.currentThread()`、JNIEnv 和 ExecutionContext，不能创建新的逻辑线程；
2. 该 M 从 native 回到 Java 前申请临时 P lease，取得所有权后递归执行 Java frame；
3. 如果调用来自无托管父线程的 native pthread，则 Attach 时创建新的 attached
   GuestTask，并建立对应的 Java Thread 身份；
4. 两种路径都必须按 GMP 所有权协议进入 ScheduleLoop，不能直接在任意 OS
   线程执行 DEX；
5. native 调用方阻塞期间登记 JNI roots；
6. 调用返回后释放临时 P lease，或在 attached GuestTask 结束时 Detach。

`AttachCurrentThread` 与 `AttachCurrentThreadAsDaemon` 的非 daemon/daemon
语义必须保留；Detach 要清理 JNI local frame、ThreadLocal 和 monitor owner。
Attached 非 daemon 线程会参与 VM 退出判断，daemon attached 线程不会。

JNI 线程/根规则：

- pending exception 属于 ExecutionContext，不能跨 GuestTask 串线；
- `PushLocalFrame/PopLocalFrame` 的每一层 local ref 都是 GC root；
- global/weak global ref 由 VM handle table 管理，删除后 generation 立即失效；
- `Get*ArrayElements/GetStringCritical` 的临界区必须登记保活范围，Release 前
  不得 sweep 对应 backing storage；
- JNI critical 区和 callback 都不能在持有 VM 内部锁时进入 Safepoint；
- `GetEnv/AttachCurrentThread` 的结果必须对应当前 GuestTask 的 JNIEnv，而不是
  当前 M 上最近执行过的任务。

## 8. 共享 VM 状态并发协议

### 8.1 Heap

当前 Heap 的 `regions_`、`allocations_`、`free_lists_`、`pinned_` 和
`used_` 没有并发保护。最终方案：

- Heap 元数据统一由一个 `VmSharedMutex` 保护；
- 分配、释放、Pin/Unpin 和 Sweep 获取唯一锁；
- GC 的 Mark/Sweep 使用全局独占锁；
- `IsHeapStart`、`ClassifyPtr`、`ObjectIdentity` 等查询使用共享锁；
- `Sweep` 必须在所有 Carrier 到达 Safepoint 后调用；
- 不允许 GC 期间继续分配或修改 `allocations_`。

```text
Alloc / Free / Sweep          -> unique lock
IsHeapStart / ClassifyPtr     -> shared lock
```

对象内容仍是非移动 arena，GC 不需要更新 managed reference 地址。

GC 路径必须使用显式的 locked/internal 接口：

- GC owner 获取 Heap 独占锁后，调用 `IsHeapStartLocked()`、
  `ForEachAllocatedLocked()`、`Mark/SweepLocked()` 等内部函数；
- 持锁期间不能再次调用会自行获取 shared/unique lock 的公共接口；
- 根扫描和跨线程查询优先在进入 Heap 独占区前拷贝必要元数据；
- 必须提供 DEBUG 断言识别“GC 持锁后再次进入公共 Heap API”的自锁。

分配失败时不能在持有 Heap 写锁的状态下进入 GC：

1. 分配路径发现空间不足后释放 Heap 锁；
2. 当前 GuestTask 请求新的 GC epoch 并让出到 P 的 ScheduleLoop；
3. 所有 P 进入 Safepoint 后，GC owner 获取 Heap 独占锁；
4. GC 完成后任务重新获得执行权并重试分配；
5. 重试次数和 `in_alloc_retry` 状态属于 `ExecutionContext`，不能是
   Heap 或 OS 线程上的全局 bool。

分配重试最多执行 `kMaxGcAttempts=5` 轮；如果一轮 GC 没有降低 Heap 使用量，
提前停止重试并返回 OOM，避免多任务同时空转触发 GC。

### 8.2 Java 内存模型

Heap 加锁只能保证堆元数据安全，不能自动提供完整 Java Memory Model。
多 Carrier 后还需要审计：

- `volatile` 字段访问；
- `VarHandle`；
- `AtomicInteger` 等原子类；
- `Unsafe.get/put` 的 volatile/acquire/release 变体；
- `Unsafe` 的 load/store/full fence；
- `synchronized` 的 happens-before；
- monitor 解锁与下一次 monitor 加锁之间的可见性；
- `final` 字段在构造完成时的 freeze 语义；
- Thread start/join、interrupt 和 class initialization 的 happens-before；
- 对象构造完成与发布之间的可见性；
- JNI critical array/string 的并发范围。

最终方案必须实现上述并发原语所需的内存序和 happens-before，不能只靠
C++ 普通 load/store 模拟。未实现的语义必须显式报错，不能静默退化为
单线程行为。

普通 Java 字段允许 data race，因此解释器不能继续用 C++ 非原子 load/store
承载所有字段访问。至少 volatile、原子变量、monitor 访问和 JIT 重排点
必须使用明确的 acquire/release/seq_cst 映射；否则 C++ 层先出现未定义行为，
Java Memory Model 无法成立。

最终实现规则：

- 普通字段使用 relaxed access 避免 C++ data race，但不额外制造 Java
  happens-before；
- volatile 使用 acquire/release，并保证 long/double 读写原子性；
- 非 volatile long/double 允许的撕裂边界必须与目标 ABI/JLS 一致，不能被
  宿主 32/64 位优化意外扩大或缩小；
- reference/int 等 Java 规范要求原子的字段/数组元素不得发生 word tearing；
- monitor enter/exit、Thread start/join 提供相应同步边；
- interrupt 的写入与目标线程观察到中断之间建立 happens-before；
- VarHandle 的 plain/opaque/acquire/release/volatile 模式分别映射，不能统一
  当成 volatile；
- JIT 必须在上述访问边界生成匹配 barrier，不能因寄存器优化删除内存序；
- CAS/atomic 指令需要同时维护 Java 原子语义和 Guest A64 exclusive 语义。

`final` 字段仅在构造器正常完成且对象未被非法提前发布时建立 freeze；
构造器抛出、`this` escape 和构造中的错误发布不能伪造完整 final 可见性保证。

### 8.3 Monitors

`MonitorRec` 和 owner/waiter 列表不能继续由每个 OS 线程独立维护：

- 统一放入 VM-owned monitor table；
- 使用与对象身份关联的锁；
- 等待队列的状态变更与 scheduler wake 使用明确锁顺序；
- `Object.wait` 释放 monitor 与登记 waiter 必须是一个原子语义窗口；
- `notify` 选择 waiter、更新通知状态和 wake 必须保持一致。

Monitor 语义必须覆盖：

- `monitorenter/monitorexit` 和 `synchronized` 方法；
- static synchronized 方法锁定对应 Class mirror 对象；
- `monitorenter` null 抛 NPE，未持有 monitor 的 `monitorexit` 抛
  `IllegalMonitorStateException`；
- 可重入计数，`wait` 释放全部重入层数并在返回前全部重新获取；
- 正常返回、异常展开和 native 返回路径都必须释放 monitor；
- `wait/notify` 在非 owner 上抛 `IllegalMonitorStateException`；
- 定时 `wait`、spurious wakeup 和 interrupt 后重新获取 monitor 的顺序；
- JNI `MonitorEnter/MonitorExit` 与字节码 monitor 使用同一张 owner 表；
- monitor owner 是 GuestThread/GuestTask，跨 P/M 迁移后身份不变。

锁顺序：

```text
ClassLinker metadata lock
  -> Heap lock
    -> Monitor lock
      -> Timer/Global RunQueue/WaitQueue lock
        -> Carrier pool lock
          -> Local RunQueue lock（leaf）
```

任何反向获取锁的路径都需要重新设计，避免 GC、monitor 和 scheduler
之间循环等待。

Local RunQueue 锁必须作为叶子锁使用：持有它时不能获取 ClassLinker、
Heap、monitor、JNI handle 或全局 RunQueue 锁；否则 work stealing 很容易
形成反向锁序。遇到确实需要反向访问的路径，应改为先释放当前锁、复制所需
数据，再重新获取目标锁。

### 8.4 Class initialization

`ClassLinker` 的类状态、`clinit_owners_` 和 `clinit_waiters_` 需要统一
并发协议。至少保证：

- 同一类只有一个线程执行 `<clinit>`；
- 同任务递归进入不受影响；
- 其他任务等待时通过 Scheduler wait/wake 挂起；
- 初始化失败的 erroneous 状态对其他 Carrier 可见；
- `<clinit>` 成功完成与等待者继续之间的 release/acquire happens-before；
- GC 扫描类对象时不会和类链接/字段初始化并发修改结构。

异常语义按 JLS 保留：首次 `<clinit>` 失败向触发线程映射
`ExceptionInInitializerError`，类进入 erroneous 状态；后续主动初始化抛
`NoClassDefFoundError`，且不再重新执行 `<clinit>`。循环类初始化允许按 Java
语义等待或死锁，不能由运行时擅自打破并返回假成功。

初始化触发规则也必须保持：

- 初始化类前先初始化其 superclass；
- 初始化 interface 不自动初始化 superinterface；
- `Class.forName(name, false, loader)` 只加载/链接，不触发初始化；
- 静态编译期常量访问不触发类初始化；
- 同一 Class loader 下的类身份和初始化状态不能因 P 迁移而分裂。

不能只依赖当前 `ClassMutex()` 的局部覆盖，应逐项审计 Find/Define/Link/
Initialize、静态字段写入和类元数据扩容。

### 8.5 Safepoint 锁纪律

Carrier 不得在持有 VM 内部 mutex 时进入 Scheduler wait、Timer wait、GC
Safepoint 或 Native handoff。否则任务已经停在 fiber 上，锁却无法释放，GC
owner 或其他 P 会永久等待。

规则：

- `ClassLinker` metadata mutex 只用于短临界区，不能跨 `InvokeMethod(<clinit>)`；
- Java monitor owner 是受控元数据，不能直接用 C++ mutex 持有跨 Java 执行；
- Heap 锁在请求 GC 前释放；
- JNI handle table 锁不能跨 Java callback 或 native call；
- 获取内部锁后如果需要等待，必须先保存状态、释放锁、yield，恢复后重新验证；
- DEBUG 构建在进入 Safepoint 时断言 `internal_lock_depth == 0`；
- GC 根扫描需要读取 VM-owned 元数据时，使用 brief lock 或 STW 下的 locked
  internal accessor，不能依赖正在 parked 的任务主动解锁。

## 9. Safepoint 与 STW GC

### 9.1 目标

所有 Carrier 必须在 GC 进入 Mark/Sweep 前停止托管执行。等待队列中的任务
已经处于换出状态，可以直接扫描。运行态任务必须在安全边界响应。
允许多个 P 的调度循环，但 STW 必须使用同一个全局屏障：

- 同一时刻只能有一个 GC epoch；
- 每个 P/M 都必须进入同一 epoch 的 Safepoint；
- 同一时刻只能有一个被选中的执行者运行 Mark/Sweep；
- 其他 P/M 在屏障处等待，不能继续调度 GuestTask。

### 9.2 Safepoint 状态

```cpp
enum class SafepointState {
  kRunning,
  kRequested,
  kParked,
  kResumeRequested,
};
```

全局维护：

- `VmAtomic<bool> gc_requested`;
- `VmAtomic<GcEpoch> gc_epoch`;
- `VmAtomic<GcEpoch> resume_epoch`;
- `VmAtomic<uint32_t> parked_processors`;
- 每个 Processor 的 `at_safepoint` 和 `seen_epoch`；
- 一个 condition variable；
- `VmAtomic<Carrier*> gc_owner`；
- 当前 GC 阶段。

任意 P/M 都可以请求 GC，但“执行 GC”必须通过 CAS 取得 `gc_owner` 身份。
其他 P 只参与屏障和等待，不能重复 Mark/Sweep。

GC 请求采用 epoch 合并：

- 已有 GC 处于 active 时，新请求只记录 pending，不启动第二个 GC；
- GC owner 完成当前 epoch 后，再检查是否需要下一次 GC；
- `gc_owner` 在屏障完成后选出，epoch 完成时清空；
- 旧 epoch 的 Safepoint 到达事件不能增加新 epoch 的计数；
- GC 过程中的分配失败不能递归触发 GC。

每个 P 只有在 `seen_epoch != gc_epoch` 时才登记一次：

```text
seen_epoch = gc_epoch
at_safepoint = true
parked_processors.fetch_add(1)
```

这样多个 schedule loop 反复检查同一个 epoch 时，不会重复增加屏障计数。

### 9.3 响应点

安全边界至少包括：

- DEX loop backedge；
- invoke 前后；
- 从 native 返回托管代码前；
- wait/wake 换出点；
- 分配前的慢路径；
- JIT block 入口；
- 新建或结束任务前后。

当前解释器只在部分回边调用 `GuestYieldPoint()`。多 Carrier 应增加统一的
`PollSafepointAndYield()`，同时处理公平让出和 GC 停顿。

### 9.4 GC 流程

```text
1. 某个 Carrier 分配失败，递增 gc_epoch 并设置 gc_requested。
2. 所有 P 在 schedule loop 或解释器安全点观察到新 epoch。
3. 每个 P 换出当前 GuestTask，用 compare_exchange 登记 seen_epoch，并只增加一次
   parked_processors。
4. 先到达的 P 等待 parked_processors 达到 processor_count。
5. 第一个成功 CAS gc_owner 的 Carrier 执行根扫描、Mark 和 Sweep。
6. 其他 Carrier 在 condition variable 上等待 GC 完成。
7. GC owner 推进 resume epoch 并唤醒全部 Carrier。
8. 各 P 重新取得可运行 G，进入本地/全局 RunQueue。
9. 发起分配的任务恢复后重试分配。
```

除全部 P parked 外，GC 还必须等待 unsafe native 区域结束或到达可发布 JNI
roots 的安全点。`blocking_native_count` 只作快速状态观测，真正进入
Mark/Sweep 的依据是 native 安全状态屏障。

GC owner 必须已经换出当前 GuestTask，不能在自己的 active fiber frame 中
执行 Sweep。GC 期间不能有任何 P 运行 GuestTask，也不能有 JNI 路径修改
Heap。

### 9.5 根扫描

GC 需要枚举：

- 所有 Carrier 的 scheduler context；
- 所有存活 GuestTask 的 fiber 栈；
- 每个 fiber 的寄存器保存区；
- 每个任务的解释器帧；
- JNI local/global/weak 引用；
- native 线程栈和 native handle；
- monitor side table；
- class static roots；
- framework/external root visitors。

当前 `VisitRootRanges()` 只能扫描一个 Scheduler 和一个调度器换出点。
多 Carrier 后应为每个 Carrier 保存 `scheduler_context`，并在所有 Carrier
已 parked 后再执行根枚举。

### 9.6 Native pin

Native 执行不能任意暂停在中间。最终规则：

- `kPinnedFast` native 保留 P，但必须有明确的最大执行边界；
- `kBlocking` native 前把 P handoff 给空闲或备用 M；
- `kNativeCallback` 复用当前 GuestTask，临时取得 P lease 后执行托管 Java；
- native 返回的 M 从空闲 P 池重新取得 P；
- GC 等待 pinned Carrier 回到托管安全点；
- 长阻塞 native 必须有可取消或超时边界；
- 从 native 返回前先处理待完成的 Safepoint；
- native 持有的 Java 引用通过 JNI handle 显式登记为 GC 根。

Native 分类由 syscall/host bridge 白名单决定，不由调用方自行声明：
`kPinnedFast` 仅用于已知有界且不阻塞、可重新进入 VM 的调用；未知 native
默认按 `kBlocking` 处理并释放 P。

如果 native 代码可以并发进入 VM 并修改 Heap，则必须接入同一 STW 协议。
不能一边由 GC sweep，一边由 JNI 写入 `allocations_`。

Java→native→Java 回调保留原 GuestTask 和 Java Thread 身份，只临时申请 P
lease；native pthread→Java 才创建 attached GuestTask。原有 native frame
保留在 Guest native 线程栈上，不能借被 handoff 的 P 在不持有所有权时执行
DEX。GC 可扫描 native 线程栈和 JNI handle，但必须等待正在修改 VM Heap 的
native 到达安全状态。

托管 Java callback 如果进入 `wait/sleep/park`，允许整个 GuestTask 换出并
归还临时 P lease，但该任务在 native frame 完全返回前带有 M 亲和处理限制，
只能在保留相同 host-native TLS 的原 M 恢复。不能在 callback 中途把一个
依赖宿主 native TLS 的栈迁到另一 M。

Callback GuestTask 换出后清空 `Carrier::current_task`，但保留
`native_affinity`；原 M/P 可以继续运行其他 GuestTask。唤醒时只把该任务
投递给它的 affinity M，不能进入其他 P 的普通 steal 集合。

### 9.7 Java 引用与终结语义

多 Carrier 不改变 Java 可达性规则，GC 必须统一处理：

- Strong、Soft、Weak、Phantom Reference；
- `ReferenceQueue` 入队时机和 `clear()`；
- ReferenceQueue 本身线程安全，enqueue 与 poll/remove 可并发；
- PhantomReference.get() 恒为 null，phantom 在 enqueue 前已清除 referent；
- 同一对象只能入队一次；
- JNI weak global handle 的清除与 `IsSameObject(null)`；
- `Reference.reachabilityFence()` 对存活期的延长；
- `Cleaner`/finalizer 的注册、执行和异常吞掉语义；
- finalizable 对象至少经过一次额外可达性阶段，不能在同一轮 sweep 中直接回收。

软引用回收策略可以受 Heap 压力影响，但 weak/phantom 的清除和 enqueue
顺序必须可由测试确定。STW GC 简化了对象引用被并发修改的问题，但不能
省略 ReferenceProcessor。

finalizer 对同一对象最多执行一次，执行时间不保证；若 finalizer 让对象重新
可达，本轮不得回收，需等对象再次不可达。`ReferenceQueue` 和 finalizer 的
回调是 GuestTask，不得在 GC owner 的 Mark/Sweep 栈里直接运行用户 Java 代码。

## 10. Thread/Object 语义调整

### 10.1 Thread.start

`Thread.start` 从任意 Carrier 调用时，都必须安全地：

1. 修改 Java Thread 状态；
2. 创建 `GuestTask` 和 fiber 栈；
3. 在 Go 风格实现中，优先放入当前 P 的 `runnext` 或本地 RunQueue；
4. 如果当前执行上下文没有 P，或跨线程创建，则放入全局 RunQueue；
5. 如存在空闲 P/M，进行定向或广播唤醒。

创建任务和更新 `started` 状态需要防止重复启动。任务入本地队列、全局队列
和直接执行之间必须只有一条路径生效，不能因为 wake 和 scheduler 同时
扫描而重复入队。

`Thread.start()` 与 `run()` 之间必须建立 Java happens-before：启动前的对象
写入在目标 GuestTask 开始执行时可见。入队/唤醒使用 release，BindTask 后
使用 acquire；不能用普通 int flag 模拟线程启动同步。

直接调用 `Thread.run()` 不创建线程，必须在调用方当前 Java Thread 上同步执行；
只有 `start()` 才创建 GuestTask。fiber 栈分配失败映射为 `OutOfMemoryError`，
不能留下处于已启动状态的半初始化 Thread。

### 10.2 Thread.join

`join` 需要：

- 在目标线程完成前把当前任务放入 Join WaitQueue；
- 完成后在同一状态锁下 wake 所有 joiner；
- 支持 timeout 和 interrupt；`join(0)` 表示无限等待；
- 保证目标已经完成后不会再被重新等待。

目标线程完成状态发布与 `join()` 返回之间同样建立 happens-before。

### 10.3 Object.wait/notify

必须保留 Java 语义：

- wait 前释放 monitor 和重入计数；
- wait 返回前重新获取 monitor；
- 被中断时先重新获取 monitor，再抛 `InterruptedException` 并清除中断标志；
- `wait(0)` 无限等待，负数 timeout 抛 `IllegalArgumentException`；
- notify 只选择一个 waiter；
- notifyAll 唤醒全部 waiter；
- notify/notifyAll 不释放调用线程持有的 monitor；
- 谓词复查和 monitor 获取顺序不能倒置。

### 10.4 Thread.sleep 和 Timer

TimerHeap 是 VM 级共享状态，使用单一互斥锁保护、以单调时钟 deadline 排序。
任何 P 都可以注册 timer，但消费由“队首到期 + task epoch”统一判定，
不能重复消费同一项。空闲 P 等待 condition variable 到最早 deadline。

timer 到期后：

- 可以通过全局 RunQueue 唤醒任务；
- 也可以定向推入某个 P 的注入槽；
- `native_affinity != nullptr` 的任务只能定向送回 affinity M，不能进入全局
  RunQueue 或被其他 P steal；
- 必须使用 task epoch/generation 防止陈旧 timer 唤醒；
- 不允许原 Carrier 独占检查自己的 deadline。

所有 P 在以下位置检查到期 timer：

- idle 时等待“下一个事件或最早 deadline”；
- DEX loop backedge 的 `PollSafepointAndYield()`；
- invoke 前后的安全边界；
- 从 native 返回托管代码前。

到期 timer 必须在有限步内把 waiter 放入 RunQueue，不能依赖某个特定的原 P
再次被唤醒。

`sleep` 的负 timeout 抛 `IllegalArgumentException`；纳秒参数按 Java API
范围校验，不能用宿主 unsigned duration 静默截断。

### 10.5 Thread.yield

`Thread.yield` 只表示当前任务愿意让出。Carrier 提交 `Yield` 事件后停止
访问任务，当前 P 的调度循环决定是否：

- 分派其他 Ready 任务；
- 把当前任务放回本地队列或全局队列；
- 允许其他 P 在下一轮 steal；
- 如果没有其他任务，再次把当前任务分派给原 Carrier。

P 可以在本地无任务时执行 work stealing，但只能通过队列协议取得任务，
不能扫描或直接改写 victim P 的 owner 状态。

`Thread.sleep(0)` 至少提供一个调度/安全点机会，不能退化成空操作。

### 10.6 Thread.interrupt

- `interrupt()` 原子设置目标 GuestTask 的中断标志；
- 使用 `WakeAny` 让目标从 wait/sleep/join/park 中返回并重新检查谓词；
- sleep、join、Object.wait 和可中断调用抛出 `InterruptedException`；
- 抛出 `InterruptedException` 前清除中断标志；
- `Thread.interrupted()` 读取并清除当前任务标志，
  `isInterrupted()` 只读取不清除；
- `LockSupport.park` 只返回并保留中断标志，不抛异常；
- InterruptibleChannel 被中断时关闭通道、唤醒阻塞操作并设置中断状态；
- Selector 阻塞操作被中断时返回并保留中断状态；
- 等待 monitorenter 或非 interruptible `Lock.lock()` 不因 interrupt 中止；
- 中断 native 阻塞时先请求 syscall 取消，再由 native 返回边界恢复 Java 栈；
- 中断状态属于 GuestTask，不依赖当前 Carrier。

### 10.7 Thread 生命周期与状态

`Thread.State` 必须由 GuestTask、monitor waiter 和 scheduler wait 状态共同投影：

| Java 状态 | VM 状态 |
| --- | --- |
| `NEW` | GuestTask 已构造但未 start |
| `RUNNABLE` | Ready、正在执行、运行 native 或正在等待 OS 事件但 JVM 视为可运行 |
| `BLOCKED` | 等待 `monitorenter` |
| `WAITING` | `Object.wait`、无超时 `join` 或无 permit `park` |
| `TIMED_WAITING` | 定时 wait/join/park/sleep |
| `TERMINATED` | `run()` 已返回或异常退出 |

生命周期规则：

- 重复 start 或 start 已终止线程抛 `IllegalThreadStateException`；
- `isAlive` 从成功 start 到 TERMINATED 前为 true；name 可修改，id/threadId
  在 Thread 生命周期内保持不变；
- daemon 从父线程继承，必须在 start 前设置，start 后修改抛异常；
- main 是非 daemon 线程，VM 退出以非 daemon 集合为准；
- Java priority 1-10 是宿主调度提示，不能映射成独占 P 或改变 monitor 语义；
- uncaught exception 依次交给显式 handler、ThreadGroup/default handler；
- 线程终止必须唤醒全部 joiner，清理 ThreadLocal、JNI local ref 和 monitor owner；
- `Thread.currentThread()`、`holdsLock()`、name/id/group 均绑定 GuestThread 身份；
- `getStackTrace()`/`getAllStackTraces()` 必须按 GuestTask owner 聚合远程任务帧；
  不能因为调用 M 不是目标 M 就返回空数组；
  远程读取必须经过任务帧快照锁或请求目标进入 Safepoint，不能并发遍历正在
  变更的 `frame_stack/regs`；
- `onSpinWait()` 和 `yield()` 只是调度提示，不改变锁或可见性；
- 已废弃的 `stop/suspend/resume` 不得静默 no-op；若不支持，必须显式报错并记录边界。

### 10.8 java.util.concurrent

`java.util.concurrent` 是 Java 并发语义的验收面，不是可选兼容层：

- `LockSupport.park/unpark` 的 permit、打断和虚假唤醒语义；
- Executor.submit 前的 action happens-before 任务开始执行，Future.get 返回
  与任务完成/异常发布建立相应可见性；
- AQS 的 FIFO/非公平队列、独占/共享、条件队列、超时和中断；
- Condition.await 释放全部重入锁、返回前重新获取，允许 spurious wakeup；
  awaitNanos/awaitUntil 返回剩余时间，signal/signalAll 选择 waiter，
  awaitUninterruptibly 保留中断但不抛异常；
- ReentrantLock、ReadWriteLock、Semaphore、CountDownLatch、CyclicBarrier、
  Phaser、BlockingQueue 和 CompletableFuture；
- StampedLock、Exchanger、SynchronousQueue、PriorityBlockingQueue、
  ScheduledThreadPoolExecutor 和 Flow/SubmissionPublisher；
- interruptible/timed 操作必须在等待前后保持同一可见性和中断状态；
- ForkJoinPool、parallel stream、Executor 和 CompletableFuture 的 worker
  必须通过 GuestTask 调度，不能在任意 P 上直接持锁推进；
- ForkJoinPool.managedBlock 必须在阻塞前后正确增减 active worker；
- ThreadPoolExecutor 的 core/max、rejection、shutdown 和 worker 退出语义；
- CompletableFuture 的 completion、dependent action、异常传播和默认 executor；
- CompletableFuture 完成动作 happens-before 依赖它的后续 stage。
- 原子类、VarHandle 和 ThreadLocalRandom 必须使用真实内存序，不能依赖单 P 串行。

### 10.9 ThreadFactory、ThreadGroup 与管理接口

- `ThreadFactory.newThread` 创建 NEW 状态 Java Thread，但只有 start 后才成为
  Runnable GuestTask；
- 自定义 ThreadFactory 必须保留 daemon、priority、name、ThreadGroup 和
  ContextClassLoader 配置；
- ThreadGroup 维护父子关系、activeCount/enumerate 和 uncaughtException 委派；
- `Thread.setPriority` 受 ThreadGroup maxPriority 约束，仍只是调度提示；
- ThreadMXBean/ThreadInfo 的线程枚举、状态、锁信息和 stack dump 使用一致快照；
- CPU time/contention monitoring 允许 best-effort，但不能伪造互斥状态；
- ExecutorService shutdown/awaitTermination 必须唤醒 worker，不能让
  worker 永久停在 park/poll 上。

### 10.10 明确不伪造的 Java 边界

- Java virtual thread、`Thread.ofVirtual` 和 StructuredTaskScope 不属于当前
  Android API 目标；若运行库暴露这些符号，必须返回明确 unsupported 语义。
- SecurityManager/AccessController 的旧权限模型不映射为 GMP 调度语义。
- 管理 API 缺失只能显式报错，不能返回全零或不存在的锁 owner 冒充成功。

## 11. 主线程、Looper 与 UI

主 GuestTask 仍然是 P1 优先级。多 Carrier 后需要区分：

- Java main Thread 身份；
- UI/Looper 任务的逻辑优先级；
- 真正负责宿主 UI 调用的线程；
- 宿主 bridge 的线程切换边界。

即使 Java Thread 可以在任意 Carrier 上运行，实际 Android View/Window
宿主操作仍应通过现有 host bridge 投递到 UI 线程。不能因为 VM 有多个
Carrier 就直接从任意 Carrier 调用宿主 View API。

Looper 本身仍是串行消息泵。多个 Carrier 不应并行执行同一个 Looper 的
消息。

多 P 下 MessageQueue 的跨线程 `post/send` 必须使用线程安全的入队和
release/acquire 发布；只有绑定该 Looper 的 GuestTask 可以 dequeue 和执行
消息。MessageQueue 为空时通过 Scheduler wait/wake 挂起 Looper GuestTask，
不能忙等占用 P。

当前实现中 `MessageQueue` 的入队、移除、quit 和取队均由 Java monitor
串行化；`Looper.loop()` 使用阻塞 `nextBlocking()`，空队列通过 GuestTask
wait 挂起，入队与 quit 通过 notify/wake 放行。`HandlerThread.run()` 在
自己的 GuestTask 上建立 Looper 并进入该循环，不再依赖 C++ 固定 Thread
字段偏移或单线程消息泵驱动生命周期。

## 12. 启停与异常处理

### 12.1 启动

启动使用第 17 节的 `SchedulerConfig`，顺序如下：

1. 安装 VM-wide scheduler context；
2. 创建共享状态；
3. 创建 `processor_count` 个 Processor；
4. 创建 `base_carrier_count` 个常驻 Carrier；
5. 至少让 `processor_count` 个 Carrier 各绑定一个 P；
6. 每个 M 安装自己的 `scheduler_context` 后进入 ScheduleLoop；
7. 把 main GuestTask 放入 main P 的本地队列或全局注入队列。

`GuestSchedOps::run_main()` 的语义需要同步调整：

- 调用线程不再独占整个调度循环；
- `run_main()` 负责启动/装配 GMP 状态并等待整个 VM 结束；
- 所有 M 都必须安装同一个 backend 和 VM-wide scheduler context；
- `current_task/current_stack_bounds/visit_stacks` 必须按当前 M/P 和当前 G
  返回对应视图；
- 返回条件仍是 main 完成、无存活非 daemon 线程、RequestStop 或预算超时。

常驻 Carrier 数与 Processor 数相同：

```text
processor_count = N
base_carrier_count = N
调用 RunGuestMain() 的宿主线程复用为 M0，另外创建 N-1 个常驻 M
```

`max_carrier_count` 控制 native 阻塞时允许的额外 M 上限。额外 M 只用于
接替被阻塞 M 释放的 P，不增加可并行执行的 P 数量。

### 12.2 停止

停止顺序：

1. 外部线程原子设置 `stopping=true`；
2. 递增 stop epoch 并唤醒所有 P/M；
3. 同时唤醒 `CarrierState::kWaitingForP` 的 M；
4. 立即向 native/syscall bridge 发送取消信号，关闭阻塞 FD 并中断可取消等待；
5. 每个 P 停止从本地和全局队列领取新任务；
6. 所有持有 P 的 M 在同一个 Safepoint 屏障汇合；
7. 在安全点取消可取消的托管任务；
8. 等待所有 M 退出当前 GuestTask 或从 native 返回；
9. 每个 ScheduleLoop 观察到 stop epoch 后退出；
10. join 所有 Carrier；
11. 回收 fiber 栈；
12. 清理 JNI、monitor、class init 和 scheduler 注册表。

不能直接销毁 Scheduler 后再让某个 Carrier 恢复任务的 `GuestTask*`。

Stop epoch 与 GC epoch 共用同一个“所有 P 到达 Safepoint”的屏障实现，但
Stop 流程不选举 GC owner，也不执行 Mark/Sweep。`ScheduleLoop` 必须先完成
当前 epoch 的 Safepoint 登记，再检查 `stopping` 并退出。

已经释放 P、正在等待 P 的 M 在观察到 `stopping` 后直接完成 native 收尾
并退出，不再等待获得新 P；否则 shutdown 会和 P handoff 互相等待。

### 12.3 超时

以下情况应可诊断：

- Carrier 未在超时内到达 Safepoint；
- 所有 Carrier 空闲但没有满足结束条件；
- 两个任务互相等待且没有 timer；
- Carrier 在 shutdown 时未退出；
- allocation GC 失败后仍无法分配。

日志至少包含 task id、carrier id、wait kind、native pin 状态和当前
执行上下文。

### 12.4 分布式 Idle 与结束检测

多 P 下不存在某个固定的“主调度线程”负责判断所有工作结束，必须使用共享
活动状态和 epoch 证明没有新任务会丢失：

- `activity_epoch` 在 spawn、wake、timer 入队、native 返回和外部事件到达时递增；
- ReadyQueue、WaitQueue、TimerHeap、Safepoint 和 native pending 状态分别维护计数；
- P 决定睡眠前，在同一同步窗口内重查队列、最早 deadline 和 activity_epoch；
- 唤醒方必须先更新队列/计数并递增 epoch，再 notify，防止 lost wake；
- main 已完成且不存在存活非 daemon GuestTask 时，由一个 CAS 选出的 Carrier
  发起 `RequestStop`；
- 所有非 daemon 任务完成、waiter 为空、timer 为空且没有可运行任务时结束；
- 仍存活的 daemon GuestTask 在 VM stop 时统一取消；
- `stopping=true` 后到达的新外部事件返回 closed/stopped，不能重新注入任务；
- run budget 到期由任一 P CAS 发起 stop，失败只记录每个 P 的当前任务。

结束判断必须在全局工作 epoch 上复核。一个 P 看到自身队列为空不能直接
结束 VM，因为其他 P、timer、native 回调或外部注入仍可能产生工作。

### 12.5 Carrier 故障

任一 Carrier 报告 fatal fault、断言失败或不可恢复调度错误时，复用
12.2 的 stop 流程，并额外执行：

- 原子记录 failure reason 和 carrier/task id；
- 将故障 P/M 标记为不可用，禁止继续分派或 steal；
- 已损坏或不确定可恢复的 fiber 栈不得再次执行；
- 其他 Carrier 停稳并 join 后，才允许 unmap 相关栈和清理 VM 状态。

## 13. 主要代码改动面

| 模块 | 预计改动 |
| --- | --- |
| `runtime_lib/*` | `VmAtomic`、`VmFence`、`VmMutex`、`VmCondVar`、`VmSharedMutex`、`VmTimerQueue`、`CarrierThreadHandle` |
| `runtime-lib/.../src/main/java/java/lang/Vm*.java` | 对应 VM internal Java facade 和 intrinsic 声明 |
| `core/builtins_runtime_primitives.cc` | facade 句柄、Atomic GC pin/unpin、timer 输出和 carrier guard |
| `src/main/java/java/lang/VmThreadHost.java` | Guest Java Thread owner 的 scheduler/storage seam |
| `src/main/java/java/lang/VmMonitorHost.java` | Object wait/notify/monitor seam |
| `src/main/java/java/util/concurrent/locks/VmParkHost.java` | LockSupport park/unpark seam |
| `coroutine/scheduler.*` | GMP 状态、Processor、Carrier、本地/全局 RunQueue、steal、Safepoint |
| `coroutine/guest_task.*` | task 单所有权、执行上下文、P/M 迁移接口 |
| `coroutine/fiber_switch.S` | 保持 callee-saved 寄存器/SP 切换，并为特殊 callback frame 增加验证 |
| `coroutine/scheduler_ops.*` | VM-wide backend、P/M/Task TLS 安装 |
| `memory/heap.*` | 分配/查询/Sweep 并发保护和锁顺序 |
| `core/gc.cc` | 全局 stop barrier、GC owner 选举、多 Carrier root 枚举 |
| `core/interpreter.*` | per-task exception/frame、backedge Safepoint、栈边界 |
| `core/builtins_thread.cc` | 共享线程/monitor 表、跨 Carrier wake/join/start |
| `core/class_linker.*` | 类初始化与 clinit owner/waiter 并发协议 |
| `guest_jni/*` | task-owned local frame、Carrier 切换、Attach/Detach |
| `diagnostics/device_exam/*` | 多 Carrier 启停、失败归因和诊断字段 |
| `tests/core/*` | 多 Carrier、迁移、Safepoint、GC 和 shutdown smoke |

## 14. 测试计划

### 14.1 调度器测试

- 每个 P 都有且只有一个本地 RunQueue owner；
- 固定种子下 Priority + FIFO + aging 决策可重复；
- `runnext` 不能绕过更高优先级 Ready 任务；
- 两个 CPU-bound 任务在 2 个 Carrier 上重叠执行；
- 一个任务阻塞后，原 P 继续执行本地任务或从其他 P steal；
- Priority + FIFO + aging 在多 Carrier 下仍保持边界；
- 同一任务不会被两个 Carrier 同时分派；
- 本地队列耗尽时能从全局队列取得任务；
- 本地队列持续非空时，全局 RunQueue 仍按公平间隔得到执行；
- victim P 本地队列充足时，thief P 能批量窃取任务；
- 阻塞 native 的 M 释放 P 后，空闲 M 能继续执行该 P 的 RunQueue；
- Handoff 后 `Processor::current_task` 为空，而阻塞 M 的
  `Carrier::current_task` 仍保留原 GuestTask；
- native 返回后 M 能从空闲 P 池重新取得 P；
- Carrier 数达到上限时不再无限创建 OS 线程；
- 多 AppProcess 同时运行时，总 P/M 配额不超过全局上限，前台 App 优先获配；
- Processor 配额调整发生在 quiescent epoch，不在 GC/stop barrier 中修改计数；
- `RequestStop` 通过 stop epoch 广播到全部 P/M；
- Shutdown 能先取消阻塞 native，再等待 M 退出，不出现 join 顺序死锁；
- Shutdown 能唤醒 `kWaitingForP` 的 M，并允许其不重新取得 P 直接退出；
- 单个 Carrier fatal failure 后停止所有新调度，不继续 steal 到失效 P；
- 所有 P 同时空闲与外部 spawn/wake 竞争时不产生 lost wake；
- 单个 P 空闲不会提前结束 VM，只有全局 activity epoch 和所有工作计数满足；
- 固定 fiber 栈跨 P/M 迁移后 SP、栈边界和 guard page 仍正确；
- 深递归在固定栈边界稳定抛 `StackOverflowError`，不会打穿宿主线程栈；
- CPU-bound DEX loop 仍能在回边安全点处理到期 timer、stop 和 GC 请求；
- 完成任务后 fiber 栈必然 unmap。

### 14.2 Thread/Object 测试

- `Thread.start/join/join(timeout)/interrupt`；
- 直接 `run()` 在当前 Java Thread 同步执行，`start()` 才创建 GuestTask；
- NEW/RUNNABLE/BLOCKED/WAITING/TIMED_WAITING/TERMINATED 状态投影；
- 重复 start、daemon 继承与 start 后修改 daemon、uncaught handler；
- 线程终止唤醒 joiner、清理 ThreadLocal、JNI 引用和 monitor owner；
- `Thread.start()`→`run()` 与目标完成→`join()` 返回的 happens-before；
- `Object.wait/notify/notifyAll` 和重入恢复；
- monitor 异常展开、synchronized 方法、null monitorenter 和非法 monitorexit；
- `<clinit>` 单次执行、递归初始化、ExceptionInInitializerError 和后续
  NoClassDefFoundError；
- superclass、forName(initialize=false) 和编译期常量的初始化触发规则；
- `LockSupport.park/unpark`；
- InterruptibleChannel/Selector 中断与 `Lock.lock()` 不可中断边界；
- ThreadLocal.initialValue、InheritableThreadLocal.childValue 和 remove；
- ThreadLocalRandom 的 per-thread seed/probe、范围和边界校验；
- `VmAtomic` get/set/CAS/exchange、关闭状态和 GC pin/unpin；
- `VmMutex/VmSharedMutex` ownership、try-lock 和关闭状态；
- `VmCondVar` timeout、signal/signalAll 和 guest interrupt 观察；
- `VmTimerQueue` deadline、cancel、generation、输出数组和 close；
- `CarrierThreadHandle` 生命周期、硬件并发查询和 GMP 前 start 拒绝；
- Native Attach/回调 Java 必须经过 P/M 所有权入口，不能直接执行 DEX；
- JNI pending exception、local frame、global ref 和 critical region 按任务隔离；
- Java→native→Java 回调保持原 `Thread.currentThread()` 和 monitor 语义；
- Callback 中阻塞的 GuestTask 在 native frame 返回前只在原 M 恢复；
- 多 Carrier 下的 Lost Wake 压力；
- timeout、中断和谓词同时到达；
- 大量短生命周期线程的 create/join 压力。
- main 完成但仍有非 daemon 线程时 VM 继续运行，只剩 daemon 时按 stop 清理。
- 不同 P 并发 post 到同一 MessageQueue，只有 Looper GuestTask 执行消息。
- AQS、ReentrantLock、Condition、Semaphore、BlockingQueue、CompletableFuture
  和 ForkJoin 的并发矩阵。
- StampedLock、Exchanger、SynchronousQueue、ScheduledExecutor 和 Flow。
- volatile、final freeze、Atomic、VarHandle、Unsafe fence 的可见性测试；
- ThreadFactory、ThreadGroup、ThreadMXBean/ThreadInfo 和 Executor shutdown 快照。

### 14.3 GC 测试

- 多任务同时分配；
- 每个任务 C++ 栈和解释器帧各持有不同引用；
- 任务 parked 后执行 GC，引用仍存活；
- allocator 触发 GC 时其他 Carrier 必须进入 Safepoint；
- allocator 在进入 Safepoint 前释放 Heap 写锁，GC owner 不会与分配者自锁；
- 并发 GC 请求按 epoch 合并，不启动第二个 GC owner；
- 进入 Safepoint 的 Carrier 内部锁深度为零；
- native pin 返回后响应待处理 Safepoint；
- 分配失败、GC、重试无重复释放；
- 任务完成和 fiber 回收与 GC 并发不发生悬空帧扫描。
- Weak/Soft/Phantom Reference、ReferenceQueue、Cleaner/finalizer 和
  `reachabilityFence()` 的可达性语义。
- ReferenceQueue 并发 enqueue/poll/remove，PhantomReference.get() 恒为 null；
- finalizer 单次执行、异常吞掉和对象 resurrection。

### 14.4 迁移测试

- 任务在 Carrier A 挂起，在 Carrier B 恢复；
- 任务从 P0 本地队列被 P1 steal 后仍只有一个 owner；
- 迁移后异常栈只包含本任务帧；
- 迁移后 JNI local reference 仍有效；
- 迁移后 `Thread.currentThread()` 身份不变；
- 迁移后 ThreadLocal、InheritableThreadLocal 和 ContextClassLoader 不变；
- 依赖 host-native TLS 的调用完整返回前不发生跨 M 恢复；
- 迁移后栈边界检查使用新 Carrier 和任务 fiber 信息。

### 14.5 Kotlin 协程测试

保留并扩展
[`RuntimeThirdPartyCoroutineFixture.kt`](../target-app/src/main/java/com/coke/target/RuntimeThirdPartyCoroutineFixture.kt)：

- `runBlocking`；
- `async/launch/join/cancelAndJoin`；
- `Channel`、`Flow`、`withTimeoutOrNull`；
- `Dispatchers.Default` 多 Carrier 执行；
- supervisor 隔离和异常聚合；
- 运行期间 GC 和任务迁移。

### 14.6 VM 底层原语测试

- `dexvm_runtime_primitives` 同时进入 host harness 和 `libdexvm.so`；
- AArch64/x86_64 的 `VmAtomic` load/store/CAS/fetch-add 和全部 fence 模式；
- `VmMutex/VmSharedMutex/VmCondVar` 的 timeout、spurious wake、lost wake；
- futex/condvar 唤醒与进入等待之间的竞态；
- `VmTimerQueue` 的最早 deadline、取消和陈旧 epoch；
- fiber 切换前后 callee-saved 寄存器、SP、浮点寄存器和 stack guard；
- JIT 代码与解释器使用同一套 VM memory-order wrapper。

## 15. 验收标准

多 Carrier 功能可以合入前必须满足：

1. 目标配置下至少有两个 CPU-bound GuestTask 真实并行。
2. thread_wait、concurrency matrix、Kotlin 协程和 GC 测试全部通过。
3. 每个 P 同时只拥有一个本地 RunQueue，且任一 G 只有一个 owner。
4. Work stealing 始终启用且不产生重复执行、重复入队或丢失任务。
5. 全局 RunQueue 的 spawn/wake 不依赖中央调度线程。
6. 阻塞 native 时 P handoff 生效，返回后能稳定重新绑定 P。
7. GC 压力下所有活跃任务、线程和 native 引用均被正确保活。
8. shutdown 包括“有 native 阻塞和额外 M”场景，无悬挂 Carrier、无 fiber 提前回收。
9. 宿主 TSAN 压测无已知数据竞争。
10. 单次 GC 能观察到全部 Processor 到达同一 Safepoint epoch。
11. GuestTask 在任意 P/M 迁移后身份、帧、异常和 JNI 状态正确。
12. 失败时有 task/P/M/wait/native/safepoint 诊断信息。
13. Fiber 栈跨 M/P 迁移时不扩栈、不搬迁，栈溢出仍按 Java 语义归因。
14. Native Attach/JNI 回调 Java 不绕过 P/M 所有权。
15. 多 AppProcess 场景遵守全局 Processor/Carrier 配额和前台优先级。
16. Java→native→Java 回调保持原 Java Thread、JNIEnv 和 monitor 身份。
17. Carrier 在内部锁深度非零时不能进入 Safepoint。
18. Callback native frame 未退出时遵守原 M 亲和性，不破坏 host-native TLS。
19. 任一 Carrier fatal failure 都进入全局停止流程，不继续执行或 steal 任务。
20. Thread start/join、volatile、原子类和 monitor 的 happens-before 测试通过。
21. 多 P 全部空闲与外部事件竞争无 lost wake，也不会由单个空 P 提前终止 VM。
22. README、架构说明、测试入口和故障排查文档与最终方案同步。
23. Thread 生命周期、状态、daemon、uncaught handler 和终止清理符合 Java 语义。
24. AQS、锁、Condition、阻塞队列、CompletableFuture 和 ForkJoin 并发矩阵通过。
25. Reference、ReferenceQueue 和 Cleaner/finalizer 的 GC 生命周期通过。
26. ThreadFactory、ThreadGroup、ThreadMXBean/ThreadInfo 和 Executor shutdown
    状态与 Java 语义一致。
27. volatile long/double 原子性、引用/int 无 word tearing 和 VarHandle 模式通过。
28. monitor、wait/notify、interrupt 和 class initialization 的异常/可见性通过。
29. JNI pending exception、local frame、global ref 和 critical region 按任务隔离。
30. VM-owned atomic/fence/lock/condvar/timer/fiber switch 在 AArch64/x86_64
    通过并发与故障测试。

## 16. 主要风险

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| Heap 元数据竞争 | 对象分配表损坏、崩溃 | `VmSharedMutex` + GC locked accessor + 非移动 arena |
| shared `frame_stack` | 帧丢失、异常栈串线、悬挂指针 | 任务私有帧栈，GC 聚合扫描 |
| `thread_local` 侧表 | 任务迁移后身份和 monitor 丢失 | VM shared registry + TLS cache |
| Safepoint 未覆盖 | GC 边扫描边修改堆 | 统一安全点轮询和 stop barrier |
| Native pin | GC/stop 长时间等待 | 可取消 native、边界超时和诊断 |
| Java 内存模型缺口 | 可见性和重排序错误 | 实现 volatile、原子类、monitor 和 start/join 内存序 |
| AQS/并发库语义不完整 | 锁、Condition、阻塞队列死锁或丢中断 | 使用同一 parking/wake 协议并跑完整 JUC 矩阵 |
| ReferenceProcessor 缺失 | weak/phantom/finalizer 生命周期错误 | 在 GC enqueue/sweep 阶段实现引用处理 |
| UI 跨线程调用 | Android 宿主线程异常 | 保留 host bridge 的 UI 线程边界 |
| 迁移后 TLS 未重装 | 错误 CurrentTask/JNIEnv/栈边界 | Carrier switch 统一安装与校验 |
| 多 P 重复取得同一 G | 重复执行、悬空 fiber | 单所有权协议 + steal 后 epoch 校验 |
| 本地队列负载不均 | 部分 P 空闲、部分积压 | 全局 RunQueue + work stealing |
| Steal 与 owner 竞争 | 任务丢失或重复入队 | 明确的队首/队尾所有权和原子边界 |
| 多 P Safepoint 不一致 | GC 扫到运行中帧 | 全局 GC epoch + stop barrier |
| 固定 fiber 栈容量不足 | 深递归过早 SOE 或 native 爆栈 | 分类配置栈大小、guard page 和压力测试 |
| 混入 Go 式栈复制 | C++/JNI raw pointer 悬空 | 栈增长单独立项，要求精确栈图 |
| Host-native TLS 被任务复用污染 | 原生库状态串线程 | native 调用 M affinity，Guest 状态放 GuestThread |
| P 配额在 barrier 中变化 | Safepoint 计数失衡、重复调度 | 只在 quiescent epoch 转移 Processor 所有权 |

## 17. 最终运行配置

```cpp
struct SchedulerConfig {
  uint32_t processor_count;
  uint32_t base_carrier_count;
  uint32_t max_carrier_count;
  uint32_t safepoint_timeout_ms = 5000;
};
```

```text
cpu_count            = max(1, hardware_concurrency())
processor_count      = min(max(2, cpu_count - 1), 4)
base_carrier_count   = processor_count
native_blocking_reserve = min(max(2, processor_count), 4)
max_carrier_count    = base_carrier_count + native_blocking_reserve
runnext              = enabled
work_stealing        = enabled
processor_handoff    = enabled
fiber_stack          = fixed capacity by task class
GC                   = STW mark-sweep
```

配置规则：

- `processor_count` 表示可同时推进 GuestTask 的逻辑调度单元数。
- 常驻 M 数等于 P 数，调用 `RunGuestMain()` 的宿主线程作为 M0。
- 阻塞 native 可能需要额外 M，但总数不能超过 `max_carrier_count`。
- `max_carrier_count` 只限制托管 GMP 的 M；Guest native `pthread` 的线程数
  仍由 GuestThreadManager、Manifest/进程资源限制和宿主进程预算控制。
- 多 AppProcess 共享宿主进程时，`AppProcessManager` 还必须限制所有 VM 的
  Carrier 总数，不能每个 App 独立创建 4 个 M 后无限叠加。
- 固定 fiber 栈按 main/UI/worker/native callback 分类设置容量，默认解释器
  任务使用 4 MiB，普通内部任务可使用更小容量。
- 不提供正式运行时的 work stealing 关闭模式；单 P 配置只用于故障对照测试。

容量策略：

```text
单 App：
  processor_count = min(max(2, cpu_count - 1), 4)

多 App：
  total_processors <= cpu_count
  total_carriers <= cpu_count + global_native_reserve
  AppProcessManager 为每个 App 分配 Processor 配额
  前台 App 获得优先配额
  后台 App 在配额为 0 时停止推进托管任务，但保留 VM 状态
  多 App 总 Carrier 数受 max_total_carrier_count 约束
```

Processor 配额在一次稳定调度 epoch 内不可变化。AppProcessManager 调整前后台
配额时必须：

1. 暂停目标 App 的普通派发；
2. 让目标 Scheduler 进入 quiescent/Safepoint；
3. 完成 Processor/运行队列所有权转移；
4. 发布新的 processor_count 和 epoch；
5. 再恢复派发。

不能在前台切换、GC barrier 或 stop barrier 进行中修改 Processor 数量，
否则 `parked_processors == processor_count` 会失去一致含义。

