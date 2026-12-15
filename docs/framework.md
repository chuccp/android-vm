# DexVM 当前框架说明

> 基线日期：2026-12-14  
> 适用范围：当前工作区中的宿主、`runtime-lib`、`libdexvm.so` 与测试代码  
> 文档性质：对现状的实现梳理，不等同于长期稳定协议；架构调整后应同步更新

## 1. 系统定位

DexVM 是一个运行在 Android 宿主应用进程内的 Guest APK 运行时。它不把 Guest
APK 交给宿主 ART 直接执行，而是自行完成 DEX 解析、类链接、字节码解释、对象
与 GC、JNI、AArch64 Guest Native 执行、Android Framework 语义仿真以及 UI
场景导出。

系统的主要输入与输出是：

```text
Guest APK
  -> APK / Manifest / resources / dex 解析
  -> Guest Java 生命周期
  -> View measure / layout / draw
  -> SceneFrame / ScenePatch
  -> 宿主 GuestSceneView
  -> Canvas 绘制与平台 View 代理
  <- 触摸 / 键盘 / IME / 控件事件
```

核心目标不是“在宿主里反射调用同名类”，而是让 Guest 对象、调用栈、线程、
类加载器、文件描述符和 View 状态由 VM 自己持有；宿主只提供真实平台能力、
显示承载和自动化入口。

## 2. 全局分层

```mermaid
flowchart TB
    subgraph Host["Android 宿主进程 com.dexvm.host"]
        Activity["MainActivity / HostShell"]
        Catalog["ApkCatalog / 导入与替换"]
        Surface["GuestSurfaceHost / GuestSceneView"]
        Platform["HostUiBridge / 字体 / TLS / Toast / 通知 / 传感器"]
        MCP["McpServerService / JSON-RPC 控制面"]
    end

    subgraph Bridge["宿主与 VM 契约"]
        NativeBridge["NativeBridge.java"]
        JNI["contract/host_jni"]
        SceneWire["SCN1 SceneFrame / ScenePatch"]
        InputWire["SessionState 输入队列"]
    end

    subgraph VM["libdexvm.so"]
        Session["AppProcessManager / SessionState"]
        Java["DEX / ClassLinker / Interpreter"]
        Heap["Object Model / Heap / GC"]
        Sched["GuestTask / Carrier / Scheduler"]
        JNIEnv["Guest JNIEnv / JavaVM"]
        NativeVM["ELF / AArch64 / syscall / pthread / TLS"]
        Framework["LifecycleDriver / View / Resource"]
        Render["ViewSnapshot / Scene Protocol"]
    end

    subgraph Guest["Guest 运行输入"]
        BaseApk["runtime-lib -> android-base.apk"]
        AppApk["目标 APK"]
        GuestLib["Guest .so"]
    end

    Activity --> Catalog
    Activity --> Surface
    Activity --> NativeBridge
    MCP --> Activity
    Platform --> NativeBridge
    NativeBridge --> JNI
    JNI --> Session
    Session --> Java
    Java --> Heap
    Java --> Sched
    Java --> JNIEnv
    JNIEnv --> NativeVM
    Java --> Framework
    Framework --> Render
    Render --> SceneWire
    SceneWire --> Surface
    Surface --> InputWire
    InputWire --> Session
    BaseApk --> Java
    AppApk --> Session
    GuestLib --> NativeVM
```

可以概括为四类边界：

| 边界 | 一侧 | 另一侧 | 主要载体 |
| --- | --- | --- | --- |
| 进程边界 | Android 宿主 Java | `libdexvm.so` | `NativeBridge` 及 JNI 函数 |
| 执行边界 | DEX 字节码 | Guest Native 指令 | Guest JNIEnv、NativeRuntime |
| 显示边界 | Guest View/Scene | 宿主真实 UI | `SCN1` 全量帧与增量补丁 |
| 能力边界 | Guest API | VM 或宿主平台 | 窄 `Vm*` facade 与 intrinsic |

## 3. 仓库与构建模块

当前 `settings.gradle.kts` 包含三个 Gradle 模块：

- `:app`：宿主应用、MCP、平台桥、Java UI，以及 `libdexvm.so` 的 C++ 源码。
- `:runtime-lib`：Guest Java/Android 基础 API，最终打包成
  `android-base.apk` 供 VM 引导使用。
- `:target-app`：功能与兼容性测试 APK，包含常见三方库、AndroidX、Native
  fixture 和框架探针。

仓库中的 `multi-app-a`、`multi-app-b` 目前没有写入根
`settings.gradle.kts`，因此不属于默认 Gradle 构建图。多应用能力的正式入口
仍是 `AppProcessManager` 和宿主 `GuestTask` 管理链。

### 3.1 C++ 链接单元

[CMakeLists.txt](../app/src/main/cpp/CMakeLists.txt) 用静态库表达主要实现域，
最后由 `dexvm` 共享库组合并只导出 JNI contract 符号。

| 目标 | 职责 |
| --- | --- |
| `dexvm_dex` | DEX 文件、code item、opcode、MUTF-8、校验 |
| `dexvm_memory` | 非移动对象堆、分配、句柄、GC 扫描支持 |
| `dexvm_runtime_primitives` | 定时队列等原生执行原语 |
| `dexvm_coroutine` | GuestTask、fiber 切换、多 Carrier 调度 |
| `dexvm_hostbridge` | Toast、通知、弹层、传感器、宿主 UI 请求队列 |
| `dexvm_runtime` | 对象模型、类链接、解释器、异常、内建类、Framework 语义、GC |
| `dexvm_jni` | Guest JNIEnv/JavaVM、引用表、反射、JNI native 绑定 |
| `dexvm_nativevm` | ELF、Guest 地址空间、AArch64 CPU、线程、TLS、signal、syscall |
| `dexvm_apk_resources` | APK zip、DEX 抽取、Manifest、资源表、资源 XML 与 assets |
| `dexvm_classpath` | LoaderRegistry、DexPathList 等价模型、DEX 归属 |
| `dexvm_binder` | Guest Binder 域 |
| `dexvm_framework` | 生命周期、measure/layout/draw 与渲染入口 |
| `dexvm_bridge` | ViewSnapshot、输入桥、UI 协议、Scene 全量帧与 patch |
| `dexvm_runtime_session` | App 进程、会话、窗口、展示与输入状态 |
| `dexvm_diagnostics` | 运行进度与设备考卷 |
| `dexvm_model` / `dexvm_render_contract` | 无实现依赖的共享接口模型 |
| `dexvm` | JNI 组合根和最终 `libdexvm.so` |

架构核查脚本 [architecture_boundaries.sh](../tools/architecture_boundaries.sh)
约束了底层模块不应反向引用上层、Guest JNI 不应依赖 NativeVM 内部实现、
`runtime_session` 不应依赖 JNI contract 等方向。

### 3.2 构建关系

1. `runtime-lib` 作为 Android application 编译 Guest Java。
2. `runtime-lib` 中的 JDK 源根（`java/**`、`javax/**`、`jdk/**`、`sun/**`）由独立
   `JavaCompile` 通过 `--patch-module java.base=...` 编译为 Java 17 字节码，避免与
   JDK 模块系统冲突；`guest-java-core.jar` 会排除 `builtin_classes.def` 登记的
   VM 内建类及其嵌套类，避免与 C++ 内建根类重复持有同一 descriptor。
3. `app:copyAndroidBaseAsset` 依赖 `runtime-lib:assembleDebug`，把调试 APK
   复制为宿主 asset `android-base.apk`。
4. `app` 启动 Guest 前，`BridgeBoot.resolve()` 将 asset 安装到宿主 files
   目录，再把其路径传给 native VM。
5. native 代码读取 `android-base.apk` 中的 `runtime.dex`，再叠加目标 APK。

## 4. 运行所有权

### 4.1 宿主与 VM

宿主进程级共享对象由
[HostApplication.java](../app/src/main/java/com/dexvm/host/HostApplication.java)
持有，当前包括：

- 一个 `ApkCatalog`。
- 一个 `GuestSessionCoordinator`。
- TLS、字体、Skia path 等宿主服务 worker 的一次性启动状态。

`MainActivity` 只负责当前前台显示和交互，不作为 VM 的永久所有权者。它通过
[ActivitySessionGateway.java](../app/src/main/java/com/dexvm/host/ui/ActivitySessionGateway.java)
向 MCP 暴露受限的 UI 操作面。

### 4.2 多 Guest App

[AppProcessManager](../app/src/main/cpp/runtime_session/app_process_manager.h)
管理逻辑上的多个 `AppProcess`。每个进程拥有独立对象：

- APK 路径与 runtime DEX 路径。
- VMState、Heap、ClassLinker、ClassLoader。
- `SessionState`，包括输入队列、frame 队列、窗口尺寸和停止状态。
- 运行进度、首屏窗口和最近 Scene 快照。
- 虚拟 PID、UID 与父 PID。

宿主 Java 侧对应的任务对象是
[GuestAppTask.java](../app/src/main/java/com/dexvm/host/runtime/GuestAppTask.java)。
打开新 APK 会创建新任务；切回已有 APK 时调用
`nativeSetActiveAppProcess()` 和 `nativeRequestAppProcessSnapshot()`，不会重建
已有 VM。

当前宿主只有一个前台 Guest 显示槽。`AppProcessManager.active_id_` 也是单值，
因此“多个 AppProcess 可存活”和“只有一个前台快照被显示”是两件不同的事。

还需要注意，`BindCurrentAppProcess()` 当前使用进程级共享的
`g_current_process`，不是按工作线程隔离的 thread-local。源码中的运行假设是
同一时刻只有一个活跃 VM 会话；因此当前的“多 App”首先应理解为多任务保存与
前台切换模型，不能直接等同于多个 VM 会话可以无约束地并行推进。若后续要增强
并行切换，应优先把当前进程绑定改为任务/Carrier 局部上下文。

### 4.3 单会话核心对象

[RuntimeContext](../app/src/main/cpp/runtime_session/runtime_context.h) 为单个
Guest 会话持有：

- `mem::Heap`
- `runtime::InternTable`
- `runtime::ClassLinker`

`RuntimeContext` 的注释明确其生命周期由会话编排层持有，JNI 适配器不得拥有
这些对象。这样可避免旧会话的 `VObject*` 进入新会话。

## 5. Guest App 启动与切换流程

```mermaid
sequenceDiagram
    participant User as 用户/MCP
    participant UI as MainActivity
    participant Task as GuestAppTask
    participant Host as 宿主服务
    participant JNI as NativeBridge
    participant VM as AppProcess/VM
    participant Surface as GuestSurfaceHost

    User->>UI: 点击已安装 APK
    UI->>Task: 按 APK 路径查找或创建任务
    UI->>Host: 推送系统服务快照，准备 runtime asset
    UI->>JNI: nativeCreateAppProcess(runtime, apk)
    JNI->>VM: 分配 AppProcess、虚拟 PID/UID
    JNI-->>UI: processId
    UI->>JNI: nativeSetAppProcessWindowSize
    UI->>JNI: nativeRunAppProcess（工作线程）
    VM->>VM: 打开 APK/DEX/Manifest，建立 ClassLinker
    VM->>VM: Application -> Provider -> Activity 生命周期
    VM->>VM: measure/layout/draw
    loop 16 ms
        UI->>JNI: nativePollAppProcessFrames(processId)
        JNI-->>UI: SceneFrame 或 ScenePatch 批次
        UI->>Surface: applyFrames
    end
    Surface-->>UI: 首帧可显示
    User->>Surface: 点击、输入、滚动、IME
    Surface->>JNI: 输入回灌
    JNI->>VM: 写入 SessionState 并唤醒 GuestTask
```

关键入口在
[MainActivity.java](../app/src/main/java/com/dexvm/host/ui/MainActivity.java)：

- `openGuestApp()`：任务查找和激活。
- `startGuestSession()`：在独立 32 MB 栈工作线程执行
  `nativeRunAppProcess()`。
- `startOrResumeGuestTask()`：已有存活进程时只切换 active process 并请求全量
  snapshot。
- `requestSessionExit()`：向当前 process 发出停止请求。

[GuestSessionPump.java](../app/src/main/java/com/dexvm/host/runtime/GuestSessionPump.java)
在主线程执行两类轮询：

- 约 16 ms 一次的 frame poll。
- 400 ms 一次的运行进度日志刷新。

## 6. DEX VM 核心

### 6.1 输入与类加载

[apk_resources/session.h](../app/src/main/cpp/apk_resources/session.h) 负责从
APK 或单 DEX 文件提取 `classes*.dex` 和 Manifest。每个 DEX 字节块由
[dex_file.h](../app/src/main/cpp/dex/dex_file.h) 解析 string/type/field/method、
class data、static value 与 bytecode。

[ClassLinker](../app/src/main/cpp/core/class_linker.h) 负责：

- boot/runtime 类与目标 App 类查找。
- loader 委派链。
- class define、resolve、verify 和初始化。
- `<clinit>` 并发观测与等待。
- DEX cache、数组类、基本类型类和方法/字段解析。
- 受限的宿主类 overlay 与反射桥接元数据。

### 6.2 解释执行

主解释器位于
[interpreter.cc](../app/src/main/cpp/core/interpreter.cc)。其核心行为包括：

- switch 解释循环和 DEX opcode 语义。
- 方法调用、虚调用、接口默认方法解析。
- 异常抛出、catch 查找和 pending exception。
- 字段、数组、字符串、类型转换和 monitor 语义。
- intrinsic/native/JNI/反射桥方法派发。
- dirty reference 卫生墙：非空引用必须命中堆对象起点，异常时给出引用形态和
  最近写点诊断。

`Value` 是 64 位统一槽。解释器内部每个 DEX vreg 占两个 32 位物理槽，从而在
两种宿主 ABI 上都能无损保存 64 位整数、浮点和宿主对象指针。

### 6.3 对象、堆与 GC

[vm_types.h](../app/src/main/cpp/core/vm_types.h) 定义 ART 风格最小对象模型：

- `ObjHeader` 只保存 klass 指针。
- `VObject` 的实例字段紧随对象头。
- `VArray`、`VString` 各有固定头布局。
- `VClass` 持有静态字段、实例字段、直接/虚方法、vtable、static storage。
- `VMethod` 可表示 DEX、intrinsic、JNI native、Host reflection 或 Guest
  Native 入口。

`Heap` 使用非移动 mark-sweep 模型。对象地址稳定可简化 JNI handle 和原生引用，
但堆需要保留分配区、存活块、空闲链和 pinned roots。解释器在解引用前执行堆归属
检查，GC 则依赖 Carrier/fiber 根范围扫描。

### 6.4 类和 API 的供给

当前 API 主要来自三处：

1. `runtime-lib/src/main/java/{java,javax,jdk,sun}/**`：Guest Java 核心类、恢复的 JDK
   实现及 VM 窄 facade。
2. `runtime-lib/src/main/java/android/**`：Guest Android/AndroidX-compatible
   API 形态。
3. `core/builtins*.cc` 与 `core/framework*.cc`：native intrinsic、宿主反射桥、
   Framework 语义和少量启动期根类。

[builtins.cc](../app/src/main/cpp/core/builtins.cc) 的
`BindWellKnownNatives()` 是 native 方法绑定的集中入口。
[builtin_classes.def](../app/src/main/cpp/core/builtin_classes.def) 是内建类
清单的单一来源，注册代码和构建派生会核对该清单。

## 7. Guest Native 执行

Guest APK 内的 `.so` 原则上不交给宿主 linker 原样加载；AArch64 Guest ELF
的执行链为：

```text
System.loadLibrary / dlopen
  -> native_manager
  -> NativeRuntime
  -> Guest ELF image
  -> GuestAddressSpace
  -> A64Cpu
  -> JNI_OnLoad / RegisterNatives
  -> Guest JNIEnv
```

> 默认构建拒绝 x86_64 Guest ELF。只有显式开启
> `DEXVM_ALLOW_HOST_ABI_GUEST=ON` 时，x86_64 宿主上的 x86_64 ELF 才由
> `native_manager` 的同 ABI 宿主后端经 `LoadNativeLibrary` 加载，不经过下方
> 的 Guest ELF/A64 链；该模式是不提供 Guest Native 隔离的兼容例外。完整
> 实现清单、支持矩阵、测试覆盖和待实现项见
> [Guest Native 运行时](guest-native-runtime.md)。

[NativeRuntime](../app/src/main/cpp/nativevm/native_runtime.h) 管理 Guest ELF
模块、导出符号、依赖、TLS、pthread 身份、虚拟进程信息和 JNI shell。
[guest_jni/jni_env.h](../app/src/main/cpp/guest_jni/jni_env.h) 提供与 Android
`jni.h` 槽位兼容的 JNIEnv/JavaVM 函数表。

当前 Native 侧按职责拆分：

| 领域 | 主要模块 |
| --- | --- |
| ELF/地址空间 | `elf_image.*`、`guest_address_space.*`、`module_loader.*` |
| CPU | `a64_cpu.*`、`a64_cpu_fp.*`、`a64_cpu_jit.*`、`a64_cpu_memory.*` |
| syscall | `syscall_dispatch.*`、`syscall_fd.*`、`syscall_vfs.*`、`syscall_io.*`、`syscall_event.*`、`syscall_net.*` |
| 线程/同步 | `guest_thread.*`、`guest_futex.*`、`thread_mutex/condition/rwlock.*` |
| ABI 辅助 | `guest_format.*`、`guest_math.*`、`guest_string.*`、`guest_signal.*` |

宿主构建同时产出 `arm64-v8a` 与 `x86_64`。Guest Native 主执行器当前以
`a64_*` 为核心，涉及地址空间、寄存器、SIMD/NEON、原子、异常与 syscall 的 ABI
投影；Guest ABI 支持矩阵见 [Guest Native 运行时](guest-native-runtime.md)，
32 位当前不支持。

## 8. 协程与多 Carrier 调度

[scheduler.h](../app/src/main/cpp/coroutine/scheduler.h) 采用 Go GMP 风格：

- G：`GuestTask` 与其固定容量 fiber 栈。
- M：`Carrier`，代表真实宿主 OS 线程。
- P：`Processor`，持有本地 run queue 和调度循环。

主要机制包括：

- local run queue 与跨 P work stealing。
- 全局 run queue 处理外部 spawn/wake。
- timer queue 处理 sleep/deadline。
- blocking native 时 handoff P，空闲后再取回。
- native 回调任务使用 affinity，固定在原 Carrier。
- GC safepoint、全局 stop-the-world 和 fiber 寄存器/栈根扫描。
- 六维任务状态和单队列归属，避免同一 GuestTask 被两个 Carrier 同时执行。

调度器头文件声明了锁顺序：

```text
safepoint_mu_
  -> pool_mu_
  -> wait_mu_
  -> tasks_mu_
  -> queue locks / affinity_mu
  -> work_mu_
  -> timer queue
```

新增并发路径应沿该方向加锁，任务执行期间不应持有调度器内部锁。

## 9. Guest Java 与宿主能力接缝

当前推荐模式是：

```text
Guest 公开 Java/Android 类
  -> 保存公开字段、参数校验、生命周期和组合语义
  -> 调用窄 Vm* facade
  -> LinkClass 后按 descriptor + 完整签名绑定 intrinsic
  -> VM backend
     或
     opaque host handle -> host bridge
```

已经使用或保留的代表性 facade 包括：

- `android.content.VmContext`
- `android.content.res.VmResources`
- `android.content.res.VmAssets`
- `android.view.VmHostView`
- `android.graphics.VmHostFonts`
- `android.graphics.VmHostSkiaPath`
- `android.hardware.VmHostSensors`
- `java.lang.VmThread`
- `java.util.concurrent.locks.VmPark`
- `java.io.VmFile`

这些类通常只暴露静态 native/helper，不保存公开业务状态。Guest 的 Context、
Thread、View 等公开状态机仍应位于 `runtime-lib`，native 侧只保存资源句柄和
后端状态。

### 9.1 宿主对象

宿主真实对象通过 long handle 或 registry id 在边界上传递，不应把宿主
`jobject` 地址存进 Guest 字段。当前相关入口包括：

- [HostObjectBridge.java](../app/src/main/java/com/dexvm/host/platform/HostObjectBridge.java)
- [HostUiBridge.java](../app/src/main/java/com/dexvm/host/platform/HostUiBridge.java)
- [builtins_view_seams.cc](../app/src/main/cpp/core/builtins_view_seams.cc)

反射和 View 创建任务由宿主 worker pool 执行；需要 Android UI 线程的操作通过
`runOnUiThread()` 投递。这样 Guest 可以同步得到句柄，而不把 Guest fiber 直接
暴露给 ART 的 JNI 栈校验路径。

## 10. Android Framework 仿真

Guest Framework 的主链位于 `core/framework_*`、`framework/*` 与
`runtime-lib/android/**`：

| 领域 | 主要实现 |
| --- | --- |
| Application/Provider/Activity | `framework/lifecycle_driver.*`、`framework_app.cc` |
| Window/Activity 状态 | `framework_activity_window.cc`、`runtime_session/guest_window.*` |
| Resource/Theme/AXML | `apk_resources/session.cc`、`framework_resources_theme.cc` |
| LayoutInflater | `framework_inflate.cc`、`builtins_inflater.cc` |
| View 语义 | `runtime-lib/android/view/*`、`framework_view*.cc` |
| Measure/layout/draw | `runtime-lib/android/view/*`、`framework/render.cc` |
| Canvas/Drawable | `runtime-lib/android/graphics/*`、`skia_path_worker.*` |
| Fragment/Dialog | `framework_fragment.cc`、`framework_dialog.cc` |
| Content/Binder/Intent | `framework_content_storage.cc`、`binder/*`、`framework_intent_identity.cc` |
| Media/Network | `framework_media.cc`、`framework_net.cc` |
| Sensors | `framework_sensor.cc`、`sensor_bridge.*`、`SensorBridge.java` |
| Bluetooth snapshot | `HostServiceSnapshot.java` 中的 adapter/device 投影 |

生命周期由
[LifecycleDriver](../app/src/main/cpp/framework/lifecycle_driver.h) 驱动。它从
Manifest 生成配置，实例化 Application、Provider 和 launcher Activity，并调用
对应生命周期。Provider 按 `initOrder` 降序初始化，launcher Activity 找到后才
进入窗口与首帧阶段。

资源访问不读取宿主 APK 的 `Resources`。VM 从 Guest APK 的
`resources.arsc`、AXML、zip entry 和 assets 中解析值，再通过 Guest
`Resources`/`VmContext` 投影给应用。

## 11. UI Scene 协议与宿主呈现

### 11.1 Guest 到宿主

[ui_bridge_protocol.h](../app/src/main/cpp/bridge/ui_bridge_protocol.h)
先把 Guest View 遍历为 `ViewSnapshot`，[scene_protocol.h](../app/src/main/cpp/bridge/scene_protocol.h)
再转换成与具体应用类无关的 `SceneFrame`。

当前 Scene 模型包含：

- 多层窗口：App、Popup、Dialog、System Overlay。
- 语义 role：Container、TextDisplay、TextEditable、ActionClick、Toggle、
  Choice、Range、Collection、Scrollable、Drawer、Image、Media、Surface、
  WebContent、Toolbar、DialogRoot、PopupRoot，以及辅助 visual trait。
- 显式 renderPath：Canvas、HostView、Plugin；每个节点只走一条主渲染路径。
- 节点类型：Group、Draw、Text、Image、Surface、Editable、Plugin、HostView
  （仅用于诊断与视觉内容分类，不参与控件选择）。
- 几何、矩阵、裁剪、alpha、elevation、z-order 和滚动反馈。
- Scroll 语义：axis、viewport、content、offset、range、scrollState、
  viewportOwner。
- Drawer 语义：side、open、progress、scrimColor、scrimAlpha。
- Layer 语义：kind、zOrder、modal、dimColor、dimAlpha、focusScope、
  outsideTapPolicy、rootCardBounds、visibility、transitionProgress。
- 文本、颜色、字体、图片、Drawable、Spans、圆角和资源引用。
- CheckBox、RadioButton、SeekBar、ProgressBar、RatingBar 等控件状态。
- Toolbar、列表、网格、无障碍范围、集合信息等语义属性。
- 有长度与类型约束的 typed property 表；未知 key 安全跳过。

`SCN1` 当前版本为 11（`SCN1 v11`）。首帧发送全量 `SceneFrame`，后续通常发送
`ScenePatch`；宿主收到 revision 不匹配、revision 校验失败或 patch 应用失败时，
请求重新发送全量 snapshot。Host 侧的 `SceneReader`/`SceneStore` 对 magic、
version、kind、长度、重复 property、类型、引用和资源上限做严格校验。

### 11.2 宿主显示

宿主接收链是：

```text
NativeBridge.nativePollAppProcessFrames()
  -> GuestSurfaceHost.applyFrames()
  -> SceneCodec.decodeFrame / decodePatch（内部 SceneReader）
  -> SceneStore 事务提交与索引
  -> GuestSceneView.setScene()（只做组件编排）
  -> SceneGeometry / ScenePainter / SceneStore
  -> HostWidgetAdapterRegistry / HostViewBinder / SurfaceController
  -> Android Canvas、宿主代理 View 与 Plugin
```

[GuestSceneView.java](../app/src/main/java/com/dexvm/host/scene/GuestSceneView.java)
是组合根，不再持有节点索引、Scene 字段解码、Widget 属性同步、Drawer 扫描、
Overlay 推断、滚动算法或点击识别。对应职责位于：

- `model/SceneStore`、`model/SceneIndex`：唯一 revision/index 所有者与事务提交。
- `geometry/SceneGeometry`、`SceneClipResolver`、`SceneHitTester`：统一坐标、
  裁剪、z-order 与命中。
- `paint/ScenePainter`、`SceneCanvasRenderer`、`SceneCanvasBand`：Canvas 层。
- `adapter/`：按 semantic role + traits + renderPath 选择 Host/Plugin Adapter；
  Canvas、Host View、Plugin 三条路径互斥。
- `controller/`：InputRouter、ViewportController、OverlayController、
  EditorController、SurfaceController。
- `codec/`：SceneCodec、SceneReader、SceneWriter。
- `accessibility/AccessibilityAdapter` 与 `diagnostics/SceneDiagnostics`。

[GuestSurfaceHost.java](../app/src/main/java/com/dexvm/host/runtime/GuestSurfaceHost.java)
负责：

- guest 逻辑窗口与宿主视口尺寸。
- 场景挂载和缩放。
- 首帧回调。
- 全量 snapshot 重新请求。
- Surface、IME 和 Popup anchor 对接。

### 11.3 输入回灌

触摸、按键、滚轮、手势、IME 与语义控件事件统一由
[InputRouter.java](../app/src/main/java/com/dexvm/host/scene/controller/InputRouter.java)
进入。宿主把未接管的 action、pointer、时间和坐标送入
`NativeBridge.nativeDispatchTouch()`，VM 写入当前 AppProcess 的
`SessionState.touch_events`，并唤醒正在等待的 GuestTask。

InputRouter 同时协调以下场景语义：

- 内容区纵向拖动可能由宿主本地接管，并向 Guest 补发一次 `ACTION_CANCEL`；
- 松手后由 `ViewportController` 维护短暂 fling、clamp 与滚动偏移；
- Drawer 边缘拖动、汉堡按钮和抽屉内点击会走语义化 drawer/object click 通道；
- Dialog/Popup 模态手势会限制在对应叠加层，避免穿透到下层页面；
- 可编辑节点、长按和宿主代理 View 点击会优先走 object id 通道。
- 输入目标被 Scene 删除时向 Guest 补发 CANCEL；
- IME text/composition/editorAction 与硬件按键也经过 InputRouter。

因此更准确地说，输入架构是“Scene 宿主预判与局部接管 + Guest 主语义分发”，
而不是所有 MotionEvent 都无条件原样送入 Guest。

语义化控件事件通过 object id 回灌，包括：

- click / long click / focus
- text / IME composition / IME action
- adapter item click / selection
- seek / rating / drawer
- toolbar menu / date-time fields / popup event
- key / generic motion / external Surface

object id 来自场景节点，不等同于 Android `mId`，因此无资源 id 的 View 也能稳定
寻址。

### 11.4 TextView/图像与 Host/Plugin 路径

节点呈现路径由 Scene 语义和 renderPath 决定，不读 Guest 类名：

- 静态文本：`semanticRole=TEXT_DISPLAY`、`renderPath=CANVAS`，由
  `SceneCanvasRenderer` 使用 StaticLayout 绘制，不创建宿主 TextView。
- 平台文本控件：`TEXT_DISPLAY + HOST_VIEW` 时由 `TextAdapter` 创建宿主
  TextView；`TEXT_EDITABLE + HOST_VIEW` 由 `EditableAdapter` 承接，
  `EditorController` 管理 IME 覆盖层、selection 与 editorAction。
- 图像：`IMAGE + CANVAS` 由 ScenePainter 解码并绘制；`IMAGE + HOST_VIEW`
  由 `ImageAdapter` 创建 ImageView，缓存 key 包含图片源身份与 generation。
- 表面/Web/媒体：`SURFACE`、`WEB_CONTENT`、`MEDIA` 走 `PLUGIN`，由
  `SurfaceController` 绑定原生 Surface、WebView 或 VideoView。
- 选择/范围/按钮：`TOGGLE`、`CHOICE`、`RANGE`、`ACTION_CLICK` 走
  `HOST_VIEW`，由对应 Adapter 创建并同步平台控件。

Layout 发布后的宿主 View 只做视觉代理，点击、长按、焦点、滚动等语义输入仍由
InputRouter 通过 object id/语义事件回灌 Guest；同一节点不会同时由 Canvas 与
宿主控件绘制。

组件边界、`SCN1 v11` 协议、输入状态机和验收定义见
[`ui-architecture.md`](ui-architecture.md)。

## 12. 宿主平台桥与控制面

### 12.1 异步平台桥

字体、Skia path、TLS、Toast、通知、Popup、传感器和窗口操作都采用“Guest 请求
入队，宿主 worker 消费，结果回灌”的形式。典型模式为：

```text
Guest/native enqueue
  -> NativeBridge.native*Take()
  -> BridgePump 轮询
  -> 宿主 Android API
  -> native*Complete / *Reply
  -> 唤醒 GuestTask
```

`native*Take()` 通常采用短超时，worker 线程可周期性检查退出条件。

蓝牙、网络、传感器、GPS 和其他系统能力的最终统一边界见
[`platform-capabilities.md`](platform-capabilities.md)。

### 12.2 当前平台能力边界

| 能力 | 当前实现 |
| --- | --- |
| Network/Connectivity | Guest socket/DNS/TLS、NetworkInterface、ConnectivityManager/WifiManager 投影 |
| Sensors | 宿主 SensorManager -> `nativeSensorPush` -> Guest SensorManager 回调 |
| Bluetooth | 宿主 adapter、enabled、name、address 和 bonded device 快照 |
| GPS/Location | 属于目标能力框架，当前代码尚未形成完整 LocationManager Runtime |
| Telephony/Audio/Camera | 已有部分 Guest API 或平台桥，完整设备语义按平台能力框架持续补齐 |

网络、传感器和蓝牙都不能通过伪造设备身份模拟成功。Guest 执行语义与 Host
设备 I/O 通过 Capability request/event 边界连接。

### 12.3 MCP

[McpServerService.java](../app/src/main/java/com/dexvm/host/mcp/McpServerService.java)
在宿主进程内提供本地 HTTP JSON-RPC 控制面。
[McpToolCatalog.java](../app/src/main/java/com/dexvm/host/mcp/McpToolCatalog.java)
定义 APK 管理、启动/停止、输入、UI 查询、截图、日志和属性等工具。

[McpVmGateway.java](../app/src/main/java/com/dexvm/host/mcp/McpVmGateway.java)
通过 `GuestSessionGateway` 将非主线程调用切到主线程，避免 MCP 直接持有具体
`Activity` 类型。MCP 属于控制与验证面，不参与 Guest 类加载或 UI 运行语义。

## 13. 状态与线程模型

当前系统至少有五类执行上下文：

| 上下文 | 所有权与限制 |
| --- | --- |
| 宿主 main thread | Activity、View、IME、截图和部分桥接命令 |
| Guest session worker | 每个 `nativeRunAppProcess()` 的 JNI 入口工作线程 |
| Carrier OS thread | 调度器 M，执行 GuestTask fiber 和非阻塞 native |
| 宿主 bridge worker | 字体、TLS、Skia、反射、Toast、通知、传感器等 |
| MCP worker | HTTP 请求解析，访问 UI 时投递到宿主 main thread |

状态所有权建议按以下原则判断：

- Guest Java 公开状态：`runtime-lib`。
- 单 App 执行状态：`AppProcess`、`VMState`、`RuntimeContext`、`SessionState`。
- 跨 App 的宿主状态：`HostApplication`、`ApkCatalog`、
  `AppProcessManager.active_id_`。
- 宿主 Android 对象状态：宿主 Java bridge，使用 handle 引用。
- 纯显示缓存：`GuestSceneView` 和 Scene renderer。

## 14. 扩展时沿哪条链修改

### 14.1 新增 Guest Java/Android API

1. 优先在 `runtime-lib` 实现公开类、字段和组合语义。
2. 只把真正需要 VM 或宿主能力的方法放入窄 `Vm*` facade。
3. 在 `builtins.cc` 的绑定入口按 descriptor、方法名、参数和返回类型绑定。
4. 在对应 `core/*` 或 `host_jni/*` 实现 backend。
5. 检查 `builtin_classes.def`，避免同一 descriptor 同时由 C++ 根类和 runtime
   DEX 持有。
6. 加入 API matrix、runtime coverage 或目标 App 探针。

### 14.2 新增 Framework 能力

按能力来源选择实现位置：

- 仅需 VM 数据：`core/framework_*.cc` 或 `apk_resources`。
- 需要真实 Android API：宿主 bridge + opaque handle。
- 仅需界面状态：`runtime-lib/android/**`。
- 需要遍历/布局/绘制：同时检查 `framework/render.cc`、`framework_view*.cc`
  和 `runtime-lib` 的方法组合。

### 14.3 新增 Scene 属性

一次改动通常需要同步以下位置：

1. `render_contract/scene_graph.h` 增加模型字段。
2. `bridge/ui_bridge_protocol.h` 增加属性 key，并确保 id 唯一。
3. `bridge/scene_protocol.cc` 完成属性投影、全量和 patch 编解码。
4. 如格式变化，同步提升 C++ `kSceneProtocolVersion` 与
   `model/SceneSemantics.VERSION`。
5. `codec/SceneReader.java` 与 `codec/SceneWriter.java` 增加编解码字段。
6. `model/SceneNode.java` / `SceneLayer.java` 公开模型字段，`SceneStore` 校验
   引用与上限。
7. 按职责让 `SceneGeometry`、`ScenePainter`、Adapter 或 Controller 消费新字段。
8. 添加 `scene_protocol_smoke`、`scene_runtime_tests.sh`、render 或设备视觉回归。

### 14.4 新增 Guest syscall 或 pthread 能力

1. 在 `syscall_dispatch.cc` 识别 syscall 号。
2. 按职责放入 `syscall_fd/vfs/io/event/net`，不要继续扩张单一分发文件。
3. 校验 Guest 地址、Guest FD、路径 root 和虚拟进程身份。
4. 未支持分支应显式返回相应 errno，不应静默成功。
5. 添加 NativeVM smoke 与 ABI fixture。

### 14.5 新增宿主平台桥

1. 定义小端、版本化、长度受限的 wire format。
2. native 侧提供入队和 `native*Take()` 阻塞/超时接口。
3. 宿主侧新增 `BridgePump` 消费者。
4. 结果经 `native*Complete`/`native*Reply` 回灌并唤醒等待任务。
5. 确保 worker 可退出、队列有界、超时明确。

## 15. 构建与验证

常用构建：

```powershell
.\gradlew.bat :runtime-lib:assembleDebug
.\gradlew.bat :app:assembleDebug
.\gradlew.bat :target-app:assembleDebug
```

仓库提供了以下静态检查和诊断工具，但其中部分脚本依赖 `rg`、Android SDK、
`javap`、设备或 `/tmp/vm_api.txt` 等前置产物，不应当视为无条件一键通过：

```powershell
bash tools/architecture_boundaries.sh
python tools/api_stub_gen.py /tmp/vm_api.txt
```

其中 `api_stub_gen.py` 会按输入 API dump 生成或更新 `api_stubs.inc`，属于生成
工具而非只读检查。`builtin_lib_audit.py` 当前仍引用旧 `runtime-libs` 路径和
`/tmp/vm_api.txt`，使用前需要先更新路径。运行这两类 Python 工具前都应确认
输入路径和预期差异。

测试脚本按领域分布在 `tools/`，代表性类别包括：

- `core_tests.sh`、`interpreter_smoke`、`gc_tests.sh`
- `jni_full_tests.sh`、`jni_deep_tests.sh`、`jni_shell_tests.sh`
- `nativevm_tests.sh`、`thread_wait_tests.sh`、`coroutine_tests.sh`
- `lifecycle_tests.sh`、`resource_tests.sh`
- `scene_protocol_tests.sh`、`scene_runtime_tests.sh`
- `render_tests.sh` 是当前 Scene host 验收的兼容入口；`ui_bridge_tests.sh` 已退役（旧 `runtime-libs`/桥接物化链已移除）
- `app_process_manager_tests.sh`、`device_tests.ps1`
- `runtime_completion_tests.sh`、`coverage_matrix_tests.sh`

`DEXVM_BUILD_DEVICE_TESTS` 默认为 OFF。需要可 `adb push` 的 smoke executable
时，通过 CMake 参数打开。

## 16. 当前边界与注意事项

1. **全量 APK 兼容是项目目标。** 不允许通过修改 APK、包名特判或应用专用补丁
   扩大覆盖；未建模 API、syscall、Native ABI 和 UI 行为都是需要补齐的缺口。
2. **不是独立 OS 进程隔离。** 多个 `AppProcess` 共享同一个 Android 宿主进程
   和 UID 权限基础；Guest PID/PGID/UID 主要是 VM 语义投影。
3. **宿主 UI 只有一个前台槽。** 多 App 可以存活，但当前显示、截图、输入和 MCP
   查询围绕 active process。
4. **Scene 是桥接协议。** 任一 revision、长度、属性 id 或 C++/Java 版本不一致
   都可能让 patch 被拒绝并触发全量重取。
5. **Guest 对象不能持有宿主 jobject。** 跨边界应使用 opaque handle；宿主对象
   释放后必须使对应 handle 显式失效。
6. **不要在 Guest fiber 栈上做宿主 ART AttachCurrentThread。** 当前 native
   contract 明确检查 GuestTask 栈边界，Carrier 应在 pthread 栈上完成 attach。
7. **未实现语义应显式失败。** API 桩、native call 和 syscall 不应返回会改变
   业务判断的伪成功值。
8. **公开状态机不要复制到 C++。** C++ 更适合保存 backend 资源、VM 元数据和宿主
   handle；公开字段和组合逻辑应尽量由 Guest Java 持有。
9. **Scene object id 与 Android view id 不同。** 无 id View 的自动化应使用
   object id。
10. **本文以当前实现为准。** 历史文档、规划稿和已删除文档只能作为背景，不能
    覆盖当前代码中的实际调用链。

## 17. 推荐阅读顺序

首次阅读建议按调用链而非目录字母顺序：

1. [MainActivity.java](../app/src/main/java/com/dexvm/host/ui/MainActivity.java)
2. [NativeBridge.java](../app/src/main/java/com/dexvm/host/NativeBridge.java)
3. [runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp)
4. [AppProcessManager](../app/src/main/cpp/runtime_session/app_process_manager.h)
5. [guest_session.h](../app/src/main/cpp/runtime_session/guest_session.h)
6. [LifecycleDriver](../app/src/main/cpp/framework/lifecycle_driver.h)
7. [ClassLinker](../app/src/main/cpp/core/class_linker.h)
8. [Interpreter](../app/src/main/cpp/core/interpreter.h)
9. [Scheduler](../app/src/main/cpp/coroutine/scheduler.h)
10. [NativeRuntime](../app/src/main/cpp/nativevm/native_runtime.h)
11. [Scene Protocol](../app/src/main/cpp/bridge/scene_protocol.h)
12. [GuestSceneView.java](../app/src/main/java/com/dexvm/host/scene/GuestSceneView.java)
13. [SceneCodec.java](../app/src/main/java/com/dexvm/host/scene/codec/SceneCodec.java)
    / [SceneStore.java](../app/src/main/java/com/dexvm/host/scene/model/SceneStore.java)
14. [McpVmGateway.java](../app/src/main/java/com/dexvm/host/mcp/McpVmGateway.java)

掌握这十四处即可沿“安装 -> 启动 -> 执行 -> 出帧 -> 输入 -> 自动化”完整追踪
主链；其余模块可按故障域再深入。
