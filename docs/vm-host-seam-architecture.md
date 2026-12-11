# VM DEX / VM-Host Seam 架构

> 状态：**LOCKED**
>
> 版本：1.5
>
> 日期：2026-12-11
>
> 1.1 修订：将 `VmAtomic/VmFence/VmMutex/VmCondVar/VmSharedMutex/
> VmTimerQueue/CarrierThreadHandle` 锁定到 `java.lang`，明确禁止
> 继续作为 `android.os` API 暴露。
>
> 1.2 修订：上述 facade 已迁移到 `java.lang`；`VmViewHost` 和
> `VmHostView` 已切换为 runtime DEX Java owner + intrinsic binding，C++ 不再
> 创建同名 facade 类。
>
> 1.3 修订：锁定宿主反射类边界。JDK/Android SDK 中不需要 Guest 调度身份的
> 类不得在 `runtime-lib` 复制实现；由 `BridgeClassResolver` 反射宿主类元数据，
> 调用转发到宿主真实对象。
>
> 1.4 修订：取消 `java-base` 源码根和独立层。全部 Guest Java 统一位于
> `runtime-lib/src/main/java`；其中 `java/**` 由专用
> `compileGuestJavaCore` 任务执行 `--patch-module java.base`，普通 Android
> Java 源继续由 AGP 编译。
>
> 1.5 修订：撤销 JUC 宿主执行。Java Thread、monitor、AQS、锁、同步器、
> 阻塞队列、原子类和内存序语义必须由 Guest DEX owner 在 VM 中解释执行；
> 宿主只提供 OS/CPU 机器后端。
>
> 适用范围：`runtime-lib`、DEX VM、`runtime_lib` native primitives、
> Host JNI contract、宿主 Android Java bridge。

## 0. 文档效力

本文是 VM DEX 与宿主能力分层的锁定架构。实现与本文冲突时，以本文为准。

本文使用以下规范词：

- **MUST**：必须遵守，不允许实现自行选择其他形式。
- **MUST NOT**：禁止出现。
- **MAY**：只有在本架构明确允许的边界内才能出现。
- **BOOTSTRAP EXCEPTION**：仅限 VM 启动前必须存在的根类型，不允许扩大解释。

修改本文中的锁项，必须同时提交明确的架构修订记录并升级版本；普通功能开发
不能自行改变分层。

## 1. 锁定结论

VM DEX 实现统一采用以下形式：

```text
Guest Java 公共类
    -> 持有公开状态、参数校验、生命周期和组合语义
    -> 调用窄 Vm*Host / VmHost* Java facade
    -> 由 BindWellKnownNatives 绑定 descriptor + signature
    -> C++ VM backend 或 Host JNI backend
```

锁定规则：

1. 公开 Java/Android API 的 owner **MUST** 是 `runtime-lib` Guest Java。
2. VM 或宿主能力 **MUST** 通过窄 `Vm*Host` facade 暴露。
3. facade native 方法 **MUST** 在类加载时按描述符和完整签名绑定。
4. C++ **MUST NOT** 复制公开 Java 状态机。
5. C++ **MUST NOT** 解析公开 Java 类的字段来实现 API 语义。
6. VM **MUST NOT** 直接解析 Android SDK/JDK 的字段或方法并模拟对象状态。
7. 同一个公开描述符 **MUST NOT** 同时由 C++ builtin 和 runtime DEX 持有。
8. 真实 Android SDK 对象 **MUST** 只在宿主 Java 层创建和操作。
9. 跨 seam 的宿主对象 **MUST** 使用 opaque handle，不得暴露宿主对象地址。
10. 未实现的语义 **MUST** 显式失败，不能静默回退到宿主 ART/JVM。

## 2. 分层模型

```text
+--------------------------------------------------------------+
| Guest Java Public API                                        |
| View / TextView / Thread / ThreadGroup / LockSupport / ...   |
|                                                              |
| - public/protected fields                                    |
| - argument validation                                        |
| - Java lifecycle and composition                             |
| - listener and callback ownership                            |
+-----------------------------+--------------------------------+
                              |
                              | static native methods
                              v
+--------------------------------------------------------------+
| Narrow Seam Facade                                           |
| VmViewHost / VmHostView / VmThreadHost / VmMutex / ...       |
|                                                              |
| - no public state                                            |
| - no duplicate business logic                                |
| - guest object refs, primitive values, opaque long handles   |
+-----------------------------+--------------------------------+
                              |
                              | BindWellKnownNatives
                              v
+--------------------------------------------------------------+
| Registry and Binding                                         |
| builtins.cc                                                  |
|                                                              |
| - descriptor + method name + params + return type            |
| - exact native_fn binding                                    |
| - no class skeleton unless BOOTSTRAP EXCEPTION               |
+-----------------------------+--------------------------------+
                              |
              +---------------+----------------+
              |                                |
              v                                v
+---------------------------+       +---------------------------+
| VM Backend                |       | Host Backend              |
| framework_view / render   |       | runtime_contract JNI      |
| coroutine / memory / gc   |       | HostUiBridge.java         |
| runtime_lib/*             |       | real Android SDK objects  |
+---------------------------+       +---------------------------+
```

## 3. 代码落位

架构固定为以下位置：

```text
runtime-lib/src/main/java/
  java/io/File.java
  java/io/VmFileHost.java
  java/lang/Thread.java
  java/lang/ThreadGroup.java
  java/lang/ThreadLocal.java
  java/lang/Runnable.java
  java/lang/AutoCloseable.java
  java/lang/IllegalThreadStateException.java
  java/lang/StackTraceElement.java
  java/lang/VmThreadHost.java
  java/lang/VmMonitorHost.java
  java/lang/VmAtomic.java
  java/lang/VmFence.java
  java/lang/VmMutex.java
  java/lang/VmCondVar.java
  java/lang/VmSharedMutex.java
  java/lang/VmTimerQueue.java
  java/lang/CarrierThreadHandle.java
  android/view/View.java
  android/view/VmViewHost.java
  android/view/VmHostView.java

app/src/main/cpp/core/
  builtins.cc
  builtins_thread.cc
  builtins_runtime_primitives.cc
  framework_view*.cc
  framework_window_host.cc

app/src/main/cpp/runtime_lib/
  atomic.h
  fence.h
  mutex.h
  condition_variable.h
  shared_mutex.h
  timer_queue.h
  carrier_thread.h

app/src/main/cpp/contract/host_jni/
  runtime_contract.cpp
  ui_bridge_jni.cc

app/src/main/java/com/dexvm/host/
  platform/HostClassResolver.java
  platform/HostObjectBridge.java
  platform/HostUiBridge.java
  scene/GuestSceneView.java
```

职责约束：

- `runtime-lib` Java **MUST** 是窄 `Vm*Host` facade 及其 Guest owner 的最小
  实现闭包。允许入 lib 的只有以下两类：
  1. 直接声明或调用窄 `Vm*Host` facade 的 Guest Java owner；
  2. 上述 owner 或 facade 在签名、字段、状态、生命周期和异常传播中必需的
     支撑类型，例如专用状态对象、枚举、异常、集合和线程身份类型。
- 支撑类型 **MUST** 由窄 facade 的实现需求证明其存在。仅因“普通 Java 程序
  也可能用到”“便于复制 JDK/SDK 实现”或“减少一次宿主调用”不能进入
  `runtime-lib`。
- 普通 JDK/Android SDK 类 **MUST** 通过宿主反射加载；即使某个 lib owner
  引用了它，也以 host-backed class/handle 接入，不能在 lib 新增同名副本。
- `runtime_lib` C++ **MUST** 只实现执行机原语。
- `core/builtins*.cc` **MUST** 只做注册、精确绑定和窄 intrinsic 实现。
- `contract/host_jni` **MUST** 只做 JNI、handle 和宿主命令路由。
- 宿主 Java **MUST** 按职责拆分：`HostObjectBridge` 只做通用对象反射/
  handle，`HostUiBridge` 只做真实 Android UI 和 main-thread 投递。

### 3.1 Guest Java 统一源码树

全部 Guest Java **MUST** 放在同一个源码根：

```text
runtime-lib/src/main/java/
  java/...
  android/...
```

禁止再创建 `runtime-lib/src/main/java-base`、第二套 Java 源码根或独立
`java-base` 层。`java/**` 与 `android/**` 是同一源码树中的两个 package
域，不是两个模块。

构建时，AGP 普通 Java task **MUST** 排除 `java/**`；专用
`compileGuestJavaCore` task **MUST** 只选择 `java/**`，并使用：

```text
--patch-module java.base=runtime-lib/src/main/java
```

生成的 `guest-java-core.jar` 作为 runtime-lib Java 编译依赖，最终与
Android Guest Java 一起进入同一个 Guest DEX。该编译任务只解决 JDK
模块封装，不构成新的运行层或 owner。

VM internal facade **MUST** 放在：

```text
runtime-lib/src/main/java/java/lang/
```

锁定类型：

```text
java.lang.VmAtomic
java.lang.VmFence
java.lang.VmMutex
java.lang.VmCondVar
java.lang.VmSharedMutex
java.lang.VmTimerQueue
java.lang.CarrierThreadHandle
```

对应 DEX 描述符：

```text
Ljava/lang/VmAtomic;
Ljava/lang/VmFence;
Ljava/lang/VmMutex;
Ljava/lang/VmCondVar;
Ljava/lang/VmSharedMutex;
Ljava/lang/VmTimerQueue;
Ljava/lang/CarrierThreadHandle;
```

这些类型 **MUST NOT** 再放入 `android.os`。它们不是 Android 公共 API，
而是 VM 启动和 Java 执行机内部 facade。禁止保留
`android.os.VmAtomic` 或 `android.os.VmMutex` 等兼容别名，避免出现两个
同名语义 owner。

Android-facing seam 继续留在 `runtime-lib/src/main/java/android/...`：

```text
android.view.VmViewHost
android.view.VmHostView
```

线程 facade 的必要支撑闭包固定为：

```text
java.lang.Runnable
java.lang.AutoCloseable
java.lang.IllegalThreadStateException
java.lang.StackTraceElement
```

`Runnable` 是 Thread/HandlerThread/Carrier callback 的 Guest 身份载体；
`AutoCloseable` 是 VM primitive handle 的 Java 生命周期契约；
`IllegalThreadStateException` 是 Thread 生命周期可观察语义；
`StackTraceElement` 是 VM 生成线程/异常栈快照的返回值类型。它们不包含 VM
执行状态或宿主对象状态，只补足 facade 的最小 Java 类型闭包。

## 4. 三种合法调用路径

### 4.1 纯 Guest Java

无需 VM/宿主能力的逻辑必须直接留在 Java：

```text
View.setVisibility
ThreadGroup.parentOf
ThreadLocal.get
VmAtomic.compareAndSet 参数/关闭状态校验
```

禁止为了“统一”给纯 Java 逻辑增加无意义 native 转发。

### 4.2 VM seam

依赖 VM 执行机状态的路径：

```text
Thread.start
    -> VmThreadHost.start(Thread)
    -> GuestTask spawn

LockSupport.park
    -> VmParkHost.park
    -> GuestTask park/wake

View.requestLayout
    -> VmViewHost.requestLayout(View)
    -> VM view traversal
```

VM seam 的输入 **MUST** 是 Guest 对象引用、基础值或 opaque handle。
backend **MUST NOT** 通过 Java 字段偏移读取公开状态。

### 4.3 Guest-owned Java concurrency

Java Thread、monitor、AQS、锁、Condition、同步器、阻塞队列、原子类和
内存序语义 **MUST** 作为 Guest DEX owner 由 VM 解释执行：

```text
Guest ReentrantLock / Condition / BlockingQueue / Atomic*
    -> VM monitor / LockSupport / VmAtomic / VmFence
    -> GuestTask Scheduler
    -> Carrier OS Thread
```

锁定规则：

- `java.util.concurrent`、`java.util.concurrent.locks`、
  `java.util.concurrent.atomic` 和相关 AQS 类 **MUST NOT** 通过
  `HostClassResolver` 在宿主 ART 上执行方法。
- 禁止 `guest_host_agent`、逐线程宿主反射 agent 或 `Vm*Host` 逐类 facade。
- 并发类可以直接组合 VM-owned monitor、`LockSupport`、
  `VmAtomic/VmFence/VmMutex/VmCondVar`，但不得建立第二套 Java 可见状态。
- 宿主只提供 futex/condvar、CAS/fence、OS 线程创建和真实 SDK I/O 等机器
  后端，不提供 Java 并发状态机。

### 4.4 Host-reflected non-concurrent Java/SDK class

不涉及线程身份、并发语义和 VM 调度状态，且宿主已有实现的普通 JDK/Android
SDK 数据类可以走：

```text
Guest DEX reference
    -> ClassLinker::FindClassImpl
    -> BridgeClassResolver
    -> HostClassResolver.describeClassMethods/Fields
    -> host-backed VClass
    -> HostObjectBridge
    -> Guest call routed to real host Java object
```

锁定规则：

- 普通集合、数据对象和无并发副作用的 SDK 类型可按完整 descriptor 反射。
- 任何进入 `java.util.concurrent*` 的 descriptor **MUST** 在此路径显式拒绝，
  由 Guest DEX owner 处理。
- 类、方法和字段按完整 descriptor/signature 反射；禁止按名称猜测成员。
- Guest 只持有 host object handle；对象状态在宿主 Java 中。
- 反射失败的类 **MUST** 明确抛 `ClassNotFoundException`/链接错误，
  不得回退到本地简化实现。
- Guest 构造器、实例方法、静态方法、实例字段和静态字段均按完整 descriptor
  路由到同一个 host object handle；不得把不可见的宿主对象地址写回 Guest。
- 普通反射调用 **MUST NOT** 借用宿主 UI main thread。只有真实 SDK View
  和主线程限定的 Android API 才能投递到宿主 main thread。
- 可能长期阻塞的宿主 API **MUST** 显式进入 native blocking handoff；JUC
  阻塞等待不得由宿主方法承接。
- host callback 返回 Guest 前 **MUST** 完成 handle/value 解码、异常映射和
  Safepoint 检查；Guest 引用不得进入宿主长期容器。

只有下列情况保留 Guest Java owner：

- 状态必须绑定 GuestThread/GuestTask，例如 `Thread`、`ThreadGroup`、
  `ThreadLocal`、`HandlerThread`；
- 需要调用窄 VM facade，例如 `VmThreadHost/VmMonitorHost/VmParkHost`；
- 宿主实现无法表达 VM 自身语义，或会错误绑定宿主 ART 线程身份。

### 4.5 Host seam

依赖真实 Android SDK 对象的路径：

```text
Guest View
    -> VmHostView.bind(View)
    -> C++ Guest View* <-> int64 host handle
    -> HostUiBridge.createView(className)
    -> real android.view.View on host main thread
```

Host seam 锁定规则：

- Guest View 的公开字段和逻辑仍在 `View.java`。
- C++ **MUST** 只维护 Guest 对象身份和 host handle 映射。
- 真实 SDK 类查找、构造、方法调用 **MUST** 在宿主 Java 完成。
- host handle **MUST** 是进程内 opaque `long`，不得是 `jobject` 或裸指针。
- host Java **MUST** 在 main thread 操作真实 View。

## 5. 绑定规则

### 5.1 绑定键

一个 native 方法只有同时满足以下条件才能绑定：

```text
class descriptor
+ method name
+ exact param descriptors
+ exact return descriptor
+ native access flag
```

禁止仅按方法名或参数数量绑定。

### 5.2 类加载时绑定

`BindWellKnownNatives(VClass*)` 是普通 Guest Java native 方法的统一入口。

runtime DEX 类加载后：

1. 查找精确 native 方法；
2. 验证签名；
3. 写入 `native_fn`；
4. 不允许保留未绑定的生产 native 方法。

设备运行前必须通过静态审计：

```text
DEX native method count == intrinsic binding count
```

### 5.3 `MakeClass` 限制

普通公开 API **MUST NOT** 使用 C++ `MakeClass` 创建完整类。

只有 BOOTSTRAP EXCEPTION 可以使用 `MakeClass`。当前允许类别：

- `Object`、`Class`、`String`、`Throwable` 等 VM 根类型；
- VM 链接、异常和反射启动所必需的类型；
- 在 runtime DEX 尚不能链接前就必须存在的执行机 mirror 类型；
- `Unsafe`、`Reference` 等与 GC、对象布局强绑定的类型。

新增 BOOTSTRAP EXCEPTION **MUST** 在 `builtin_classes.def` 中保留明确项，
并说明为何不能成为普通 Guest Java 类。

## 6. Java 状态与 C++ 状态边界

### 6.1 必须归 Guest Java

- name、priority、state、listener、visibility、layout params；
- 参数范围、null 检查、异常类型和异常时机；
- Java 生命周期状态迁移；
- callback 组合与分发顺序；
- `ThreadLocalMap`、`ThreadGroup` 父子关系；
- `VmAtomic` facade 的 open/closed 状态；
- `VmTimerQueue` 的 Java 参数和输出数组校验。

### 6.2 必须归 Native

- GuestTask、Carrier、Processor、RunQueue；
- monitor owner、重入计数、entry/wait waiter；
- park permit 和 scheduler wake；
- Heap、GC、Safepoint、类链接；
- JNIEnv、handle table、native ABI；
- syscall、FD、VFS、ELF、signal；
- `VmAtomic<V>`、`VmMutex`、`VmTimerQueue` 的真实后端；
- host handle 表和 Guest identity 映射。

### 6.3 禁止字段解析

C++ 处理普通公开 API 时 **MUST NOT** 执行：

```cpp
FindInstField(thread->klass, "started")
field_data()[offset]
```

需要该值的正确方式：

```text
Java Thread 把 started/daemon 作为 seam 参数传给 VmThreadHost
```

需要返回值的正确方式：

```text
native seam 返回 int/long/boolean 或 Guest 对象引用
Java 自己更新字段
```

字段名解析仅允许用于 BOOTSTRAP EXCEPTION 的内部布局，不允许用于普通
Thread、View、Mutex、Timer 等公开 owner。

## 7. Handle 与生命周期

### 7.1 Handle 契约

- handle 类型固定为 64-bit integer。
- `0` 保留为无效/closed handle。
- handle 对 Guest Java 不透明。
- handle 不跨 Guest App process、不持久化、不跨重启复用。
- Java close **MUST** 幂等；close 后方法调用 **MUST** 抛
  `IllegalStateException`。
- close 与并发方法调用的互斥由 Java facade 和 backend 共同保证。

### 7.2 Guest 对象引用

native side table 持有 Guest 对象引用时，必须满足以下之一：

- 将对象登记为 GC root；
- 使用 `Heap::Pin`；
- 在安全点前可证明对象仍由当前 Java 栈或 handle table 持有。

只保存 `ObjHeader*` 而没有 root/pin **MUST NOT** 被认为可保活。

### 7.3 Host 对象

- Guest 只看到 handle。
- C++ 只维护必要映射。
- Host Java 维护 `handle -> real SDK object`。
- host object 释放后，任何 Guest 调用都不得再进入旧 handle。
- Host callback 不得直接把宿主对象地址传给 Guest。

## 8. 异常、并发和线程

### 8.1 异常

- 公开参数校验在 Java 完成。
- backend 错误 **MUST** 映射为明确 VM 异常。
- 不允许把内部错误静默转换为成功。
- 未支持能力使用 `UnsupportedOperationException` 或更精确的 Java 异常。
- Host Java 异常必须经过 JNI contract 转回 Guest 异常，不能泄漏宿主 JNI
  pending exception。

### 8.2 内存序

跨执行流状态必须通过 VM-owned 原语表达：

- `VmAtomic<T>`；
- `VmFence`；
- `VmMutex`；
- `VmCondVar`；
- `VmSharedMutex`；
- `VmTimerQueue`。

不得依赖普通 C++ 字段或宿主容器的偶然同步行为表达 Java happens-before。

### 8.3 Host 线程

- 真实 Android View 操作 **MUST** 在宿主 main thread。
- 阻塞 native 调用 **MUST NOT** 占用 host UI main thread。
- Guest Java Thread 身份由 GuestTask 决定，不由 host pthread 决定。
- JNI Attach/Detach 线程必须建立明确的 Guest/JNI 身份。

## 9. HostView 锁定模型

当前 UI 采用两种后端，职责固定：

```text
普通 Guest View tree
    -> C++ snapshot / ScenePatch
    -> GuestSceneView
    -> generic Canvas rendering

需要真实平台能力的 proxy node
    -> VmHostView
    -> opaque host handle
    -> HostUiBridge
    -> real Android View
```

### 9.1 `View.java`

MUST 持有：

- visibility、enabled、selected、activated；
- layout/measure 状态和 params；
- listener 和 callback；
- 背景、content description、accessibility 属性；
- measure/layout/invalidate 的 Java 组合逻辑。

### 9.2 `VmViewHost`

定位：VM/window/input/traversal seam。

MUST：

- 保持 static native 方法；
- 参数只包含 Guest View 和基础值；
- 由 `BindWellKnownNatives` 绑定；
- Java 类由 runtime DEX 提供；
- C++ 只进入 VM view/window/input 后端。

MUST NOT：

- 在 C++ 中再次 `MakeClass("Landroid/view/VmViewHost;")`；
- 在 facade 内保存公开 View 状态；
- 解析 View Java 字段。

### 9.3 `VmHostView`

定位：真实宿主 View proxy seam。

MUST：

- 只暴露 `bind/setText/getText/release` 等必要宿主操作；
- 使用 Guest View 引用和 opaque handle；
- 由宿主 Java 创建真实 SDK View；
- 在宿主 main thread 执行真实 View 操作；
- 生产路径与诊断路径使用同一个类、同一组 intrinsic 方法。

MUST NOT：

- 在 VM 中反射 `android.view.View`；
- 在 C++ 中保存或解析 SDK 对象字段；
- 用 `VmHostViewReflect` 生产类替代公开的 `VmHostView` owner；
- 为测试单独注册一套同名 facade。

### 9.4 收敛结果

已完成：

- `VmViewHost` 由 runtime DEX Java owner 提供，native 方法由
  `BindVmViewHostMethods` 在 LinkClass 后绑定；
- C++ 不再 `MakeClass("Landroid/view/VmViewHost;")`；
- `VmHostView` 由 runtime DEX Java owner 提供，native 方法由
  `BindVmHostViewMethods` 绑定；
- host 操作只在 `JNI_OnLoad` 安装 `HostUiBridge` backend 后可用；
- host-view 诊断不再注册测试专用同名 facade。

剩余功能项：

- `View.java` 尚未把所有需要真实宿主能力的 proxy 节点统一路由到
  `VmHostView`；这是 proxy 覆盖范围问题，不是 facade owner 违规。

目标状态：

```text
runtime DEX owns VmViewHost / VmHostView Java classes
BindWellKnownNatives binds native methods after LinkClass
C++ contains no duplicate facade VClass
```

## 10. Thread 与并发 facade 锁定模型

### 10.1 Thread

- `Thread`、`ThreadGroup`、`Thread.State`、UEH、`ThreadDeath` 由 Guest Java
  持有。
- name、priority、group、daemon、started、context class loader、ThreadLocal
  和 UEH 由 Java 持有。
- `ThreadLocalRandom` 的随机槽由 Java 读写，C++ 不解析字段。
- `LockSupport` 的 blocker 由 Java `Thread` 持有，C++ 不解析字段。
- main Thread peer 由 Java factory 创建，C++ 不写 Thread 字段。
- `allThreads` registry 由 Java 维护，C++ 不解析静态数组。
- `VmThreadHost` 只传 Thread peer、boolean、long 和状态结果。

### 10.2 Monitor 和 park

- `VmMonitorHost` 只接 monitor owner/waiter 机制。
- `VmParkHost` 只接 GuestTask park/wake。
- `Object.wait/notify` 是 bootstrap 根类型的窄调用面。
- `Unsafe.park/unpark` 是执行机低层面。
- 不允许在 facade 或 C++ 中建立第二套 Java 可观察 wait 状态。

### 10.3 Runtime primitives

- `VmAtomic`、`VmMutex`、`VmCondVar`、`VmSharedMutex`、`VmTimerQueue`、
  `CarrierThreadHandle` 的 Java facade 类由统一 runtime-lib Java 源码树提供。
- native 方法由 `BindWellKnownNatives` 绑定。
- C++ 只接收 opaque handle 和基础值。
- `VmAtomic` 持有 Guest 引用时必须 root/pin。
- `CarrierThreadHandle.start(Runnable)` 在 GMP handoff 完成前 **MUST** 抛
  `UnsupportedOperationException`。

## 11. Callback 规则

Java -> native -> Java callback 必须保持：

- 原 GuestTask；
- 原 `Thread.currentThread()`；
- 原 monitor owner；
- 原 JNI local frame；
- 原 exception pending 状态。

Host -> Guest callback 必须：

- 进入明确 GuestTask；
- 通过 native contract 投递；
- 不直接在宿主 JNI thread 上执行 DEX；
- 不跨 handle 释放后继续回调。

## 12. 禁止清单

以下实现方式 **MUST NOT** 进入代码：

1. C++ 注册完整公开 Android/JDK 类并复制 Java 状态机。
2. 同一公开 descriptor 同时存在于 `builtin_classes.def` 和 runtime DEX。
3. C++ 按字段名或字段偏移读取普通公开 Java 类。
4. VM 反射真实 Android SDK 对象。
5. Host Java 直接持有 Guest `ObjHeader*`。
6. Guest Java 直接持有 host `jobject` 或裸指针。
7. 未绑定 native 方法留到运行期才抛 `UnsatisfiedLinkError`。
8. 用测试专用同名类掩盖生产 owner 缺失。
9. 静默回退到宿主 ART/JVM 实现。
10. 为失败能力伪造成功状态。

## 13. 验收门禁

每个 seam 迁移必须同时通过以下门禁。

### 13.1 Owner

- 公开类只有一个 Java owner；
- VM internal facade 位于 `runtime-lib/src/main/java/java/lang`；
- `android.os` 不保留 VM internal facade；
- 对应 descriptor 不在 builtin manifest；
- C++ 没有同名 `MakeClass`。

### 13.2 Binding

- DEX 中每个生产 native 方法都有精确 binding；
- 参数和返回描述符完全匹配；
- DEX native 数量与绑定表数量一致。

### 13.3 Field independence

- C++ 普通 API 路径没有 `FindInstField`/字段偏移访问；
- Java 状态通过 seam 参数或 getter/setter 传递；
- D8 重排字段不影响 native 行为。

### 13.4 Lifecycle

- close/release 幂等；
- close 后调用明确失败；
- native-held Guest 引用正确 root/pin；
- host handle 不泄漏、不复用旧对象。

### 13.5 Platform

- arm64-v8a 构建通过；
- x86_64 构建通过；
- guest APK 构建通过；
- DEX class/native audit 通过；
- Thread、HostView、JNI、GC 和 UI smoke 通过。

## 14. 架构决策记录

| ID | 决策 | 状态 |
| --- | --- | --- |
| VMH-001 | 公开语义归 Guest Java | LOCKED |
| VMH-002 | VM/宿主能力只走窄 facade | LOCKED |
| VMH-003 | native 方法按 descriptor + signature 绑定 | LOCKED |
| VMH-004 | 普通 facade 不在 C++ `MakeClass` | LOCKED |
| VMH-005 | 跨 host seam 使用 opaque handle | LOCKED |
| VMH-006 | VM 不解析 Android SDK/JDK 对象 | LOCKED |
| VMH-007 | 禁止 Java/C++ 双 owner | LOCKED |
| VMH-008 | bootstrap 根类型是唯一 `MakeClass` 例外 | LOCKED |
| VMH-009 | 未支持能力显式失败 | LOCKED |
| VMH-010 | HostView 生产与诊断共用同一 facade | LOCKED |
| VMH-011 | VM internal facade 与 Android Guest Java 统一位于 `src/main/java` | LOCKED |
| VMH-012 | 非并发普通 JDK/SDK 数据类可按需由宿主反射加载 | LOCKED |
| VMH-013 | `java/**` 仅由 `compileGuestJavaCore + --patch-module` 编译，不建立 java-base 源码层 | LOCKED |
| VMH-014 | JUC/AQS/锁/同步器/队列/原子类由 VM 解释执行，禁止宿主方法承接 | LOCKED |

## 15. 当前实现快照

已符合本架构：

- Thread 家族 Java owner；
- `VmThreadHost/VmMonitorHost/VmParkHost` binding；
- Thread main peer Java factory；
- Thread 公开状态和 allThreads registry Java owner；
- ThreadLocalRandom 和 park blocker Java owner；
- HandlerThread Looper/tid/lifecycle Java owner；
- 当前和目标 GuestTask 的 `Thread.getStackTrace()` 均按 frame owner 过滤生成；
- `ThreadLocal.withInitial` 和 `LockSupport` blocker 不依赖缺失的
  `java.util.Objects`，由 Thread Java owner 直接校验；
- `Thread.sleep/join(Duration)` 属于平台 Thread 语义；`isVirtual()` 为 false，
  virtual-thread 启动入口显式抛 `UnsupportedOperationException`；
- Thread main peer、`allThreads` registry 和 Java 可观察状态不再由 C++ 字段访问；
- C++ `HT*` HandlerThread helper、固定 Thread 偏移和 `getThreadId` API stub 已删除；
- `MessageQueue.nextBlocking()` 由 Java monitor 等待 GuestTask，入队和 quit 负责 wake；
- 普通非并发 JDK/SDK 数据类可按需走宿主反射；
- JUC/AQS/锁/同步器/队列/原子类由 Guest DEX owner 在 VM 中解释执行，
  `HostClassResolver` 明确拒绝 `java.util.concurrent*`；
- `VmLooper/VmClock` 已从 framework builtin manifest 移出，由 runtime DEX
  Java owner 提供，native 方法统一经 `BindWellKnownNatives` 精确绑定；
- Thread seam 数量固定为 `VmThreadHost=16`、`VmMonitorHost=6`、
  `VmParkHost=2`；
- `VmAtomic/VmFence/VmMutex/VmCondVar/VmSharedMutex/VmTimerQueue/
  CarrierThreadHandle` 已位于 `src/main/java/java/lang` 并完成 intrinsic binding；
- Guest Java 已统一到 `runtime-lib/src/main/java`，不再存在 `java-base`
  源码目录、`android-java-base.jar` 或第二套 Java owner；
- `java.io.File` 不再声明私有 native；公开路径/过滤/结果形态留在 File，
  文件系统 seam 统一收敛到 `java.io.VmFileHost`；
- `VmViewHost/VmHostView` Java owner 与 intrinsic binding；
- C++ `VmViewHost`/测试专用窄类注册已删除。

尚未符合：

- `View.java` 的真实宿主 proxy 节点路由覆盖仍需补齐；
- 其他仍由 C++ 公开类壳承载的 Android API 需要按同一门禁继续迁移。

未完成项是待修复债务，不改变本文锁定方向。

## 16. 修订规则

任何架构变更必须以独立修订记录提交，至少包含：

- 要改变的 LOCKED 决策；
- 无法在当前架构下实现的证据；
- Java/VM/Host 新 owner；
- handle、GC、JNI、线程和异常影响；
- 迁移与回滚策略；
- 双 ABI 和 DEX binding 验收结果。

没有上述记录时，实现 **MUST** 回到本文定义的形式。
