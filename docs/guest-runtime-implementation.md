# Guest 运行时实施文档：去协程化、OS 线程与当前已知缺口

> 状态：已决策，按单次变更实施（当前尚未实施）  
> 日期：2026-12-16  
> 基线：当前 `main`（Guest Native 线程支持与 A64 修复完成后）  
> 相关文档：[当前框架说明](framework.md)、[Guest Native 运行时](guest-native-runtime.md)

本文档合并原《Guest Java 线程模型：去协程化与 OS 线程统一方案》和《当前
已知兼容性缺口》两份文档，作为实施与缺口跟踪的统一入口。

线程模型改造按**一次变更、一次做完**执行，不设 Phase、不设分阶段交付；
第 6 节的实施内容和第 7 节的验收要求必须全部满足后才能视为改造完成。
第 9 节是当前已经识别出的其他兼容性缺口，与线程模型改造无关。

## 0. 结论与当前基线

### 0.1 结论

- 移除 VM 内部用于 guest Java 线程的 GuestTask / coroutine / Carrier 调度。
- 改为一个 guest Java 线程对应一个宿主 OS 线程；该线程同时拥有 guest
  native 执行上下文（A64 context、guest native 栈、TLS、pthread identity、
  JNIEnv）。
- Guest APK 自己的 Kotlin 协程保留：它们是应用层状态机和调度器，运行在
  guest Java 线程上，不属于 VM 内部协程调度。
- Guest Native 的 `pthread_create` 线程继续是 OS 线程；目标是让 Java 线程和
  guest native 线程共享统一的线程身份与生命周期模型。
- 本阶段不实现 Android 虚拟线程；一个 guest Java Thread 对应一个 OS 线程。

### 0.2 最近一次知乎设备运行基线

- 目标：知乎 11.14.0（versionCode 41410），`arm64-v8a`，API 35 AVD。
- 已通过：`frameworkState`、`application.create`、
  `application.attachBaseContext`、`provider[0]`–`provider[5]` 的
  `create` / `attachInfo` / `onCreate`。
- 当前停止点：`provider[6].attachInfo`，FileProvider 报缺
  `android.support.FILE_PROVIDER_PATHS` 元数据；核对后的活动代码路径是
  `ProviderInfo.loadXmlMetaData` → `PackageManager.getXml`，后者当前是返回
  null 的 stub（见 9.1）。
- 最近一次 `bridge-demand`：`classes=1059`、`resolved=1024`、
  `missing=35`。
- 已有静态需求报告：`android.*` 引用类 1253 个、缺口 979 个；引用成员
  11522 个、缺口 9478 个（报告尚未在本轮修复后重跑）。
- 本轮已关闭的启动阻塞：host Kotlin stdlib 通过 boot classpath 遮蔽 APK
  Kotlin 类；`org.json`、`android.util.Pair`、
  `android.preference.PreferenceManager` 缺失；Java 线程并发 native 调用的
  共享 `main_thread_` 崩溃及会话收尾挂死（长期线程模型问题归属本文件的
  OS 线程改造，待实施）。

## 1. 背景与问题

### 1.1 当前 Java 线程模型

当前 guest Java 线程不是 OS 线程：

- `java.lang.Thread` 由 [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)
  中的 `GuestThreadCtx` 表示；一个 `GuestThreadCtx` 对应一个 guest
  `GuestTask`，由 [coroutine/scheduler.cc](../app/src/main/cpp/coroutine/scheduler.cc)
  调度到多个 Carrier 上执行。
- 阻塞、等待、join、monitor、唤醒通过
  [GuestSchedOps](../app/src/main/cpp/coroutine/scheduler_ops.h) 的
  wait/wake/spawn 机制挂起和恢复 fiber。
- Java 线程的当前身份按 task handle 登记在 `g_ctx_by_task`；GC STW、
  JNI local ref 和栈枚举也围绕 guest task / Carrier 组织。
- native `pthread_create` 创建的 guest native 线程使用另一套模型：
  [GuestThread](../app/src/main/cpp/nativevm/guest_thread.h) 持有 A64Cpu、
  guest native 栈、TLS、pthread identity 和 JNIEnv，由宿主 `std::thread`
  承载。

### 1.2 已暴露的问题

- Java 线程调用 guest native 时，`NativeRuntime::CallInternal` 找不到当前
  `GuestThread`，回落到 `main_thread_`；所有 Java 线程的 native 调用借用
  主线程的 native 栈、TLS 和 A64 context。
- 并发 Java 线程调用 native 会在共享 `SP`、寄存器和 TLS 上互相踩踏，出现
  Guest SIGSEGV；临时全局 `native_call_mutex` 只能串行化调用，无法提供
  真正的线程身份语义。
- 协程任务可能迁移到其他 Carrier；native 回调中的 Java 阻塞还会遇到锁归属、
  当前线程恢复和 native/JNI 栈迁移问题。
- 与 Android/ART 平台线程语义不一致：普通 Java 线程对应 OS 线程，天然拥有
  独立的 native 栈、TLS 和 JNI 线程身份。

## 2. 范围

### 2.1 在范围内

- 移除 guest Java 的 scheduler、fiber、Carrier、GuestTask、run queue 及
  相关测试。
- Java `Thread` 的 start、run、join、interrupt、sleep、park/unpark、
  monitor/wait/notify 和状态投影。
- guest Java 线程的 native 调用与 JNI：当前线程、JNIEnv、local ref、
  AttachCurrentThread/DetachCurrentThread、native 回调。
- guest Java 线程与 guest native 线程的身份、TLS、tid、信号和生命周期统一。
- GC 的线程注册、栈枚举和 STW safepoint。
- 主线程入口、App 会话停止、设备考卷超时/收尾和测试基础设施。
- 受影响的构建脚本、测试和文档。

### 2.2 不在范围内

- Guest APK 内的 Kotlin 协程。它们由应用代码和 `kotlinx-coroutines` 管理，
  只要运行在 guest Java 线程上，本次不需要改 application API。
- Android 虚拟线程；本阶段一个 guest Java Thread 对应一个 OS 线程。
- Guest Native 的 A64 CPU、ELF 加载、syscall、Bionic、signal 语义本身。
- 宿主 UI、MCP、渲染线程等宿主线程模型。
- 以进程隔离替代当前虚拟进程模型，除非会话硬停止调查确认必须引入。

## 3. 目标架构

### 3.1 线程与身份

```text
guest java.lang.Thread
    └─ VM 线程 (1:1 对应宿主 OS 线程)
         ├─ 宿主 OS 线程栈：Java 解释执行帧、C++/JNI 帧
         ├─ GuestThread native context：A64Cpu、guest native 栈、TLS、
         │                                pthread identity、JNIEnv
         ├─ Java Thread peer、Java 执行状态
         └─ 线程 tid、状态、名称、join/interrupt 元数据
```

- 目标是让 [GuestThread](../app/src/main/cpp/nativevm/guest_thread.h) 与
  `GuestThreadCtx` 的职责统一到一个 VM 线程记录中，或至少严格 1:1 绑定；
  最终只能有一个权威线程身份，不能再存在“Java 线程没有 native identity”的
  中间态。
- `pthread_self`、guest `gettid`、线程名、Java `Thread` peer、JNI 当前线程
  都由这条线程记录派生；tid/Java thread id 使用统一或显式可映射的编号。
- 主 guest Java 线程也必须有对应的 OS 线程记录。宿主当前已经为每个 guest
  app 会话运行了 `dexvm-app-*` 线程；可以将其注册为 guest main，或启动一个
  显式配置栈大小的专用 OS 线程作为 guest main。
- Host UI/MCP/渲染线程继续是宿主线程，不注册为 guest Java 线程。

Native 线程关系：

- `pthread_create` 产生的 guest native 线程本来就是 OS 线程，继续使用
  `GuestThread` 的 native 执行路径。
- native 线程通过 JNI 调用 Java 时，不新建第二个 Java OS 线程：在该 native
  线程上建立/查找 Java Thread peer，直接执行 Java 回调；线程身份保持为
  当前 native 线程。
- Java 线程调用 native 时直接使用自己的 `GuestThread` context，不再回落到
  `main_thread_`；native→Java→native 嵌套调用走同一线程的 `CallNested`。

### 3.2 Java 执行与阻塞

- 当前 fiber 上的解释器帧改到所属 OS 线程栈；每个 OS 线程拥有自己的 Java
  执行上下文（frame stack、pending exception、throw backtrace 等）。
  `OnTaskBind`/`OnTaskUnbind` 的任务上下文迁移机制删除，相关字段成为线程
  本地状态。
- `Thread.start` 创建并启动宿主 OS 线程；线程退出后通知 join 等待者。
- `Thread.join`、`Object.wait/notify`、monitor、`Thread.sleep`、
  `LockSupport.park/unpark`、`Thread.interrupt` 使用 OS 线程同步原语
  （mutex、condition variable、futex 等）实现，不再使用 coroutine wait/wake。
- 阻塞 I/O 可以直接阻塞该 Java OS 线程，与 Android 平台线程行为一致。
- 线程中断、线程退出、TLS/pthread key destructor 与 native 阻塞取消需要
  联动设计，确保 join 不丢唤醒、不会死锁。
- Java 栈深度保护改用 OS 线程栈边界；当前 fiber 栈为 4 MB，新 OS 线程栈
  大小必须显式配置，不能直接依赖宿主线程默认小栈。

### 3.3 JNI 与 native

- 每个 Java OS 线程拥有自己的 JNIEnv 槽位和 Attach 状态；JNI current
  thread、local ref 表、对象句柄表、异常和 JNI 调用按该线程归属。
- 当前 `GuestNativeJniRuntime` 的 native 参数使用全局 `guest_jni_env_`；
  改为直接取当前 VM 线程的 JNIEnv；`AttachCurrentThread`/`Detach`/`GetEnv`
  对 native 线程和 Java 线程使用同一套线程记录。
- Java 线程的 native 调用使用自己的 `GuestThread`；`main_thread_` 只作为
  主线程自己的 context。
- 按线程隔离 native context 后，移除 `native_call_mutex` 串行化；但
  `NativeRuntime` 的模块加载、符号表、地址空间、信号和 JNI 状态等共享结构
  的线程安全仍需独立审计。
- host JNI attach 的时机随 fiber 移除而简化；仍需明确哪些 guest 线程需要
  attach，以及退出时如何 detach。

### 3.4 GC 与 safepoint

这是改造中风险最高、必须在删除调度器之前完成的部分。

- 当前 GC 通过 `GuestSchedOps::visit_stacks` 枚举任务 fiber 栈，通过
  `begin_gc_stw`/`end_gc_stw` 等待 Carrier 到达 GC epoch；这些机制随
  coroutine/Carrier 删除。
- 目标需要 VM 线程注册表：记录所有持有 Java 执行状态的 OS 线程、栈范围、
  `ExecutionContext`、native/blocked 状态和 safepoint 状态。
- STW/safepoint 必须按 OS 线程模型重新实现：解释器复查点轮询、VM 入口/出口
  检查、阻塞线程状态投影、JNI 回调线程，以及正在 native 执行但持有 JNI
  句柄的线程的处理。
- 栈根枚举改由线程注册表扫描每个线程的 Java 栈；仅执行 native 代码的线程
  不扫描其 native 栈，其 Java 引用通过 JNI 句柄表登记。
- 不能把 STW 代码删掉后换成全局锁；需要明确 GC 与线程创建/退出/阻塞原语/
  线程挂起之间的锁顺序，避免死锁和漏根。

### 3.5 主入口与会话停止

当前 `RunGuestMainImpl` 依赖一个调度器实例运行 guest main，并在超时或
会话收尾时销毁调度器、放弃残留任务。改为 OS 线程后：

- guest main 的入口、完成、超时和 App 会话生命周期需要新的线程管理器。
- 不能通过销毁调度器丢弃正在运行的 OS 线程；必须有明确的停止协议：请求
  停止、唤醒阻塞线程、safepoint 响应、线程退出和 join。
- 设备测试和考卷目前依赖调度器停止来收回残留 guest 线程和生成报告；需要
  可安全收尾的线程协议，或把需要硬中止的 guest 会话放进独立宿主进程。
- 宿主当前在单进程中运行 guest App 的虚拟进程；本方案不自动引入真实进程
  隔离。会话硬停止不能长期依赖 `pthread_cancel` 或丢弃线程。

## 4. GuestSchedOps 去留映射

| 当前接口 | 目标替换 |
| --- | --- |
| `run_main` | 线程运行时启动/注册 guest main OS 线程 |
| `spawn` | Java `Thread.start` 创建 OS 线程 |
| `wait` / `wake` | OS mutex/condition/thread park，或 VM monitor 等待表 |
| `yield_now` | `Thread.yield` 等显式让出；普通调度不再需要 |
| `has_ready` | 删除 |
| `request_stop` | 会话/线程停止协议；不能抛下活跃 OS 线程 |
| `current_task` | thread-local 当前 VM 线程 / GuestThread |
| `now_ms` | 保留 |
| `visit_stacks` | 线程注册表栈枚举（给 GC） |
| `current_stack_bounds` | OS 线程栈边界 + guest native 栈护栏 |
| `begin_gc_stw` / `end_gc_stw` | 新线程 safepoint/STW 协议 |
| `SetGuestTaskContextHooks` | 删除；ExecutionContext 成为线程本地状态 |
| `SetGuestTaskCompletion` | 线程退出钩子（JNI local ref + 线程资源释放） |
| `GuestThreadCtx` / task handle | VM 线程 / GuestThread 身份 |

所有非测试生产代码的 `GuestSched()` 调用点都要审计；当前涉及解释器、异常、
类链接、TLS bridge、I/O、NIO、JNI、运行时契约和诊断路径，不能只改
[builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)。

## 5. 代码影响清单

| 区域 | 主要文件 | 改动 |
| --- | --- | --- |
| Coroutine 调度 | [coroutine/scheduler.cc](../app/src/main/cpp/coroutine/scheduler.cc)、`scheduler.h`、`scheduler_ops.h`、`guest_task.*`、`run_queue.h`、`fiber_switch.S` | 删除 |
| Java 线程运行 | [core/builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc) | 替换 `GuestThreadCtx`/task 身份/joiners/monitor waiter，改为 OS 线程与线程同步 |
| 执行上下文与 GC | [core/execution_context.h](../app/src/main/cpp/core/execution_context.h)、[core/gc.cc](../app/src/main/cpp/core/gc.cc) | 线程本地执行状态；线程注册表；safepoint/STW/栈枚举 |
| 解释器与阻塞调用 | `core/interpreter.cc`、`core/interpreter_diagnostics.cc`、`core/exception.cc`、`core/tls_bridge.cc`、`core/builtins_io.cc`、`core/builtins_nio_channels.cc`、`core/class_linker.cc` | 移除协程 wait/current-task/stack 依赖 |
| JNI | [guest_jni/jni_env.cc](../app/src/main/cpp/guest_jni/jni_env.cc) | current thread 与 local ref 按线程；Attach/Detach；移除 task-local ref 机制 |
| Guest Native | [nativevm/guest_thread.cc](../app/src/main/cpp/nativevm/guest_thread.cc)、[nativevm/guest_thread.h](../app/src/main/cpp/nativevm/guest_thread.h)、`nativevm/native_runtime.*`、[native_binding/native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc)、`guest_native_jni_runtime.cc` | Java 线程与 native context 1:1；移除 main 线程回落和全局 native 调用锁；统一 attach/TLS/signal |
| 会话与主入口 | `runtime_session/*`、[contract/host_jni/runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp)、[diagnostics/device_exam/device_exam.cc](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc) | 新 main 入口；停止/超时/收卷语义；线程清理 |
| 测试与脚本 | `tests/core/coroutine_smoke.cc`、`tests/nativevm/carrier_stress_smoke.cc`、`tests/core/gc_auto_smoke.cc`、`tests/core/thread_wait_smoke.cc`、`tools/coroutine_tests.sh`、`tools/gc_auto_tests.sh`、`tools/thread_wait_tests.sh`、`tools/nativevm_tests.sh`、设备测试脚本 | 删除 coroutine 测试，新增 OS 线程并发/生命周期/GC 压力测试 |
| 文档 | [README.md](../README.md)、[docs/framework.md](framework.md)、[docs/guest-native-runtime.md](guest-native-runtime.md) | 实现后移除 GuestTask/Carrier 能力描述并更新架构说明 |

`GuestThread` 当前还承载 native guest 线程的 `std::thread` 与启动/退出状态；
Java OS 线程如何复用该对象、如何区分 native entry 和 Java entry，需要在
编码前定案。可以保留两个 C++ 对象做 1:1 绑定，但最终线程身份和生命周期
只能由一个对象负责。

## 6. 一次性实施内容

以下工作全部属于同一个线程模型变更，必须一起完成；不得保留长期双路径或
以阶段方式只交付其中一部分。

### 6.1 OS 线程运行时

- 引入宿主 OS 线程承载的 VM 线程对象，注册/查询当前线程和线程列表。
- 为每个线程建立本地 Java 执行上下文和栈范围。
- `RunGuestMainImpl` 不再创建 coroutine scheduler，改在 OS 线程上运行 guest
  main。
- 用显式配置的 OS 线程栈，保留当前 4 MB Java 执行栈深度能力。

### 6.2 Thread API、阻塞与 JNI local state

- 改 `Thread.start/join/interrupt/sleep/park`、monitor/wait/notify。
- 改 JNI current thread、local ref、Attach/Detach 和线程退出清理。
- 移除 `GuestSchedOps::wait/wake` 在这些路径上的使用。
- 完成每个线程的根枚举、基本 safepoint 与线程退出回收，确保多线程 GC
  不死锁、不漏根。

### 6.3 native identity / GuestThread 统一

- Java 线程的 native 调用改用其自己的 GuestThread。
- native 线程调用 Java 时保持当前 native 线程身份，建立 Java peer。
- 移除 `main_thread_` 通用回落和 `native_call_mutex`；补齐共享运行时锁。
- 改 GuestThread tid/name/pthread identity/TLS/JNIEnv/signal 与线程生命
  周期的对应关系。

### 6.4 会话与收尾

- 重写 App 会话停止、设备考卷超时/收尾和 UI/生命周期中的线程清理。
- 明确硬停止/异常终止/重启的线程语义；不能让超时路径遗留活跃 OS 线程。
- 更新 CMake、工具脚本、README 和架构文档。

### 6.5 删除旧实现与测试迁移

- 删除 `coroutine/`、`SetGuestSchedOps` 和所有 coroutine 专用测试/工具。
- 删除双模型开关和所有过渡兼容代码。
- 将 coroutine/线程测试改写为 OS 线程版本；不得通过跳过测试完成迁移。

### 6.6 完成定义

- 生产代码不再依赖 GuestTask、Carrier、fiber 或 coroutine 调度器。
- 每个 guest Java 线程拥有独立 OS 线程、native 栈、TLS、pthread identity 和
  JNI 身份。
- 两个 Java 线程可并发调用阻塞 native；`pthread_self`、`__thread`/TLS、
  errno 和 JNI 身份互相独立，且可正确回调 Java。
- 主题为线程模型的所有测试、构建和真实 APK 回归通过（见第 7 节）。

## 7. 验证与验收要求

- **线程身份隔离**：每个 Java 线程的 `pthread_self`、`gettid`、errno、
  `__thread`、pthread key、JNIEnv 和 native `pthread_self` 可区分；跨 native
  多次调用保持同一身份。
- **并发 native**：两个 Java 线程同时进入阻塞 native；不得依赖全局
  `native_call_mutex` 才能避免崩溃；native 回调 Java 后再嵌套 native 正常。
- **Java 线程语义**：start/join、interrupt、sleep、park/unpark、monitor
  wait/notify、name、daemon、state、TLS destructor。
- **JNI**：Attach/Detach/GetEnv、local ref 归属、native→Java→native 回调、
  native 线程线程身份。
- **GC**：多线程分配与回收、线程阻塞/进入 native/JNI 回调时的 STW、
  safepoint 唤醒、栈根不漏扫、不死锁。
- **生命周期**：App 会话正常结束、异常失败、超时停止、重复启动不泄漏线程
  和栈。
- **既有回归**：`nativevm_tests.sh`、四套 JNI 主机测试、core/lifecycle/
  resource/thread 测试、`:app:assembleDebug`。
- **真实应用**：知乎 11.14.0 设备考卷至少恢复到本文件第 0.2 节记录的
  `application.attachBaseContext` 与 provider 阶段，并继续向前推进。
- **代码洁癖**：生产路径不得残留 `GuestSched()`、GuestTask、Carrier、fiber
  或 coroutine 专用调度代码。

## 8. 风险与未决问题

### 高风险

1. **GC/STW 与栈枚举**：去掉调度器后若不建立新的线程 safepoint/根枚举
   协议，GC 可能漏根或死锁。必须优先完成设计。
2. **会话硬停止与设备考卷超时**：当前靠销毁调度器丢弃 fiber；OS 线程不能
   安全“丢弃”。需要决定采用协作停止、隔离进程，还是两者结合。
3. **JNI 与 native 回调**：线程退出 local ref 清理、Attach 状态、
   native→Java→native 的当前线程恢复容易回归。
4. **共享运行时锁**：当前 `native_call_mutex` 掩盖了部分并发假设；移除前
   需要审计模块加载、JNI 状态、信号、地址空间和类加载共享状态。
5. **线程资源开销**：每个 Java 线程同时拥有宿主 OS 线程栈、guest native
   栈、TLS 和 JNIEnv；线程池应用可能产生大量并发线程，需要测量和限制。

### 中/低风险与细节

- 主线程复用调用 `RunGuestMain` 的宿主线程，还是显式创建专用 OS 线程。
- Java Thread id、guest tid、`pthread_self` 和 `/proc` 的映射口径。
- Java OS 线程栈大小，以及 native 线程进入 Java 时的栈保护。
- `pthread_exit` 在 Java 线程上的语义。
- 宿主线程（host JNI attach、MCP、UI 事件）与 guest OS 线程之间的边界。
- 线程名称、诊断日志、thread dump、取消/中断调试工具。

## 9. 当前已知兼容性缺口

本节记录已经识别、尚未关闭的兼容性与运行缺口；与第 1–8 节的线程模型改造
属于不同工作项。设备运行结果和静态需求报告口径不同，分开记录。

### 9.0 本次核查补充（2026-12-16）

- G0 的直接原因收敛到 `PackageManager.getXml` 当前返回 null，以及
  Java/C++ `loadXmlMetaData` 两套实现不一致（详见 9.1）。
- boot 缺少完整 XML API 栈：除 `org.xmlpull.v1` 外，`android.util.Xml`、
  `org.xml.sax`、`org.w3c.dom`、`javax.xml.parsers`/`transform`/`namespace`
  也不在 guest boot 中；目标 APK 的 dex 引用了这些类（详见 9.2）。
- `bridge-demand` 是宿主反射可解析性检查，不是 guest boot API 审计；
  静态需求报告的成员缺口没有按继承关系解析，9478 是上界而非精确缺口
  （详见 9.4、9.5）。
- `tools/` 中仍有 23 个脚本实际引用已经删除的 `runtime-libs` 模块/路径
  （另有 1 个只在注释中提到），包括直接覆盖 FileProvider 资源链的
  `resource_tests.sh`；相关回归当前不可运行（详见 9.9）。

### 9.1 G0：FileProvider 的 provider meta-data / 资源 XML 解析链

**现象**

`provider[6].attachInfo` 失败，栈为：

```text
androidx.core.content.FileProvider.getFileProviderPathsMetaData
androidx.core.content.FileProvider.parsePathStrategy
androidx.core.content.FileProvider.getPathStrategy
androidx.core.content.FileProvider.attachInfo
```

异常：

```text
Ljava/lang/IllegalArgumentException;:
Missing android.support.FILE_PROVIDER_PATHS meta-data
```

按预注册顺序，`provider[6]` 是 authority `com.zhihu.android.fileprovider`
的 `com.zhihu.android.app.market.installer.YanFIleProvider` 条目；该 provider
的 `attachInfo` 进入了 `androidx.core.content.FileProvider`。

**已核对**

- APK 的 AndroidManifest 中确实存在该 provider 的
  `android.support.FILE_PROVIDER_PATHS` 元数据，类型为 `resource`
  （该条目的资源 ID 为 `0x7f150033`），因此不只是 Manifest 没有声明。
- 反汇编 `androidx.core.content.FileProvider.getFileProviderPathsMetaData`：
  - `ProviderInfo == null` 分支抛出的消息是 `Couldn't find meta-data for
    provider with authority ...`。
  - 设备上的实际异常是 `Missing android.support.FILE_PROVIDER_PATHS
    meta-data`。该分支只会在 `providerInfo.loadXmlMetaData(pm, key)` 返回
    null 后触发；因此 `resolveContentProvider` 找到了 ProviderInfo，null 来自
    `loadXmlMetaData`，而不是 provider 完全查不到。
  - 同一个 `FileProvider.getPathStrategy` 的 catch 表引用
    `Lorg/xmlpull/v1/XmlPullParserException;`；日志中该类的
    `DexVmFindMiss` 说明异常处理链也因缺失类型而无法完整解析。
- 活动实现核对：
  - boot 中 `PackageItemInfo.loadXmlMetaData` 是 runtime-lib 的 Java 实现，
    它调用 `pm.getXml(packageName, resid, null)`。
  - runtime-lib 的 [PackageManager.java](../runtime-lib/src/main/java/android/content/pm/PackageManager.java)
    中 `getXml` 当前直接返回 null（源码注释也注明“AXML 解析面尚未接线”）。
  - C++ 侧 `PILoadXmlMetaData`（[framework_resources_theme.cc](../app/src/main/cpp/core/framework_resources_theme.cc)）
    存在，但源码中没有找到把它注册到活动 `PackageItemInfo` 的路径；真实失败
    走的是上述 Java 路径。C++/Java 两套实现当前不一致。
  - 结论：`ProviderInfo.metaData` 正常时，`PackageManager.getXml` 返回 null
    也足以产生当前异常；这是一个已确认的代码级缺口。

**仍需验证**

1. 补齐 `getXml` 后，确认 `ProviderInfo.metaData` 在
   `resolveContentProvider` 返回的对象上带有该 key，且 int 值等于
   `0x7f150033`。
2. `Resources.getXml(0x7f150033)` → AXML 解析 → `XmlBlock$Parser` 的完整链路
   能否返回可用 parser。
3. 补齐 `org.xmlpull.v1.XmlPullParserException` 后，FileProvider 的 catch/
   异常路径是否还需要更完整的 XML Pull API。

**相关系统性缺口**

- `runtime-lib` 没有实现 `org.xmlpull.v1`，也缺少其他 XML parser 栈；完整清单
  见 9.2 G1。
- 需要统一 `PackageManager.getXml` / `PackageItemInfo.loadXmlMetaData` 的
  Java 与 C++ 实现，避免继续出现文档、fixture 和真实 APK 走不同路径的问题。
- 应作为后续 provider/资源解析的基础；修复后重新跑完整考卷。

### 9.2 G1：同一启动链已观察到的框架 API 缺口

- **`android.webkit.WebView.setDataDirectorySuffix(String)` 缺失**
  - `NoSuchMethodError: Landroid/webkit/WebView;.setDataDirectorySuffix(Ljava/lang/String;)V`
  - 调用来自 `com.zhihu.android.app.util.tf.h()`，在
    `T_PreferencePreInit` 任务中抛出；目前被任务管理路径捕获，未终止启动。
  - `WebView` 类已在 boot 中，缺的是公开方法的实现/语义。
- **Android/Java XML API 栈缺失**
  - guest boot 缺少 `android.util.Xml`、`org.xmlpull.v1.*`、`org.xml.sax.*`、
    `org.w3c.dom.*`、`javax.xml.parsers.*`、`javax.xml.transform.*` 和
    `javax.xml.namespace.*`；目前只有 `javax.xml.datatype.*` 在 boot 中。
  - 目标知乎 APK 的 dex 引用表中存在这些包的类，例如
    `org.xmlpull.v1.XmlPullParserFactory`、`org.w3c.dom.Document`、
    `org.xml.sax.XMLReader`、`javax.xml.parsers.DocumentBuilderFactory`、
    `javax.xml.transform.Transformer` 和 `android.util.Xml`。
    设备端已经实际命中 `XmlPullParserException` 缺失；其余类尚未走到对应
    调用点，属于同一类静态缺口。
  - 这已经不只影响 FileProvider：`android.graphics.drawable.Drawable.inflate`
    的签名就引用 `org.xmlpull.v1.XmlPullParser` 与
    `XmlPullParserException`。因此 `Drawable` 等已存在的类在相应方法解析时
    也会遇到缺失类型。
  - [XmlResourceParser.java](../runtime-lib/src/main/java/android/content/res/XmlResourceParser.java)
    目前是自定义最小接口，不等同于 Android 的 `XmlPullParser`/`AttributeSet`
    公开面；现有 `Resources.getXml` 与 AXML 事件解析可以复用，但需要补出
    标准接口层。
- **PackageManager 查询 API 仍是 stub**
  - [PackageManager.java](../runtime-lib/src/main/java/android/content/pm/PackageManager.java)
    中 `getXml`、`getText` 直接返回 null；`hasSystemFeature` 返回 false；
    `resolveActivity`、`getLaunchIntentForPackage`、
    `getLeanbackLaunchIntentForPackage` 返回 null。
  - 其中 `getXml` 是 G0 的已确认断点；其余方法应按真实应用后续调用路径审计，
    不能把 `PackageManager` 的现有查询面当成已完成。

### 9.3 G1.1：观察到但需要确认影响的行为

- **Jackson `JsonNode.asLong` 的 NPE**
  - 日志：`NullPointerException: receiver == null at Lcom/fasterxml/jackson/databind/JsonNode;.asLong(J)J`，
    调用点位于 `com.zhihu.android.appconfig.m.i()`。
  - 异常被应用配置路径捕获，未终止当前启动；需确认是首次启动缺少配置时的
    应用行为，还是 VM 的 Jackson/反射/泛型语义偏差。
  - host bridge 阶段另有 `sun.reflect.ReflectionFactory`、
    `sun.reflect.annotation.AnnotationType` 等反射方法解析失败记录；是否
    影响 Jackson 的反射/反序列化路径、进而与该 NPE 有关，尚未确认。
- **Guest native loader 的 libc 路径告警**
  - 每次加载 guest `.so` 前会出现 `fopen failed path=/system/lib/libc.so errno=2`
    以及 `openat failed errno=13`，但随后仍报告 native load ok。
  - 需确认这是探测后的 fallback、/apex 路径适配问题，还是应消除的 loader
    噪声。
- **额外的可选缺失类**
  - 日志中曾出现 `Ljava8/util/concurrent/CompletableFuture/AsynchronousCompletionTask;`
    和 `Lkotlin/reflect/jvm/internal/ReflectionFactoryImpl;` 查找失败；目前
    未观察到终止启动，影响范围待确认。
  - 这两条来自 `loader=-` 的诊断查找；最新设备日志中真正命中 guest
    app loader 的缺失类只有 `org.xmlpull.v1.XmlPullParserException`。因此它们
    保留为观察项，不当作已确认缺口。

### 9.4 G2：host bridge-demand 无法解析的类

最近一次启动的 `bridge-demand` 结果为 `resolved=1024`、`missing=35`。
这是 [HostClassResolver](../app/src/main/java/com/dexvm/host/platform/HostClassResolver.java)
在宿主 Android 运行时上用反射解析 APK 引用类的静态结果，不是 guest boot
类库审计，也不是运行期一定发生的类加载失败。`missingSample` 中的类别包括：

| 类别 | 代表 |
| --- | --- |
| Taobao/WindVane 可选组件 | `android.taobao.windvane.extra.uc.WVUCWebView`、`WVUCWebViewClient` |
| 厂商接口 | `android.telephony.HwTelephonyManager` |
| Java SE 桌面类 | `java.awt.Color`、`Font`、`Point`、`Rectangle` |
| Java EE/注解/模型类 | `javax.annotation.Priority`、`javax.lang.model.element.Element` |
| Servlet/WebService 类 | `javax.servlet.*`、`javax.ws.rs.*` |

该阶段还输出了对应的 `DexVmHostClass: method reflection failed` 日志，
涉及 `sun.reflect.*`、`java.awt.*`、`javax.servlet.*`、`javax.ws.rs.*`、
Taobao/WindVane 和 `HwTelephonyManager`；它们发生在 bridge metadata 扫描
阶段，当前没有终止启动。不能把 `missing=35` 当作 guest API 缺口总数：
它只反映宿主侧的解析结果，不会枚举“宿主能解析、guest boot 却缺少定义”的
差异；例如宿主提供的 `android.util.Xml` 在 guest boot 中并不存在。

这些类目前没有阻止已到达的阶段，但应用走到相关可选路径时会抛
`NoClassDefFoundError`。需要区分“可选/未使用”“必须提供 stub”和“应显式
返回不支持”三类。

### 9.5 G3：Android Framework 静态需求缺口

仓库现有 [静态需求报告](../tools/demand_report/report.txt) 的统计（生成于
本轮修复之前，尚未重跑）：

- `android.*` 引用类 1253 个，覆盖 274 个，缺口 979 个（类别覆盖率 21.9%）。
- `android.*` 引用成员 11522 个，缺口 9478 个（成员名覆盖率 17.7%）。
- 按引用类数，较大的家族包括：`android.view`（173）、`android.graphics`
  （116）、`android.media`（115）、`android.widget`（101）、`android.app`
  （97）、`android.text`（73）、`android.content`（71）、`android.os`
  （65）、`android.net`（62）、`android.hardware`（61）。
- 按 `startup_freq` 排序，class 层面仍为 MISS 的高频项包括：
  `android.widget.Spinner`（86）、`android.view.inputmethod.EditorInfo`
  （71）、`android.transition.Transition`（69）、
  `android.widget.OverScroller`（67）、`android.media.session.MediaSession`
  （54）、`android.widget.Scroller`（50）、
  `android.content.pm.ResolveInfo`（49）、`android.util.Xml`（34）。这些是
  静态启动闭包中的候选后续缺口，未经设备运行确认。

口径注意：

- 这是静态引用需求，不等于所有类都会在启动时加载；包含大量可选依赖和
  平台组件。
- 静态报告只扫 `android.*`，不包含本次实际缺失的 `org.xmlpull.v1`、部分
  `javax.*`、Java AWT 和厂商类；需要扩展扫描范围。
- 报告中的 `covered=lib` 不能直接当作运行时可用。例如此前
  `android.preference.PreferenceManager` 被标为 lib，但运行中实际缺失；
  需要以 boot 类存在性和设备实际解析为准，并重跑报告。
- 成员缺口没有按继承/接口链解析：例如 `android.view.ViewGroup.getContext(0)`
  被标为 MISS，而父类 `android.view.View.getContext(0)` 是 Y；`TextView` 的
  同名成员也被标为 MISS。这说明 9478 个成员缺口包含继承方法造成的误报，
  只能当上界，不能直接当成精确的缺 API 清单。
- 覆盖标记只说明类在某层可用或不可用，不说明方法已有实现。例如
  `PackageManager` 类在 boot 中，`getXml` 却是返回 null 的 stub；这类
  “类存在但方法为空实现”的缺口不会被现有类覆盖统计捕获。

### 9.6 G4：设备运行尚未覆盖的后续阶段

当前考卷 fail-stop，停在 `provider[6].attachInfo`，以下阶段尚未在真实知乎上
验证：

- `provider[7]`–`provider[35]` 的 create / attachInfo / onCreate。
- `Application.onCreate`、Application 级初始化任务和后台线程。
- Service、BroadcastReceiver、content provider 查询。
- Launcher Activity 创建、`setContentView`、Window/Dialog、输入和渲染。
- UI 交互、网络、数据库、WebView、媒体、系统服务调用。
- 应用内 Kotlin 协程/线程池在大量 Java OS 线程下的行为；这些应在 OS 线程
  改造后重新验证。

manifest 中已经注册了 36 个 provider 和 303 个 Activity（设备考卷的
ActivityInfo registry 行），当前没有验证到任何 Activity 的启动。

修完 FileProvider 后的下一个缺口不应预先假设；应以新一次考卷的生命周期
阶段序列为准。

### 9.7 G5：Guest Native 尚未覆盖的既有缺口

已在 [Guest Native 运行时](guest-native-runtime.md) 第 3 节详细记录：

- A64 JIT/解码：x28 作为真实 GPR 操作数、FP-to-GPR 转换语义、部分系统寄存器
  与非白名单向量 FP、完整异常帧重建、共享运行时边界的原子/独占操作。
- Guest ABI：32 位 Guest ELF 不支持；x86_64 Guest 默认拒绝，宿主兼容后端
  仅在显式开启时可用。
- syscall/Bionic/平台库：未识别 syscall 返回 `ENOSYS`；Bionic 符号注册面和
  逐符号处理仍低；含 `/` 的 `DT_NEEDED` 被拒绝；平台库清单仍是静态列表。
- JNI：四套主机测试已通过，但完整逐槽位语义矩阵、weak global 清理时序、
  设备端跨线程 Attach/Detach 等仍需补齐。
- 设备 ABI audit 和不同 API/ABI 的回归需要持续更新。

### 9.8 G6：验证/报告口径缺口

- **考卷 `RESULT` 口径容易误导**：当前报告在
  `provider[6].attachInfo` 仍为 FAIL 时，底部 `RESULT` 仍显示
  `PASS (attachBaseContext)`，因为该判据只表示进入了 `attachBaseContext`。
  应以 `stop point` 和失败阶段作为最终结论，或修正 verdict 计算。
- **静态需求报告需要刷新**：`PreferenceManager` 等 boot 库变化、缺失类和
  `org.xmlpull` 等非 `android.*` 包应重新统计；`bridge-demand` 的设备结果
  和静态报告应保持区分。
- **考卷 fail-stop**：一次运行只报告第一处失败，修复后必须继续重跑，不能
  把当前缺口清单当作完整缺口。

### 9.9 G7：回归脚本与测试覆盖缺口

- `settings.gradle.kts` 当前只有 `:runtime-lib`，但 `tools/` 中仍有 **23 个**
  `*.sh` 实际引用已经删除的 `runtime-libs` 模块/路径，不能直接运行（另有
  1 个只在注释中提到旧名称）。包括：
  `resource_tests.sh`、`provider_info_tests.sh`、`lifecycle_tests.sh`、
  `exam_tests.sh`、`apk_run_tests.sh` 等。
- `resource_tests.sh` 的 fixture 明确覆盖
  `resolveContentProvider → loadXmlMetaData → Resources.getXml → XmlBlock$Parser`
  这条 FileProvider 资源链，但脚本因旧模块路径无法运行。`PackageManager.getXml`
  返回 null 的空实现没有被现有可运行回归捕获，和这个问题直接相关。
- 因此需要先把这些脚本迁移到当前的 `runtime-lib` 构建产物（boot APK/JAR），
  对确实已废弃的脚本做删除/归档标记，再把 resource、provider、lifecycle
  资源链测试纳入常规回归。
- 目前主机上能通过的 native/JNI/线程测试不能替代这些 framework 资源链测试。
- 设备验证目前只覆盖 API 35 的 `arm64-v8a` AVD（2 GB RAM）；没有真机、其他
  API/ABI 的回归，也没有可外推的启动性能/内存基线，AVD 上还存在 swap 和
  耗时波动。

### 9.10 本轮修复进展（2026-12-16）

**已完成 / 已关闭**

- **线程模型（第 1–8 节）**：已落地「一个 guest Java 线程 = 一个宿主 OS 线程」
  的 OS 线程运行时与 monitor/wait/notify/park/join/GC STW/线程生命周期；
  主改造在 commit `8133c0e`，类初始化死锁修复（父类先初始化 + 全局 `<clinit>`
  执行闸）在 `class_linker.{h,cc}`。设备 `runtime_completion_tests.sh` 稳定
  输出 `SUMMARY pass=25 gap=1 fail=50`，`largeapp.coroutines` 为 PASS；
  宿主 `concurrency_matrix_tests.sh`、`thread_wait_tests.sh`、`gc_auto_tests.sh`、
  `jni_tests.sh` / `jni_deep_tests.sh` / `jni_full_tests.sh` 通过。
- **G0（已关闭）**：`PackageManager.getXml` / `getText` 已接入 native intrinsic
  （`framework_resources_theme.cc`、`framework_builtins.cc`），按
  `appInfo.sourceDir` 或上下文 ApplicationInfo 定位资源表并复用
  `Resources.getXml`；`ProviderInfo.loadXmlMetaData -> pm.getXml ->
  FileProvider.parsePathStrategy` 资源链在宿主 `resource_tests.sh` 全链路
  通过（包含 meta-data 类型/资源 ID 观测与 XmlBlock parser 消费）。
- **G1（主体已关闭）**：
  - 补齐 XML API 栈：`org.xmlpull.v1.*`（含 `XmlPullParserException`、
    `XmlPullParserFactory`、`XmlSerializer`）、KXml parser/serializer、
    `android.util.Xml`、`org.xml.sax.*`、`org.w3c.dom.*` + Harmony DOM 实现、
    `javax.xml.parsers.*`、`javax.xml.transform.*`、`javax.xml.namespace.*`。
  - `XmlResourceParser` 改为继承标准 `XmlPullParser` / `AttributeSet`，
    `XmlBlock$Parser` 补齐标准接口方法。
  - `WebView.setDataDirectorySuffix(String)` 已补实现（另补
    `getDataDirectorySuffix()`）。
  - `api_matrix_tests.sh` 新增 `checkXmlStack`，PullParser / SAX / DOM /
    Transformer 全链路通过；`PackageManager.getText` 已接通。
  - 仍待后续：`PackageManager.hasSystemFeature` / `resolveActivity` /
    `getLaunchIntentForPackage` 等查询语义仍需结合目标 APK 调用面继续审计。
- **G7（主体已关闭）**：
  - 新增 `tools/build_runtime_dex.sh`，从当前 `:runtime-lib` 构建链生成单一
    boot dex 与 `runtime-classes` 快照（兼容旧脚本的 `runtime-libs/build`
    输出路径），不再调用已删除的 `:runtime-libs:build`。
  - 23 个引用旧模块的脚本已迁移到新构建脚本；同时修复 host boot dex 只提取
    多 dex 中 `classes.dex` 导致 `android.graphics.Color` 缺失的问题。
  - `resource_tests.sh`、`provider_info_tests.sh`、`lifecycle_tests.sh`
    均恢复 `ALL PASS`（lifecycle 修复包括 Context 无 ApplicationInfo 时的
    空壳 Resources 回落，以及 LifecycleDriver 进入 guest 线程运行时）。
  - 仍待后续：`methodhandles_tests.sh` 的 fixture 在使用完整
    `runtime-classes` 时存在 `MethodType.methodType` 重载歧义，需要对齐
    fixture 或裁剪快照（不影响上述资源/生命周期回归）。

**后续补充进展（继续处理 G1/G3 与设备探针）**

- 补齐平台/框架常用面并验证通过：`android.os.SystemProperties`、
  `android.util.LruCache`（自建 LRU 链表，避免 runtime-lib 的最小
  `LinkedHashMap` 不维护访问序）、`java8.util.concurrent.CompletableFuture`
  + `AsynchronousCompletionTask`、`android.media` 的
  `PlaybackState`/`MediaDescription`/`Rating`/`MediaMetadata`、`android.media.session`
  的 `MediaSession`/`MediaController`、`android.app.RemoteInput`/`Person`、
  `android.transition.Transition`/`TransitionSet`/`TransitionValues`。
- `WebView` 补齐数据目录 suffix 一次性校验、destroy 幂等与 destroy 后 loadUrl
  拒绝；`InputMethodManager` + `EditorInfo` 接入 Context 服务查询并桥接
  `VmHostWindowInsets.showIme/hideIme`。
- 服务/Binder 面：新增 `ServiceConnection`、`IInterface`、`RemoteException`、
  `Binder`（本地 in-process transact、linkToDeath、权限查询）；`Service` 的
  stopSelf/stopSelfResult/startForeground/stopForeground/isForeground 接到
  `VmService` native seam（C++ 侧修正 `stopSelfResult`/`stopSelf`/`stopForeground`
  参数签名）。
- 修复宿主 UI 桥接未启动：`HostUiBridge.install` 调用 `HostObjectBridge.start()`，
  打通系统栏与 IME 请求到宿主应用/计数。
- 设备 `runtime_completion_tests.sh` 从 `pass=25 fail=50` 提升到
  `pass=40 gap=1 fail=35`；`platform.*`、`ui.system_bars_*`、`ui.ime_*`、
  `ui.webview_lifecycle`、`service.bind/unbind/stopSelf/foreground` 均 PASS。
  剩余 35 个 FAIL 除 `graphics.egl_window_surface_readback` 偶发波动外，均为
  `a64.*`/`jni.*`/`native.*`/`elf.*` 的 Guest Native 缺口（见 G5），不属于
  本轮平台 API 面。

**后续优先级（按第 10 节继续）**

- G1 剩余 PackageManager 查询 API 语义（hasSystemFeature / resolveActivity /
  getLaunchIntentForPackage 等）。
- G2/G3：在可启动 HTTP/完整启动链后重跑需求报告，并扩展静态扫描范围
  （`org.xmlpull`、`javax.*`、AWT/厂商类），按设备实际解析补充高频缺口。
- G4/G5/G6：按设备生命周期阶段和 Guest Native 文档继续推进。

## 10. 缺口修复优先级

1. **G0（已完成）**：`PackageManager.getXml` / `getText` 与
   `loadXmlMetaData` 资源链已接线，宿主 resource 回归通过。
2. **G1（主体已完成，平台/服务面大幅补齐）**：XML API 栈、`XmlResourceParser`
   标准接口、`WebView` 生命周期、`SystemProperties`/`LruCache`/媒体与通知模型/
   Transition/IME/Service+Binder 已补齐；剩余 PackageManager 查询方法语义
   待继续处理。
3. **G7（主体已完成）**：旧 `runtime-libs` 脚本已迁移到
   `tools/build_runtime_dex.sh`；resource/provider/lifecycle 回归恢复；
   `methodhandles_tests.sh` fixture 重载歧义待收尾。
4. **G2/G3**：获取完整启动链后，按使用频率刷新静态需求和动态缺失类
   （下一步继续）。
5. **G5**：Guest Native 缺口按 [Guest Native 运行时](guest-native-runtime.md)
   的后续顺序推进。
6. 线程模型改造（已完成，见第 1–8 节及 9.10）。
