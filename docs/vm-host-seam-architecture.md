# VM DEX / VM-Host Seam 架构

> 状态：**LOCKED**
>
> 版本：1.13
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
> 1.6 修订：facade 命名改为按能力来源（§1.1）。VM 侧能力的门面统一为
> `Vm*`：`VmHostContext`→`VmContext`、`VmHostResources`→`VmResources`，
> 另有 11 个 `VmHost*` 类去 Host；真实宿主对象代理 `VmViewHost` /
> `VmHostView` 保留 Host，并列入 C13 删除。同时合并重复 facade
> `VmHostWindowInsets`/`VmWindowInsets`，补 §9.5 能力面与 §16.1 修订记录。
>
> 1.7 修订：① 执行机门面去 Host：`VmThreadHost`→`VmThread`、
> `VmMonitorHost`→`VmMonitor`、`VmParkHost`→`VmPark`、`VmFileHost`→`VmFile`；
> ② 命名口径细分：纯宿主提供的能力 **MAY** 用 `VmHost*`，VM 提供与混合
> 能力 **MUST** 用 `Vm*`（§1.1）。见 §16.1 REV-1.7。
>
> 1.8 修订：纯宿主提供的能力定为 **MUST** 用 `VmHost*`，7 个纯宿主门面改回
> `VmHost*`：`VmHostFonts`、`VmHostSkiaPath`、`VmHostSensors`、
> `VmHostNotifications`、`VmHostToast`、`VmHostActivity`、
> `VmHostWindowInsets`；VM 侧与混合能力仍用 `Vm*`。见 §16.1 REV-1.8。
>
> 1.9 修订：新增 §9.6 渲染后端与 Canvas 归属——`android.graphics.Canvas`
> owner 归 runtime DEX，HOST 后端经窄 facade `VmCanvas`，另设 HEADLESS
> 虚拟画布；`MakeCanvasClass`（约 47 条 intrinsic）必须与 guest `Canvas.java`
> 同一次改动删除。渲染 seam 只传绘制输入，不传 View 语义状态。
>
> 1.10 修订：删除宿主 View proxy `android.view.VmHostView`（`bind`/`setText`/
> `getText`/`release`，0 生产调用点）及其 C++ 绑定链（§9.3、REV-1.10）；启动
> 探针改为 `view facade removed (guest self-draw)`。
>
> 1.11 修订：`View.java` 的 37 处 `VmViewHost.` 调用全部迁出——25 个状态方法回
> guest Java 字段（`mSelected`/`mActivated`/`mRotation`/`mImportantForAccessibility`/
> `mAccessibilityLiveRegion` 新增），11 个窗口/遍历/调度能力进 `VmContext`；场景
> 导出改调 guest getter（`InvokeVirtualByName`）；`VmViewHost` 已无调用点（§9.2、
> REV-1.11）。
>
> 1.12 修订（**推翻 D2 / §9.1**）：`View` 树的 owner 从 runtime DEX 交还宿主反射——
> 删除 `android/view/View.java`、`ViewGroup.java` 与 `android/widget/LinearLayout`、
> `FrameLayout`（§9.1、§16.1 REV-1.12）。
>
> 1.13 修订：锁定**类供给口径**——lib 是类 owner 的全量目标（理论形态 = 全量
> `android.jar`），体积不可接受的部分经反射借用宿主实现；只有 lib 自身的类加载/
> 链接报错时才需要动 lib，其余一律反射补充；`android.view|widget|androidx` 等
> 参与 View 继承链的前缀禁止回落；VM 所有流程一律按 AOSP 语义执行（§3、§16.1
> REV-1.13）。
>
> 1.14 修订（**推翻 1.13 的反射补充条款**）：桥接只留给**能力**——网络、蓝牙、
> canvas 等经传入的 Context 交给 VM 上下文的能力面，经 lib 窄 facade 的 `native`
> 声明 + C++ 调宿主实现，勉强算桥接；其它类（值类型、异常、集合、框架/UI 类）一律
> 由 lib 供给，不得以宿主反射类 / host-backed handle 接入（§3、§16.1 REV-1.14）。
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
    -> 调用窄 Vm* Java facade（命名按能力来源，见 §1.1）
    -> 由 BindWellKnownNatives 绑定 descriptor + signature
    -> C++ VM backend 或 Host JNI backend
```

锁定规则：

1. 公开 Java/Android API 的 owner **MUST** 是 `runtime-lib` Guest Java。
2. VM 或宿主能力 **MUST** 通过窄 `Vm*` facade 暴露；命名按能力来源（§1.1）。
3. facade native 方法 **MUST** 在类加载时按描述符和完整签名绑定。
4. C++ **MUST NOT** 复制公开 Java 状态机。
5. C++ **MUST NOT** 解析公开 Java 类的字段来实现 API 语义。
6. VM **MUST NOT** 直接解析 Android SDK/JDK 的字段或方法并模拟对象状态。
7. 同一个公开描述符 **MUST NOT** 同时由 C++ builtin 和 runtime DEX 持有。
8. 真实 Android SDK 对象 **MUST** 只在宿主 Java 层创建和操作。
9. 跨 seam 的宿主对象 **MUST** 使用 opaque handle，不得暴露宿主对象地址。
10. 未实现的语义 **MUST** 显式失败，不能静默回退到宿主 ART/JVM。

### 1.1 facade 命名口径

命名按能力的真实来源，不按历史习惯。自 1.6 起：

- **VM 提供的能力**（VM 解析 APK、VM 执行机、VM 侧装配）**MUST** 用 `Vm*`，
  类名里不得出现 `Host`。
- **纯宿主提供的能力**（数据与操作全在宿主：字体栈、通知、传感器、Toast、
  Skia path、Activity 操作、系统栏/IME）**MUST** 用 `VmHost*`：
  `VmHostFonts`、`VmHostSkiaPath`、`VmHostSensors`、`VmHostNotifications`、
  `VmHostToast`、`VmHostActivity`、`VmHostWindowInsets`。
- **混合能力**（一部分由 VM 解析、一部分向宿主取值，如 `VmContext`）**MUST**
  用 `Vm*`，并在 javadoc 内按来源分组标注。
- 例外：真实宿主 View 操作面 `VmViewHost` 保留 `Host`，并在 C13 中整体删除
  （§9.4、§16.1）；`VmHostView`（宿主 View 句柄面）已删除（REV-1.10、§9.3）。

已按此口径落地的门面：

```text
android.content.VmContext          ① VM：getResources/dataDir/subdir
                                   ② 宿主：density/scaledDensity/densityDpi
android.content.res.VmResources    VM 解析 APK 资源表后的取值面
android.content.VmIdentity         VM 侧包名/进程身份
android.content.VmServices         VM 侧系统服务装配
android.content.VmClassLoader      VM 侧类加载器
android.view.VmViewRegistry        VM 侧 View id 注册表
android.view.VmHostWindowInsets    宿主系统栏/IME 请求
android.graphics.VmHostFonts       宿主字体栈（VM 侧调用）
android.graphics.VmHostSkiaPath    宿主 Skia path 运算
android.hardware.VmHostSensors     宿主传感器
android.app.VmHostNotifications    宿主通知
android.app.VmHostActivity         宿主 Activity 操作
android.widget.VmHostToast         宿主 overlay
java.lang.VmThread                 VM 执行机：线程创建/join/interrupt/状态
java.lang.VmMonitor                VM 执行机：monitor enter/exit/wait/notify
java.util.concurrent.locks.VmPark  VM 执行机：LockSupport park/unpark
java.io.VmFile                     VM 侧文件 seam（数据落宿主 VFS）
android.graphics.VmCanvas          HOST 后端的 Canvas 指令面（§9.6）
```

改名 **MUST** 同步 C++ 描述符、intrinsic 名与 `builtin_classes.def`：漏一处
就会让同一 descriptor 出现两个 owner（§1 第 7 条）。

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
| VmContext / VmResources / VmThread / VmMutex / ...          |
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
  java/io/VmFile.java
  java/lang/Thread.java
  java/lang/ThreadGroup.java
  java/lang/ThreadLocal.java
  java/lang/Runnable.java
  java/lang/AutoCloseable.java
  java/lang/IllegalThreadStateException.java
  java/lang/StackTraceElement.java
  java/lang/VmThread.java
  java/lang/VmMonitor.java
  java/lang/VmAtomic.java
  java/lang/VmFence.java
  java/lang/VmMutex.java
  java/lang/VmCondVar.java
  java/lang/VmSharedMutex.java
  java/lang/VmTimerQueue.java
  java/lang/CarrierThreadHandle.java
  android/view/View.java
  android/view/VmViewHost.java
  android/view/VmViewRegistry.java
  android/view/VmHostWindowInsets.java
  android/content/Context.java
  android/content/VmContext.java
  android/content/VmIdentity.java
  android/content/VmServices.java
  android/content/VmClassLoader.java
  android/content/res/VmResources.java
  android/graphics/VmHostFonts.java
  android/graphics/VmHostSkiaPath.java
  android/hardware/VmHostSensors.java
  android/app/VmHostNotifications.java
  android/app/VmHostActivity.java
  android/widget/VmHostToast.java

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

- `runtime-lib` Java **MUST** 是窄 `Vm*` facade 及其 Guest owner 的最小
  实现闭包。允许入 lib 的只有以下两类：
  1. 直接声明或调用窄 `Vm*` facade 的 Guest Java owner；
  2. 上述 owner 或 facade 在签名、字段、状态、生命周期和异常传播中必需的
     支撑类型，例如专用状态对象、枚举、异常、集合和线程身份类型。
- 支撑类型 **MUST** 由窄 facade 的实现需求证明其存在。仅因“普通 Java 程序
  也可能用到”“便于复制 JDK/SDK 实现”或“减少一次宿主调用”不能进入
  `runtime-lib`。
- **类供给口径（REV-1.14，取代 REV-1.13 的「反射体积补充」）**：普通 JDK/Android
  SDK 类的 owner **MUST** 是 lib（guest 字节码），不得以宿主反射类 / host-backed
  class/handle 的形态接进 VM。类缺失、链接失败、`AbstractMethodError` 的处置一律是
  **补 lib**，不得用宿主桥接掩盖。
- **桥接只留给能力**：唯一允许的桥接形态是「能力经传入的 Context 进入 VM 上下文」
  ——网络、蓝牙、canvas 这类由宿主提供实现的能力面，经 lib 窄 facade 的 `native`
  声明 + C++ 侧调宿主完成。能力清单之外的一切（值类型、异常、集合、框架/UI 类）
  一律走 lib：不新增桥接类、不为普通对象建宿主 handle、不合成宿主对象。
- 每个新增能力 facade **MUST** 在 §16.1 的记录里点名它属于哪一项能力；说不出能力
  归属的实现属于普通类，按上一条补 lib。
- **UI/框架前缀禁止回落**：`android.view/**`、`android.widget/**`、
  `androidx/**` 等参与 View 继承链的类不得按类替换为宿主实现（跨世界继承会在
  `super.<init>` 处抛 `InstantiationException`），必须由 lib 或 C++ 内建显式供给。
- **流程一律 AOSP**：无论类由 lib、C++ 内建还是反射供给，生命周期、inflate、
  资源/主题解析、ContentProvider 安装等流程的顺序与语义 **MUST** 与 AOSP 一致；
  "借用实现"不构成改写流程的理由。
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
android.content.VmContext
android.content.res.VmResources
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
    -> VmThread.start(Thread)
    -> GuestTask spawn

LockSupport.park
    -> VmPark.park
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
- 禁止 `guest_host_agent`、逐线程宿主反射 agent 或逐类 `Vm*` facade。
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
- 需要调用窄 VM facade，例如 `VmThread/VmMonitor/VmPark`；
- 宿主实现无法表达 VM 自身语义，或会错误绑定宿主 ART 线程身份。

### 4.5 Host seam

依赖真实 Android SDK 对象的路径：

```text
Guest View（自绘）
    -> ScenePatch（几何 / 颜色 / 文本 / 位图引用 / 脏区）
    -> GuestSceneView.onDraw(Canvas)
    -> 宿主 Canvas / Skia
```

原 `VmHostView.bind(View)` → `HostUiBridge.createView(className)` 的宿主 View
代理路径已随 REV-1.10 删除。需要真实表面时只走既有 surface 通道
（`SurfaceView` / `TextureView` / `VideoView`），不再创建宿主 View 对象。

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
Java Thread 把 started/daemon 作为 seam 参数传给 VmThread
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

> 命名说明：`VmViewHost` / `VmHostView` 是 §1.1 的显式例外——两者都是真实
> 宿主 View / 窗口对象的代理，并已列入 C13 删除范围，不参与 `Vm*` 去 Host
> 改名。

### 9.1 `View.java`（REV-1.12：owner 交还宿主反射）

原锁定内容（保留为历史口径）：`View.java` 持有 visibility/enabled/selected/activated、
layout/measure 状态与 params、listener 分发、背景与无障碍属性、measure/layout/
invalidate 的 Java 组合逻辑。

REV-1.12 起改为：

- `android.view.View` / `ViewGroup` / `android.widget.LinearLayout` / `FrameLayout`
  **不再由 runtime DEX 持有**，按 §4.4 走宿主反射（`BridgeClassResolver`），
  实例是 host object handle；
- 由此**放弃** §9.6 的「L1 语义自绘」前提：节点状态在宿主，场景导出需经桥接读
  宿主对象；这是本轮明确接受的代价（与 D1 对 `TextView` 的取舍同型）；
- 防冲突：同一 descriptor 不得再有 runtime DEX 副本（§1 第 7 条）；
- 回滚：四个类的源码在 git 中保留，恢复后即回到 D2 形态。

### 9.2 `VmViewHost`（已无调用点）

`View.java` 的 37 处调用已全部迁出（REV-1.11），该 facade 只剩类定义与 C++ 绑定，
进入待删除状态。能力去向：

```text
状态 25 项（enabled/selected/activated/rotation/contentDescription/fitsSystemWindows/
           importantForAccessibility/liveRegion/background/animation/click listener）
    -> guest Java 字段（View.java 是唯一 owner）
窗口/遍历/调度 11 项
    -> android.content.VmContext（requestLayout/invalidate/measure/post/
       removeCallbacks/requestFocus/clearFocus/isFocused/hasWindowFocus/
       requestApplyInsets/getRootWindowInsets）
```

防复活约束：

- **MUST NOT** 再把 View 状态镜像到 C++ 侧表（原 `state.guest.view_*`）；
- **MUST NOT** 在 C++ 中 `MakeClass("Landroid/view/VmViewHost;")`；
- **MUST NOT** 在 facade 或 C++ 中解析 View 的 Java 字段；
- 场景导出 **MUST** 调 guest getter（§9.6 的渲染 seam 白名单）。

### 9.3 `VmHostView`（已删除）

真实宿主 View proxy seam 已删除（REV-1.10）：`android.view.VmHostView` 的
`bind` / `setText` / `getText` / `release` 四个 native 在生产路径**从未被调用**，
ops 槽只作为绑定表地址存在。删除后自绘场景不再创建宿主 View 对象。

防复活约束：

- **MUST NOT** 在 VM 中把反射的 `android.view.View` 当作 View 树根节点；
- **MUST NOT** 在 C++ 中保存或解析 SDK 对象字段；
- **MUST NOT** 为测试单独注册一套同名 facade；
- 需要真实表面的节点只走既有 surface 通道（`SurfaceView` / `TextureView` /
  `VideoView`），不再经 View proxy。

### 9.4 收敛结果

已完成：

- `VmViewHost` 由 runtime DEX Java owner 提供，native 方法由
  `BindVmViewHostMethods` 在 LinkClass 后绑定；
- C++ 不再 `MakeClass("Landroid/view/VmViewHost;")`；
- `VmHostView` 由 runtime DEX Java owner 提供，native 方法由
  `BindVmHostViewMethods` 绑定；
- Context/Resources 能力落到 `VmContext` / `VmResources`（§9.5）；
- host 操作只在 `JNI_OnLoad` 安装 `HostUiBridge` backend 后可用；
- host-view 诊断不再注册测试专用同名 facade。

已定方向（D2，C13 执行）：两个 View facade 整体删除——测量/绘制/触摸/视图
状态/背景/无障碍回 Guest Java 自绘，窗口类能力进 `VmContext`；
`g_guest_host_views` 及 4 处引用一并删除。执行时按 §16.1 的 HOST-1 记录落地。

目标状态：

```text
runtime DEX owns VmContext / VmResources / View 自绘管线
BindWellKnownNatives binds native methods after LinkClass
C++ contains no duplicate facade VClass
```

### 9.5 Context / Resources 能力面

Context/Resources 的窄缝由两个门面承接，能力按来源标注：

```text
android.content.VmContext
  ① VM 提供（纯 guest Java）
     getResources(Context)  -> 选 APK 资源对象，缺失回空壳
     dataDir(Context)       -> app 私有目录路径
     subdir(Context, name)  -> 子目录并建目录
  ② 宿主提供（native，BindVmContextMethods 绑定）
     resolveString          -> @StringRes 文本（VM 解析 APK 资源表）
     resolveDimension       -> @dimen px（同上）
     themeColorAttribute    -> 主题属性 ARGB（同上）
     density/scaledDensity/densityDpi -> 宿主 display 密度

android.content.res.VmResources（native）
     getAppResources / getString / getColor / getDimension*
     getInteger / getBoolean         -> 全部来自 VM 解析的 APK 资源表
```

规则：

- APK 资源由 VM 自己解析并缓存，**MUST NOT** 转发到宿主 `Resources`。
- 资源解析失败 **MUST** 返回 `null`/`0` 并由 guest 侧回落，**MUST NOT**
  伪造成功结果（§1 第 10 条）。
- `Context.getText(int)` 与 `Resources.getDisplayMetrics()` 已接线；密度只在
  `mDisplayMetrics.density <= 0` 时向宿主取一次，避免每次调用跨 seam。
- 公开面完整性：`Context` 的方法集与常量集按平台 `android-35` 对齐（142 个公开
  方法、126 个常量，逐条用 `javap -public` 比对过）。清单只在
  `runtime-lib/.../android/content/Context.java` 维护，本文不重复登记 API 表。

### 9.6 渲染后端与 Canvas 归属

自绘分两层，混用会两头不彻底：

- **L1 语义自绘（当前）**：树、measure/layout、绘制顺序在 VM；绘制指令由宿主
  Canvas 执行（`GuestSceneView.onDraw(Canvas)` → `SceneCanvasRenderer`）。
- **L2 渲染自绘（目标）**：`android.graphics.Canvas` 由 runtime DEX 持有，宿主
  只剩表面与位图提交。

Canvas 归属（对应 C11）：

- 已执行（2026-12-12，C11 落地）：`android/graphics/Canvas` 归 runtime-lib
  （`mNativePtr` + 47 个 `public native`；`<init>` 是真实字节码，只把
  `nativeInitEmpty`/`nativeInitBitmap` 绑到既有 Canvas* 实现）；C++ `MakeCanvasClass`
  已删除，注册点只剩 `BindCanvasClass(VClass*)`（`framework/render.cc` 的
  `RegisterRenderCanvasBootstrap` / `RegisterRenderPipeline`）；卡点见 §9.6 的
  「设备相位」注记。
- 目标 owner：runtime-lib `android.graphics.Canvas`（持有 matrix 栈、clip、
  saveCount、宽高、目标 Bitmap）+ 窄 facade `android.graphics.VmCanvas`
  （static native，仅 HOST 后端使用，命名按 §1.1 的「VM 提供 / 混合」档）。
- 后端：`HOST`（经 `VmCanvas` 把绘制指令交给宿主 Canvas）与 `HEADLESS`（VM 内
  虚拟画布，零 JNI）。后端在 Canvas 构造时按会话配置选择，默认 `HOST`。
- **必须原子完成**：新增 guest `Canvas.java` 的同一次改动删除 `MakeCanvasClass`
  及其注册点，否则同一 descriptor 两个 owner（§1 第 7 条）。
- 无头后端语义（A 记录/丢弃、B 指令流、C 软件光栅）**尚未定案**；定案前不落地
  `HEADLESS` 实现，避免用「假像素」冒充渲染结果（§1 第 10 条）。

渲染 seam 的输入白名单——宿主拿到后 **MUST** 只用于绘制，不得做 View 语义判断：

```text
几何：最终 bounds / clip / matrix(6 float)
外观：已解析 color / alpha / 描边 / 圆角
内容：text + 字体参数、bitmap 引用
脏区：dirty rect
```

**MUST NOT** 导出 View 语义状态（现状待收敛）：

| 现状导出 | 应由 guest 先算好 |
| --- | --- |
| `kPropEnabled` / `kPropSelected` / `kPropActivated` | 解析成最终 color / 描边，只传结果 |
| `kPropRotation` + pivot / scale | 合成 matrix，只传 6 个浮点 |
| `kPropBackgroundDrawable` | 画成指令（色块 / 圆角 / bitmap），不传对象 |
| `kPropFitsSystemWindows` / `kPropImportantForAccessibility` / `kPropAccessibilityLiveRegion` | 只走无障碍通道，不进每帧数据 |
| layout params / measure 组合 | 完全不出 VM，只留最终 bounds |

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
- `VmThread` 只传 Thread peer、boolean、long 和状态结果。

### 10.2 Monitor 和 park

- `VmMonitor` 只接 monitor owner/waiter 机制。
- `VmPark` 只接 GuestTask park/wake。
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
| VMH-015 | facade 命名按能力来源：VM 提供与混合能力用 `Vm*`，纯宿主能力用 `VmHost*`；`VmViewHost`/`VmHostView` 为待删例外 | LOCKED |
| VMH-016 | 视图 facade 收敛到 guest 自绘 + `VmContext`，两个 View facade 删除（D2，C13 执行） | LOCKED（待执行） |
| VMH-017 | `android.graphics.Canvas` owner 归 runtime DEX，HOST 后端经窄 facade `VmCanvas`，另设 HEADLESS 虚拟画布；`MakeCanvasClass` 原子删除 | LOCKED（待执行） |
| VMH-018 | 渲染 seam 只传绘制输入（几何/外观/内容/脏区），不传 View 语义状态；宿主只画不判断 | LOCKED |

## 15. 当前实现快照

已符合本架构：

- Thread 家族 Java owner；
- `VmThread/VmMonitor/VmPark` binding；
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
- Thread seam 数量固定为 `VmThread=16`、`VmMonitor=6`、
  `VmPark=2`；
- `VmAtomic/VmFence/VmMutex/VmCondVar/VmSharedMutex/VmTimerQueue/
  CarrierThreadHandle` 已位于 `src/main/java/java/lang` 并完成 intrinsic binding；
- Guest Java 已统一到 `runtime-lib/src/main/java`，不再存在 `java-base`
  源码目录、`android-java-base.jar` 或第二套 Java owner；
- `java.io.File` 不再声明私有 native；公开路径/过滤/结果形态留在 File，
  文件系统 seam 统一收敛到 `java.io.VmFile`；
- `View.java` 的 37 处 `VmViewHost.` 调用已全部迁出（REV-1.11）：状态回 guest
  字段、窗口/遍历/调度进 `VmContext`、场景导出改调 guest getter；`VmViewHost`
  已无调用点，待删；宿主 View proxy `VmHostView` 已于 REV-1.10 删除；
- C++ `VmViewHost`/测试专用窄类注册已删除；
- facade 命名已按 §1.1 去 Host：`VmContext`、`VmResources`、`VmIdentity`、
  `VmServices`、`VmClassLoader`、`VmViewRegistry`、`VmWindowInsets`、
  `VmFonts`、`VmSkiaPath`、`VmSensors`、`VmNotifications`、`VmActivity`、
  `VmToast`，以及执行机门面 `VmThread`、`VmMonitor`、`VmPark`、`VmFile`；
  对应 C++ 描述符、intrinsic 名与 manifest 同步；
- 重复 facade 已合并：`VmHostWindowInsets` 与 `VmWindowInsets` 六个 native
  完全相同，此前只有旧名被 `builtins.cc:493-499` 绑定、`target-app` 探针用
  新名（`RuntimeInputUiProbe.java:154`）无绑定；现统一为 `VmWindowInsets`。

尚未符合：

- `View.java` 的真实宿主 proxy 节点路由覆盖仍需补齐；
- 其他仍由 C++ 公开类壳承载的 Android API 需要按同一门禁继续迁移；
- 一批公开类仍走 `MakeClass`（C7/C8 债务），与命名口径无关；
- 渲染 seam 仍导出 View 语义状态（`kPropEnabled`/`kPropSelected`/
  `kPropRotation`/`kPropFitsSystemWindows`/`kPropImportantForAccessibility`/
  `kPropAccessibilityLiveRegion`）；`android.graphics.Canvas` 已归 runtime-lib
  （§9.6，C11 已执行 2026-12-12）；
- `bridge/ui_bridge_protocol.cc` 仍按字段名读 `mAlpha`/`mBackgroundColor`
  （C3/C4 债务）。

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

### 16.1 修订记录

#### REV-1.14 — 桥接只留给能力面，类一律 lib（2026-12-12）

- 要改变的 LOCKED 决策：§3「类供给口径（REV-1.13）」里的「反射借用宿主实现是体积
  补充」与「只有 lib 自身报错才动 lib」两条，改为：桥接只允许用于**能力面**（网络、
  蓝牙、canvas 等经传入 Context 进入 VM 上下文的能力），其它类一律 lib。
- 无法维持当前口径的证据：`core/class_linker.cc:501-507` 的宿主回落分支按
  `Ljava/`/`Ljavax/`/`Landroid/` 前缀放行任意类名，等于把「桥接」当成通用类供给。
  实测 `java.lang.Integer` 因此成为桥接类，`((Number) x).intValue()` 落到 lib
  `java.lang.Number` 的抽象声明并抛
  `Ljava/lang/AbstractMethodError;: Ljava/lang/Number;.intValue()I`（12-12 17:51:56
  设备日志，`String.format` 链路）；把 `Integer`/`Long` 落进 lib 后同一路径通过
  （`activity.create`/`activity.attach` ok）。同批 `java.util.Formatter` 也只能借到
  宿主类，guest 实例无 handle 而失败（`no host object handle for
  java.util.Formatter.format`），补 lib 实现后通过。
- 新口径：
  - 类 owner 只有 lib（`runtime-lib/src/main/java/**` 的 guest 字节码）。
  - 允许的桥接 = 能力通道，能力清单是网络、蓝牙、canvas（含由其派生的宿主绘制/提交
    面）；实现形态是 lib 窄 facade 声明 `native` + C++ 侧调宿主，不得为承载这些能力
    而合成 guest 类。
  - 能力清单之外不得新增桥接类、不得为普通对象建宿主 handle、不得合成宿主对象（与
    此前否决的「宿主 Context 冒名 guest Context」「凭空合成构造器」同类）。
- handle / GC / JNI / 线程 / 异常影响：普通对象不再持有宿主 handle，GC 只见 guest
  堆；能力调用的宿主侧句柄仍是 opaque `long`，不得暴露 jobject；能力调用异常仍在
  guest 侧显式抛，不静默吞。
- 迁移与回滚：新 lib 类为新增文件，回滚即删除；被删的桥接合成分支按 git 反向；能力
  facade 不回滚。
- 验收：`:app:assembleDebug` 输出 `BUILD SUCCESSFUL`（arm64-v8a + x86_64）；
  `git grep` 确认普通类不再经 `HostBridgeResolveClass` 的类合成分支；值类型/异常/集合
  在 lib 有同名实现（`Integer`/`Long`/`NumberFormatException`/`Formatter` 已在 lib）。

#### REV-1.13 — 类供给口径：lib 是全量目标，反射是体积补充（2026-12-12）

- 要改变的 LOCKED 决策：§3「职责约束」里「普通 JDK/Android SDK 类 MUST 通过宿主
  反射加载」的绝对口径，改为分层口径（lib 目标 owner + 反射体积补充 + lib 报错才动
  lib）；§1.3 的反射桥语义保留。
- 无法维持"全量 lib"的证据：曾把类解析的宿主回落整条删除后，设备在
  `frameworkState` 即失败，缺 `android.app.Instrumentation`、
  `java.lang.Comparable`、`java.util.ArrayList` 等；补齐这批后又在
  `application.attachBaseContext` 缺 `android.util.Log`。逐个补进 lib 后相位推进到
  `provider[0].attachInfo`/application.onCreate，证明"全量 android.jar 入 lib"在
  体积上不可达，只能按需收纳 + 反射补足。
- 新 owner 口径：
  1. lib 是类 owner 的目标形态；只有 §3 允许的最小闭包入 lib。
  2. 其余 JDK/Android SDK 类默认经 `BridgeClassResolver` 反射借用宿主实现
     （host-backed class/handle），不新增同名 lib 副本（§1 第 7 条）。
  3. 仅当 lib 自身的类加载/链接报错时才动 lib（新增或修正实现）；不得用反射
     掩盖 lib 缺类。
  4. `android.view|widget|androidx` 等参与 View 继承链的前缀禁止回落宿主；
     类解析的例外当前收窄为 `Ljava/`、`Ljavax/`（`core/class_linker.cc`）。
  5. VM 所有流程一律按 AOSP 语义执行；类由谁供给不改变流程顺序与语义。
- handle / GC / JNI / 线程 / 异常影响：借用类仍是 host object handle，JNI 面、
  carrier attach 语义、异常传播不变；lib 内的平台能力仍走窄缝
  （`android.util.VmHostLog.println` → `__android_log_print`）。
- 迁移与回滚：`core/class_linker.cc` 的回落点从前缀收紧；`android.util.Log` 改为
  lib + `VmHostLog` 窄缝并从 `builtin_classes.def` 移除；回滚按 git 反向操作，
  恢复前缀判断与对应 C++ 建类块。
- 验收：`:app:assembleDebug` 通过（arm64-v8a + x86_64）；设备相位
  `frameworkState` / `application.create` / `application.attachBaseContext` /
  `provider[0].create|attachInfo|onCreate` / `application.onCreate` 全部 ok；
  `activity.create` 现停在 `androidx.fragment.app.FragmentLayoutInflaterFactory`
  （该类在 guest `classes.dex` 有 class_def，属类供给链问题，不是缺包）。

#### REV-1.6 — facade 命名按能力来源（2026-12-12）

- 要改变的 LOCKED 决策：§1 第 2 条（`Vm*Host` 命名）、§2 分层图门面行、
  §3 代码落位、§9 两个 View facade 的定位（新增强制例外说明）、§14 新增
  VMH-015 / VMH-016。
- 无法维持的证据：
  - 13 个门面的能力实际来自 VM（APK 由 VM 解析、身份/服务/类加载器由 VM
    装配），类名里的 `Host` 与实现相反；
  - C++ 注释早已用新名（`core/framework_api/os.h:19` 写
    `android.graphics.VmFonts`、`core/framework_sensor.cc:4` 写
    `android.hardware.VmSensors`、`core/framework_api/misc.h:128` 写
    `android.app.VmNotifications`），命名已漂移；
  - `VmHostWindowInsets` 与 `VmWindowInsets` 六个 native 完全相同，只有旧名
    被 `builtins.cc:493-499` 绑定，`target-app` 探针用新名——同一能力两个
    owner，违反 §1 第 7 条。
- 新 owner：§1.1 所列 13 个 `Vm*` 门面。`VmViewHost` / `VmHostView` 保留原
  名，C13 删除。
- handle / GC / JNI / 线程 / 异常影响：只改名——handle 与 opaque 契约不变，
  JNI 调用面不变，carrier attach 语义不变（附录 I），未实现语义仍显式抛
  （§1 第 10 条）。
- 迁移与回滚：`git mv` 保留历史；描述符 / intrinsic / `builtin_classes.def`
  在同一次改动内改完，避免中途出现同 descriptor 双 owner。
  `VmHostWindowInsets` 的绑定迁到 `VmWindowInsets` 后删除旧类。回滚按 git
  反向操作，两步互不影响。
- 验收：`:app:assembleDebug` 通过（arm64-v8a + x86_64）；`git grep VmHost`
  只剩两个 View facade 与宿主日志 tag；DEX native 数与绑定表数一致；设备
  冷启动复验待 inflate 的 `HostClassResolver` abort 修复后进行。

#### REV-1.7 — 执行机门面去 Host，宿主命名细分（2026-12-12）

- 要改变的 LOCKED 决策：§3 门面落位（`java/lang`）、§10.1–§10.3 的门面名、
  §1.1 命名口径（新增「纯宿主 MAY 用 `VmHost*`」与「混合能力按来源分组」）、
  §15 快照。
- 无法维持的证据：`VmThread`/`VmMonitor`/`VmPark` 的语义全部由 VM 执行机
  承担（GuestTask、Carrier、monitor owner、park/wake），类名里的 `Host` 与
  实现相反；`VmFile` 只是 VM 侧文件操作面（路径/过滤/结果形态在 `File.java`），
  数据落宿主 VFS，不属于「纯宿主」这一档；线程 seam 计数仍是 `VmThread=16`、
  `VmMonitor=6`、`VmPark=2`，改名不动绑定数。
- 新 owner：`java.lang.VmThread`、`java.lang.VmMonitor`、
  `java.util.concurrent.locks.VmPark`、`java.io.VmFile`；描述符分别为
  `Ljava/lang/VmThread;`、`Ljava/lang/VmMonitor;`、
  `Ljava/util/concurrent/locks/VmPark;`、`Ljava/io/VmFile;`。
- handle / GC / JNI / 线程 / 异常影响：只改名——opaque handle 契约不变，
  JNI 调用面不变，carrier attach 语义不变（附录 I），异常仍显式抛（§1 第 10 条）。
- 迁移与回滚：`git mv` 保留历史；`builtins.cc` 的 kKnown 描述符、
  `builtin_classes.def`、`tools/runtime_primitives_tests.sh`、
  `tests/thread_wait-src/twtest/FileHostProbe.java` 同一次改完。回滚按 git 反向。
- 验收：`:app:assembleDebug` 通过（arm64-v8a + x86_64）；`git grep` 四个旧名
  残留为 0；DEX native 数与绑定表数一致。

#### REV-1.9 — 渲染后端与 Canvas 归属（2026-12-12）

- 要改变的 LOCKED 决策：§1 第 1 条在 `android.graphics.Canvas` 上的落地、§2 分层
  图的渲染后端行、新增 §9.6、§14 新增 VMH-017 / VMH-018、§15 快照。
- 无法维持的证据：`android/graphics/Canvas` 由 C++ `MakeCanvasClass`
  （`framework/render.cc:2655`，注册于 `:2818`/`:3030`/`:3037`）创建，含约 47 条
  intrinsic，对象只有 `long mNativePtr` 一个字段——公开 API 的 owner 在 C++，
  违反 §1 第 1 条；guest 侧另有 20 处 Canvas 调用（`View` 9、`ViewGroup` 3、
  `Drawable` 2、`ColorDrawable` 2、`Path` 2、`ViewOverlay` 2、`Bitmap`/`Region`/
  `Paint` 各 1），全部落在 C++ 壳上；渲染导出把 View 语义状态递给宿主
  （`ui_bridge_protocol.cc:1553-1566` 的 `kPropEnabled`/`kPropSelected`/
  `kPropActivated`/`kPropFitsSystemWindows` 等，`:1292` 的 `kPropRotation`），
  让宿主代替 VM 判断画什么，违反 §9.6 的「只画不判断」。
- 新 owner：runtime-lib `android.graphics.Canvas`（matrix 栈、clip、saveCount、
  宽高、目标 Bitmap）与窄 facade `android.graphics.VmCanvas`（HOST 后端 native）。
  HEADLESS 为 VM 内虚拟画布，零 JNI。
- handle / GC / JNI / 线程 / 异常影响：HOST 后端的宿主 Canvas 句柄仍是 opaque
  `long`，不得暴露 jobject；HEADLESS 路径不建立任何 JNI 引用；异常在 guest 侧
  显式抛（§1 第 10 条）；carrier attach 语义不变（附录 I）。
- 迁移与回滚：新增 guest `Canvas.java` 与删除 `MakeCanvasClass` 及其注册点必须
  在同一次改动内完成，不留同 descriptor 双 owner 的中间态；回滚按 git 反向操作。
  无头后端语义定案前不落地 `HEADLESS` 实现。
- 验收：`:app:assembleDebug` 通过（arm64-v8a + x86_64）；`Landroid/graphics/
  Canvas;` 只由 runtime DEX 持有、C++ 无同名 `MakeClass`；HOST 路径设备跑到
  `first frame ready`；HEADLESS 语义定案并实现后再补该项验收。

#### REV-1.10 — 删除宿主 View proxy `VmHostView`（2026-12-12）

- 要改变的 LOCKED 决策：§9.3（`VmHostView` 定位）、§1.1 例外清单、§4.5 host
  seam 路径、§3 代码落位、§15 快照。
- 无法维持的证据：`android.view.VmHostView` 的 `bind`/`setText`/`getText`/
  `release` 四个 native 在 guest 侧**零调用点**（`VmHostView.` 只出现在文档）；
  `g_vm_host_view_ops` 的四个槽仅作为 `BindVmHostViewMethods` 的绑定表地址，
  全仓没有任何调用点，宿主 View proxy 已是纯死代码。
- 新 owner：无。能力回归自绘管线；宿主 View 对象不再创建，需要真实表面时只走
  `SurfaceView`/`TextureView`/`VideoView` 既有 surface 通道。
- handle / GC / JNI / 线程 / 异常影响：删除 `VmHostViewRelease` 后，View 条目
  不再经此路径写入 `g_guest_host_views`/`g_host_handle_guest_objects`；JNI 面
  缩小（少 4 个 intrinsic + 1 个安装点）；carrier attach 语义不变（附录 I）。
- 迁移与回滚：一次改动删除 Java 类、`builtins.cc` 绑定分支、
  `host_view_seams.h` 的 ops 结构与声明、`BindVmHostViewMethods`、4 个实现、
  `JNI_OnLoad` 的安装点与探针字样；回滚按 git 反向。
- 验收：`:app:assembleDebug` 通过（arm64-v8a + x86_64）；代码中 `VmHostView`
  引用为 0；设备启动探针输出 `view facade removed (guest self-draw)`，会话跑到
  `session: live (first frame ready)`，无 abort。

#### REV-1.12 — View 树 owner 交还宿主反射（2026-12-12）

- 要改变的 LOCKED 决策：§9.1（`View.java` 持有状态）、§9.6 的 L1 前提、§14 VMH-016
  （D2 guest 自绘）；用户明确选择推翻。
- 无法维持的证据：本轮实测表明 `View` 是 2735 行的状态机与控件树根
  （`ViewGroup extends View`、`LinearLayout`/`FrameLayout extends ViewGroup`），
  与「宿主反射」路线不可并存；选择反射即必须让出 owner。
- 新 owner：宿主 ART 的 `android.view.View` 等类（§4.4 反射路径，host object
  handle）。runtime DEX 不再提供这四个类。
- handle / GC / JNI / 线程 / 异常影响：节点变为 host object handle；场景导出由
  「读 guest getter」改为「经 `HostObjectBridge` 读宿主对象」，JNI 面扩大；
  carrier attach 语义不变（附录 I）；异常按 §8.1 映射。
- 迁移与回滚：删除四个类源码（git 保留历史）；回滚即恢复源码。
- 验收：`:app:assembleDebug` 通过；设备 `launch_app` 行为按实测记录归档；
  若 UI 退化，本记录即为回滚依据。
