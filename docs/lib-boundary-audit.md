# Core Builtin 与 Runtime Lib 边界审计

> 审计日期：2026-12-11
>
> 范围：`app/src/main/cpp/core/framework_*.cc`、`builtins_*.cc` 与
> `runtime-lib/src/main/java`。
>
> 口径：本文所称 “lib” 指随 `runtime.dex` 打包的 Java 实现；“core builtin”
> 指由 C++ 注册类/方法并按 intrinsic 执行的实现。
>
> 锁定架构与验收规则以
> [`vm-host-seam-architecture.md`](vm-host-seam-architecture.md) 为准；本文记录
> 当前边界和待迁移项。

## 1. 边界原则

应留在 core 的逻辑：

- Guest A64 执行、调度、safepoint、线程取消和 signal 恢复；
- syscall、FD、VFS 权限、路径投影和 Guest 内存；
- ELF、动态链接、JNI handle、native 调用桥；
- ZIP/ARSC/AXML/Surface/GL 等宿主字节或句柄 seam；
- 必须与宿主真实系统服务原子交互的操作。

应迁到 lib 的逻辑：

- 公开 Android 类、DTO、Builder、状态机中的纯 Java 部分；
- 集合、缓存、XML 文本处理、URI/Intent/DTO 组合；
- API 参数校验、异常时机、复制/快照/监听器分发；
- 不需要直接持有宿主 JNI 引用或 VM 对象指针的逻辑。

禁止的混合形态：

- C++ 手工复制一整套 Java 类状态机；
- lib 与 builtin 同时定义同一公开类；
- core 和 lib 各自维护一套排序、状态转换或缓存规则；
- 为宿主 seam 方便而把公开 API 整体留在 intrinsic。

### 1.1 Native runtime-lib 原语

本文的 “lib” 指 Guest Java 基础 APK。C++ 的 VM 底层原语属于另一层：
native VM runtime-lib，最终链接到 `libdexvm.so`，不放入
Java 状态机实现。

应统一放入：

```text
app/src/main/cpp/runtime_lib/
  primitives.h
  atomic.h
  fence.h
  mutex.h
  condition_variable.h
  shared_mutex.h
  timer_queue.h
  carrier_thread.h
```

对应 Guest Java 编译壳锁定在统一 runtime-lib Java 源码树，不是 Android
`android.os`：

```text
runtime-lib/src/main/java/java/lang/
  VmAtomic.java
  VmFence.java
  VmMutex.java
  VmCondVar.java
  VmSharedMutex.java
  VmTimerQueue.java
  CarrierThreadHandle.java
```

Java 类只持有 native handle 或声明 intrinsic 方法；状态、等待队列和内存序
仍在 native runtime-lib。对应 DEX descriptor 应为 `Ljava/lang/VmAtomic;`、
`Ljava/lang/VmMutex;` 等，禁止再使用 `Landroid/os/VmAtomic;` 或保留
`android.os` 兼容别名。

当前 native primitives 已编译进 `libdexvm.so`，Scheduler 已消费
`VmMutex/VmCondVar/VmTimerQueue`。Guest Java facade 的 native 方法已由
`core/builtins_runtime_primitives.cc` 统一绑定；Atomic 引用值使用 Heap
pin/unpin，Carrier 生命周期可用，但 Guest Java Carrier callback 在 GMP
handoff 落地前明确拒绝。

七个 facade 已从 `android.os` 迁移到 `src/main/java/java/lang/`，DEX descriptor
同步为 `Ljava/lang/...;`，未保留兼容别名。

| 类型 | 职责 | 禁止的替代 |
| --- | --- | --- |
| `VmAtomic<T>` | Java 可见 load/store/CAS/fetch 语义 | 各模块自行使用裸指针或默认原子顺序 |
| `VmFence` | acquire/release/seq_cst 和平台 fence | 依赖编译器或宿主库隐式屏障 |
| `VmMutex` | VM 自有互斥、owner 与等待语义 | 多个模块各建一把不可诊断的 std mutex |
| `VmCondVar` | VM wait/notify、timeout、lost-wake 协议 | 把宿主 condvar 行为直接当 Java wait |
| `VmSharedMutex` | Heap/ClassLinker 读写域 | 手写不一致的 reader/writer 计数 |
| `VmTimerQueue` | deadline、cancel、epoch、tie-break | 依赖宿主 Java scheduler 或分散 timer |
| `CarrierThreadHandle` | Carrier OS 线程生命周期和 handoff | 把宿主线程对象当 Java Thread 身份 |

这些文件由 CMake target `dexvm_runtime_primitives` 编译，并被
`dexvm_coroutine` 及最终 `libdexvm.so` 消费。`coroutine/`、`core/`、
`memory/`、`guest_jni/` 不得复制另一套同义原语。

View 已经验证了正确的边界模式：

```text
View.java + VmViewHost.java    Guest API/状态 + 窄 native seam
builtins_vm_view_host.cc       LinkClass 后绑定 VmViewHost intrinsic
framework_view/render          C++ traversal/物化/绘制/输入
```

VM 原语比 View 更底层。它们照搬 `VmHostView/VmViewHost` 的“窄 Java facade +
native intrinsic”形式，但 Java 类不保存真实同步状态；真实实现留在 native
runtime-lib，不能把 C++ 类型或 OS 同步对象直接暴露给 Guest。

Thread 家族已按同一拆分方向完成单一 owner 切换：

- `java.lang.Thread` 持有 name/priority/group/daemon/target/context loader、
  started 生命周期、join 和 UEH 组合逻辑；
- `java.lang.VmThreadHost` 只保留 current task、spawn/start、join wait、
  interrupt、状态投影、stack/thread snapshot 和 per-Thread 随机种子槽；
- `builtins_thread.cc` 只保留 GuestTask 生命周期、monitor owner/waiter 表、
  park/wake 和 scheduler 接线，不再注册公开 `Thread`/`ThreadGroup`；
- C++ 内建清单已删除 `Thread`、`Thread$State`、
  `Thread$UncaughtExceptionHandler`、`ThreadDeath` 和 `ThreadGroup`。

线程语义当前归属：

| Java owner | 状态/算法 | Native seam |
| --- | --- | --- |
| `Thread` | 构造器、target、name、priority、group、daemon、started 状态、run/join（含 Duration）编排、UEH；virtual-thread 入口显式 unsupported | `VmThreadHost` |
| `Thread.State` | 六个状态和枚举实例 | `VmThreadHost.getState` |
| `Thread.UncaughtExceptionHandler` | handler 选择和调用 | cleanup/termination seam |
| `ThreadGroup` | 父子关系、成员列表、activeCount、UEH 委派 | thread registry snapshot |
| `ThreadDeath` | Java 异常类型；异步 stop 不支持，Java 入口抛 UOE | termination/exception 诊断 |
| `Object.wait/notify/notifyAll` | `Object` 是 VM 根类，保留 intrinsic 调用面；等待队列、owner、重入和中断仍由 monitor seam 承接 | `VmMonitorHost` |
| `LockSupport` | permit、blocker、超时/中断组合 | `VmParkHost` |
| `ReentrantLock` / `Condition` / RWLock | Guest Java AQS/锁状态 | VM monitor/park + `VmAtomic`/`VmFence` |
| `Semaphore/Latch/Barrier/Phaser` | Guest Java 同步器状态 | VM monitor/park + `VmAtomic`/`VmFence` |
| `Linked/Array/SynchronousQueue` | Guest Java 队列状态 | Guest locks/Condition |
| `AtomicInteger/Long/Boolean/Reference` | Guest Java 原子对象 | VM-owned atomic/fence 语义 |
| `ThreadLocal`/`InheritableThreadLocal` | map、weak key、childValue、生命周期 | 无或仅 Thread lifecycle cleanup |
| `ThreadLocalRandom` | Java 状态和种子算法 | VM atomics/fences |
| `HandlerThread` | Looper 建立、`onLooperPrepared`、阻塞派发、quit/quitSafely 和 tid 生命周期 | `Thread.start`/`Looper`/Scheduler wait/wake |

必须留 native 的线程机制：

- GuestTask spawn 和 GuestTask/Thread peer 映射；
- monitor owner 表、entry waiter 和 wait waiter；
- park permit 的真实 wait/wake 与 interrupt 唤醒；
- GuestTask 状态、Safepoint、native cleanup 和 stack bounds；
- scheduler idle/stop 判断和 UEH 未捕获异常后的 task 完成；
- JNI Attach/Detach 与 native pthread 身份桥。

单一 owner 切换已经完成。`VmThreadHost`、`VmMonitorHost` 和
`VmParkHost` 的 native 方法由 `BindWellKnownNatives` 绑定；不能再创建
C++ `java.lang.Thread` 同名类，也不能用 C++ 静态槽镜像 Java 可观察状态。

`runtime-lib` 的准入边界是窄 `Vm*Host` facade 的最小实现闭包：

- 直接声明或调用窄 `Vm*Host` facade 的 Guest Java owner；
- 这些 owner/facade 在签名、字段、状态、生命周期和异常传播中必需的支撑
  类型；
- 普通 JDK/Android SDK 类不属于上述闭包，即使 lib owner 引用了它，也只能
  通过 `HostClassResolver` 加载，不能在 lib 复制同名实现。

`java.io.File` 已按该规则收敛：File 只持有 path、参数校验和结果组合，
文件系统 native 全部位于 `java.io.VmFileHost`。File 本身不再带私有 native。

`ThreadLocal`、`InheritableThreadLocal` 和
`ThreadLocal$ThreadLocalMap` 均由 runtime-lib 提供，`Entry` 继续继承
Guest `WeakReference`。因此不依赖 Host JDK 私有内部类型。

D8 会按字段名重排 DEX 字段，`static_storage[]` 下标不能写死。Thread main
peer 和 `allThreads` registry 均由 Java 方法维护；C++ 只按完整方法签名调用
Java factory/生命周期入口，不解析 Thread 或 HandlerThread 字段。

2026-12-11 已完成的验证：

- 统一源码树中的 `java/**` 由 `compileGuestJavaCore` 执行
  `javac --patch-module` 编译通过；AGP 普通 Java task 只编译其余 Guest Java；
- `:runtime-lib:assembleDebug` 生成 guest APK；
- `dexdump` 确认 Thread 家族、三个 `Vm*Host` seam 和内部 map 均进入 DEX；
- Thread seam 的 native 数量为 `VmThreadHost=16`、`VmMonitorHost=6`、
  `VmParkHost=2`，`builtins_thread.cc` 无 Thread 字段偏移访问和旧语义 helper；
- `ThreadJavaStateProbe` 覆盖 Java-owned group/priority/daemon/context loader、
  ThreadLocal 继承/哈希碰撞、状态迁移和 termination cleanup；
- `HandlerThreadProbe` 覆盖 Looper 建立、`onLooperPrepared`、跨 GuestTask
  消息派发、`quitSafely`、线程 id 和终止；
- MuMu x86_64 / Android 15（API 35）设备已验证 Thread Java state 26 项和
  HandlerThread 13 项，包含当前/目标线程栈快照和 park blocker；
- 普通 JUC 锁、同步器、队列和原子类禁止走宿主方法执行；必须在 Guest DEX
  中由 VM 解释执行，并复用 monitor、park、`VmAtomic` 和 `VmFence`；
- 七个 `java.lang.Vm*/CarrierThreadHandle` facade 已进入 DEX，native 方法数
  与 intrinsic 绑定表一致；
- `VmViewHost` 的 40 个 native 方法和 `VmHostView` 的 4 个 native 方法均由
  runtime DEX Java owner 提供并完成 binding，C++ 不再创建同名 facade 类；
- arm64-v8a、x86_64 的完整 `libdexvm.so` 链接通过；
- x86_64 `dexvm_thread_wait_smoke` 在 MuMu 设备 harness 执行通过。

### 1.2 VmHost facade 统一规则

所有 Guest Java 可观察对象都采用同一结构：

```text
runtime-lib Java     公共/受保护字段、状态机、参数校验和组合逻辑
Vm*Host.java         只声明需要 VM 或宿主能力的 native seam
C++ intrinsic        seam 的窄实现，不复制公开类状态
```

宿主 Java 同样按窄职责拆分：`HostObjectBridge` 只承载通用反射对象/handle，
`HostUiBridge` 只承载真实 Android UI 与 main-thread 操作。禁止重新把 JUC、
通用对象存储和窗口操作合并到一个 catch-all bridge。

适用范围：

| Guest 面 | Java owner | Native seam |
| --- | --- | --- |
| View/Widget | `View`/`ViewGroup`/Widget Java | `VmViewHost`、`VmHostView` |
| Thread | `java.lang.Thread` Java owner | `java.lang.VmThreadHost` |
| Object monitor | `Object` 根类 intrinsic；Java lock 实现可复用 seam | `java.lang.VmMonitorHost` |
| LockSupport | Java permit/blocker 状态 | `java.util.concurrent.locks.VmParkHost` |
| Handler/Looper | `Handler`/`Looper`/`MessageQueue` Java | `VmLooper` |
| Clock | `SystemClock` Java | `VmClock` |
| Resources | `Resources`/`Theme`/`TypedArray` Java | `VmHostResources`/resource seam |
| Unsafe | Unsafe Java 编译壳/参数语义 | native Unsafe intrinsic |

不应下放到 Guest Java 的 VM 内部机制：

- GuestTask、Carrier、Processor、RunQueue、Safepoint；
- Heap、GC、ReferenceProcessor、对象布局和内存序；
- JNIEnv、handle table、native ABI 和 ELF；
- syscall、VFS、FD 和 signal；
- monitor 的真实 owner 表及 wait/wake 底层；
- `VmAtomic/VmFence/VmMutex/VmCondVar/VmTimerQueue` 的真实状态。

判断标准不是“代码能否在 Java 里写”，而是该状态是否属于 Guest Java
可观察语义。属于 Guest Java 的放 runtime-lib；属于执行机器的留在 native。

## 2. 当前审计结果

| 模块 | 当前落位 | 主要问题 | 目标边界 | 优先级 |
| --- | --- | --- | --- | --- |
| XML / XmlPull | 已迁移到 lib | KXML parser/serializer、`XmlPullParser`、`XmlResourceParser`、`XmlBlock$Parser` 均由 runtime.dex 提供；core 仅解析 AXML 字节并写事件数组 | 保持当前结构 | 已完成 |
| View / ViewGroup / Widget | View/ViewGroup/ViewParent、TextView 测量/绘制和常用 Container 已迁 lib；`VmViewHost` 为 lib 类 + intrinsic binding | 层级、状态、listener、measure/layout/draw 由 runtime.dex 提供；TextView 的 C++ `TVOnMeasure/TVOnDraw` 已删除，Android 35 public/protected 方法名覆盖 312/312 | 继续补 TextView 长尾行为及其他 Widget 的 AOSP public/protected 语义，Core 只保留 traversal/presentation seam | 部分完成 |
| Handler / Looper / MessageQueue | 已迁移到 lib | Message/MessageQueue/Looper/Handler/HandlerThread 的字段、池、排序、remove/has、dispatch、quit 均由 runtime.dex 实现；`framework_os.cc` 只保留线程绑定、时钟和泵步进 | 保持当前结构 | 已完成基础 |
| Activity / Application | 已迁移到 lib | 公开 Activity/Application/ActivityThread 状态、生命周期默认实现、标题、监听器和窗口单例由 runtime.dex 提供；`VmActivity` 只承接 Window/资源布局/启动请求 | 保持当前结构 | 已完成基础 |
| Fragment / FragmentManager / Transaction | 已迁移到 lib | 三个公开类、列表、查询、transaction 和 commit 顺序均由 runtime.dex 实现；C++ 只保留 Activity 级 manager 单例 | 保持当前结构 | 已完成基础 |
| Resources / Theme / TypedArray | `framework_resources_theme.cc` 约 2.1k 行 builtin | ARSC/AXML 字节解析与公开 API 包装、theme resolve、TypedArray 状态混在同一层 | ARSC/XML/drawable 字节解析留 core；`Resources`/`Theme`/`TypedArray` 的公开组合移到 lib，经窄 resource seam 访问 | P1 |
| ContentResolver / ContentProvider / Context storage | Provider/Broadcast 已迁移；ContentResolver/Context 存储仍为 builtin seam | `ContentProvider` 生命周期、上下文和重载委派，`BroadcastReceiver` abort/result 状态现由 runtime.dex 提供 | syscall/VFS、resolver/provider/broadcast dispatch 留 core；Context 存储面继续拆 | 部分完成 |
| Service Runtime | 公开 Service 已迁 lib；状态机仍在 `framework_builtins.cc` | Service 生命周期默认实现和 foreground/stopSelf API 由 runtime.dex 提供；GuestServiceRuntime 记录与绑定状态仍 native | 记录表已通过 `VmService` 解耦；后续继续拆到独立 GuestServiceRuntime seam | 部分完成 |
| GLES / EGL / WebView | WebView 已迁 lib；GLES/EGL 仍 builtin | WebView 加载状态、destroy 与 package 查询由 runtime.dex 提供；EGL/GLES 宿主调用仍集中 registrar | 后续把 GLES/EGL public wrapper 迁 lib，core 只留 command bridge | 部分完成 |
| Connectivity / NetworkInfo / Wi-Fi DTO | DTO 面已迁移；Connectivity/Wi‑Fi manager 仍为 builtin seam | WifiInfo、Network、NetworkRequest/Builder、NetworkInfo、NetworkCapabilities、LinkProperties、LinkAddress、RouteInfo 均由 runtime.dex 提供 | manager 保持宿主快照 seam；DNS/TLS/套接字继续由 host/native 承担 | 已完成基础 |
| Notification / MediaSession | 已迁移到 lib | 值模型、Builder、同进程 session/controller 状态机已由 runtime.dex 提供 | 后续只补宿主通知/媒体系统桥 | 已完成基础 |
| Surface / TextureView | CPU Bitmap lib backend + bridge | UI 类与 surface/frame handoff 仍分属 builtin、协议和宿主 ViewFactory | 公共 surface 状态迁 lib；frame/fence/GL 句柄留 bridge | P2 |

### 2.1 公开类影子实现

同一公开描述符同时存在 builtin 注册和 runtime-lib Java 源，是最高风险的边界
信号。当前需要优先处理：

| 公开类 | builtin | runtime-lib | 判断 |
| --- | --- | --- | --- |
| `android.content.Context` | `framework_builtins.cc` 注册大量 intrinsic | `runtime-lib/.../Context.java` 约 27KB | 公开基类应有单一 lib owner；当前 Java 源主要承担编译形态，实际运行被 builtin 遮蔽 |
| `android.webkit.WebView` | `framework_builtins.cc` 注册 View、加载/销毁状态 | `runtime-lib/.../WebView.java` | load data/URL、destroy、data directory 状态应全部迁 lib；core 只留宿主 WebView command bridge |
| `android.widget.Button` | builtin 注册构造链 | `runtime-lib/.../Button.java` | 纯 View 子类应由 lib 提供，不应保留同名 builtin |
| `android.content.ComponentCallbacks` | 已删除 builtin | `runtime-lib/.../ComponentCallbacks.java` | lib 独占 |
| `android.animation.TypeEvaluator` | 已删除 builtin | `runtime-lib/.../TypeEvaluator.java` | lib 独占 |
| `android.widget.ViewSwitcher$ViewFactory` | 已删除 builtin | `runtime-lib/.../ViewSwitcher$ViewFactory.java` | lib 独占 |
| Gesture/Scale/Location/WebView callbacks | 已删除 builtin | `GestureDetector`、`ScaleGestureDetector`、`LocationListener`、`DownloadListener`、`ValueCallback` | lib 独占 |

以下 `Vm*` 类型不是公开 API 的重复实现，而是显式 intrinsic seam 的 Java
编译壳，应保留：

- `VmAssets`、`VmDigest`、`VmFonts`、`VmLayoutHost`、`VmLinkedList`；
- `VmNotifications`、`VmPrefsStore`、`VmSensors`。

### 2.2 复杂实现复审

方法面数量包含 API 补桩，不能直接当作真实业务复杂度；但“公开方法面 + C++
状态字段 + C++ 生命周期实现”同时出现时，已经足以判定边界错误。本次快照中
最明确的问题是：

1. `Message`/`MessageQueue`/`Looper`/`Handler`：
   - 可迁 lib：消息字段、`obtain/copyFrom/recycle`、队列插入/移除/查找、
     callback/message 匹配、Looper 身份状态。
   - 必须留 core：GuestTask 唤醒、阻塞等待、协程让出、取消和 safepoint。
2. `View`/`ViewGroup` 的纯属性与 listener：
   - 可迁 lib：id、visibility、enabled、focusable、padding、背景/tint 引用、
     layout params 校验、listener 存储与 dispatch。
   - 必须留 core/bridge：layout traversal 调度、UI 节点快照、宿主 View materialize。
3. `Resources`/`Theme`/`TypedArray`：
   - 可迁 lib：API 参数校验、TypedArray 游标/取值、公开 theme 包装。
   - 必须留 core：ZIP/ARSC/AXML 查表、资源 seam、drawable 字节解码。
4. `WebView`/GLES/EGL：
   - 可迁 lib：常量、参数校验、对象状态、加载 URL/data 和生命周期。
   - 必须留 bridge：真实宿主 EGL/GLES 调用、Surface 句柄、ViewFactory。
5. `Activity`/`Application`：
   - 可迁 lib：Activity 字段、主题/Intent、结果与权限请求状态、监听器集合、
     无宿主依赖的生命周期默认实现、Application 回调注册表。
   - 必须留 core：attach/阶段顺序、Window 创建、View 根与输入快照、宿主
     lifecycle driver。
6. `Fragment`/`FragmentManager`/`FragmentTransaction`：
   - 可迁 lib：Fragment 字段和查询、Manager 的列表/查找/back stack、
     Transaction 的操作集合与 commit 顺序。
   - 必须留 core/bridge：Activity 容器查询、View 树遍历、UI snapshot。
7. `ContentProvider`/`BroadcastReceiver`：
   - 可迁 lib：`ContentProvider` 的 signal/Bundle/extra 重载委派、`call` 默认实现、
     `BroadcastReceiver` 的 abort/result 状态。
   - 必须留 core：URI 路由、CRUD native 缝、VFS、广播投递和线程切换。
8. `android.net` 值对象：
   - `NetworkInfo`、`NetworkCapabilities`、`LinkProperties`、`Network`、
     `NetworkRequest`/`Builder`、`WifiInfo` 的状态、常量和字符串转换迁 lib。
   - core 只返回宿主快照；DNS/TLS/套接字/网络监听仍是 host seam。

### 2.3 推荐目标模块

这里的 “lib” 是 `runtime-lib` 产物，最终被打入 `runtime.dex`；它不是另一份
native 库。目标不是新增一层转发，而是让公开 Android 类有唯一 Java owner，
native 仅保留无法被 Java 替代的 VM/host 能力。

```text
runtime-lib/src/main/java/android/
  os/          Handler, Looper, Message, MessageQueue
  view/        View, ViewGroup, listeners, layout params
  app/         Activity, Application, Fragment, FragmentManager, Transaction
  content/     Context, ContentProvider, BroadcastReceiver
  content/res/ Resources, Theme, TypedArray
  net/         NetworkInfo, NetworkCapabilities, LinkProperties, NetworkRequest
  opengl/      EGL/GLES public wrappers

app/src/main/cpp/core/
  framework_os.cc               只留 GuestTask/block/wake/safepoint seam
  framework_view.cc             只留 UI 树遍历、快照、宿主物化协议
  framework_activity_window.cc  只留 attach、阶段驱动、Window bridge
  framework_fragment.cc         迁完后应使该文件消失或只留 View seam
  framework_resources_theme.cc  只留 ARSC/AXML/drawable 字节查询
  framework_content_storage.cc  只留 provider 路由、VFS、广播投递
  framework_net.cc              只留 host network/DNS/TLS seam
  framework_builtins.cc         收敛为 registrar + `Vm*` intrinsic seam
```

`framework_builtins.cc` 当前约 5.3k 行，仍同时承担类注册、平台语义、服务
状态机、View 字段、WebView/GLES/EGL 包装和网络模型。该文件不应继续接收新
业务实现；在上述迁移完成后，它只应保留兼容所需的最小注册编排。

### 2.4 已正确归位，不重复迁移

- `Dialog`/`AlertDialog`：公开类、Builder、show/dismiss 状态已在
  runtime-lib；`framework_dialog.cc` 只保留窗口登记、measure/layout 和宿主
  叠层快照，是 bridge seam，不应把 Dialog API 重新搬回 C++。
- `Intent`、`ComponentName`、`Uri`、`ContentValues`、`Bundle`：纯值模型和
  字符串/集合逻辑已由 lib 提供。
- `TypedArray`：值表游标和类型化 getter 已在 lib；core 只负责从 ARSC/AXML
  构造值数组。
- Notification/MediaSession：公开模型和同进程状态机已在 lib，剩余工作是
  宿主系统服务桥接。

## 3. 本轮已消除的边界问题

### XML

旧结构为：

- KXML parser/serializer 在外部 Java 库；
- `XmlPullParser`/`XmlResourceParser`/`XmlBlock$Parser` 却由 C++ builtin 注册；
- AXML intrinsic 与文本 XML lib 使用两套 parser 类型边界。

当前结构：

- KXML 由 `filteredBootLibrariesJar` 打入 runtime.dex；
- `XmlPullParser`、`XmlResourceParser`、`XmlBlock$Parser` 均为 runtime-lib；
- `XmlBlock$Parser` 完整实现 XmlPullParser + AttributeSet；
- C++ 只负责 AXML 字节解析、事件数组装配和资源 seam。

同时修复了 Gradle 缓存输入缺失：`filteredBootLibrariesJar` 现在显式依赖
`builtin_classes.def` 派生排除集，builtin/lib 迁移不会复用旧 jar。

### File.resolvePath

`File.resolvePath` 原先错误地对 `parent/child` 调用 `GuestPathToHost`。该方法是
纯 Java 路径组合，不应执行 VFS 投影；否则 `/tmp` 或租户路径会被二次映射。
当前已改为保持 Guest 可见路径，VFS 投影仅发生在实际文件系统 native 调用。

## 4. 推荐迁移顺序

已完成：纯接口影子、Handler 子系统、Fragment 三件套、Activity/Application。
剩余迁移顺序：

1. View/Widget：View/ViewGroup/ViewParent、Button/Switch、常用容器已完成基础迁移；
   继续补 AOSP public/protected 长尾、焦点/触摸细节和 UI bridge 回归。
2. Resources/Theme/TypedArray：先定义 resource 表查询 seam，再迁公开 API 和状态。
3. Service：公开类已完成；继续把 GuestServiceRuntime 记录与绑定图拆为独立 core seam。
4. Network DTO：已完成；后续只扩展宿主快照字段，不把网络 I/O 搬入 Java DTO。
5. GLES/EGL：WebView 已完成；固定 command/capability protocol 后迁剩余 public wrappers。

每一步必须满足：

- 描述符、字段布局和公开签名保持兼容；
- core 对 lib 对象的访问改为命名 seam，禁止硬编码新布局；
- 删除对应 builtin 注册、intrinsic、manifest 项和 `api_stubs.inc` 重复桩；
- 运行对应宿主 smoke、ASAN、设备完成度、导入 APK 回归；
- 不能把“类已能加载”当作“行为已迁移”。

