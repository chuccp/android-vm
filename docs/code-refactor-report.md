# nestVM 代码重构报告

> 项目名称：nestVM（更名前使用 DexVM）。本文为便于对应当前源码，在描述现状时保留迁移前的 `dexvm`/`guest` 路径与符号；目标命名和迁移边界见 [2.6](#26-项目更名与文件名去-guest-方案)。  
> 审计日期：2026-12-23  
> 方式：只读静态检查、调用关系检索与构建配置核对  
> 限制：未执行代码、脚本、构建或测试，未修改任何源码；本文不构成行为一致性验证结果。

## 1. 问题分析

### 1.1 检查范围与技术画像

本次检查重点覆盖宿主 Java、C++ VM 核心、JNI contract、Guest Native、Scene 桥、`runtime_session`、构建配置和测试脚本。`runtime-lib` 的公开 API 及大量 vendored JDK 实现、`target-app` 的 AndroidX/fixture 只做了结构、构建和调用抽查。`reference/`、`runtime-libs/build`、各模块 `build/`、`.cxx/` 和 `tests/out/` 是参考或生成物，不参与源码统计；其中 `reference/` 和构建目录已被 [`.gitignore`](../.gitignore) 排除。

| 维度 | 现状 |
| --- | --- |
| 语言 | 宿主及 `runtime-lib` 为 Java 17；C++20，启用 `-fno-exceptions -fno-rtti`；含 AArch64 汇编；`target-app` 为 Java 11 |
| Android 环境 | 宿主 `minSdk=31`、`compileSdk/targetSdk=35`；`target-app` 为 `minSdk=26`、`compileSdk/targetSdk=37`；宿主要由 Android Framework/NDK 提供能力 |
| 构建系统 | Gradle 9.6.0、Android Gradle Plugin 9.3.0、CMake 3.22.1；ABI 为 `arm64-v8a`、`x86_64`；配置见 [build.gradle.kts](../build.gradle.kts#L1-L3)、[app/build.gradle.kts](../app/build.gradle.kts#L7-L17) 和 [CMakeLists.txt](../app/src/main/cpp/CMakeLists.txt#L6-L18) |
| 工程模块 | `:app`、`:runtime-lib`、`:target-app`，见 [settings.gradle.kts](../settings.gradle.kts#L20-L22)；C++ 端拆成静态库目标并由最终 `dexvm` 共享库组合 |
| 系统形态 | Android 宿主 UI/MCP/平台桥 + JNI contract + 自研 DEX VM/AArch64 Guest Native VM；Guest API 由 `runtime-lib` 与 C++ intrinsic 共同提供 |
| 配置与数据 | Gradle 属性、CMake 选项、C++/Java 常量、`SharedPreferences`、`files/apps` APK 目录、宿主蓝牙/网络/传感器/位置快照，以及 guest SQLite/SQLite Bridge |

技术栈识别依据包括 [runtime-lib/build.gradle.kts](../runtime-lib/build.gradle.kts#L22-L37)、[target-app/build.gradle.kts](../target-app/build.gradle.kts#L9-L29)、[VmSettings.java](../app/src/main/java/com/dexvm/host/settings/VmSettings.java#L9-L34) 和上述 CMake 配置。

项目已有值得保留的基础：三个 Gradle 模块边界清晰，[AppProcessManager](../app/src/main/cpp/runtime_session/app_process_manager.h#L16-L84) 提供了会话级的 VM 容器，Scene 端已按 model/geometry/painter/adapter/controller 分解，[HostApplication](../app/src/main/java/com/dexvm/host/HostApplication.java#L17-L77) 持有进程级服务，[host_env.sh](../tools/host_env.sh#L1-L183) 已开始统一测试环境的工具链解析。重构目标应是补齐这些边界，而不是推倒现有结构。

### 1.2 高优先级问题

#### 1.2.1 模块依赖不单向，CMake 依赖图与真实依赖图不一致

代码目录看起来分层，但 include 关系存在真实环：

| 依赖环 | 证据 |
| --- | --- |
| `core` ↔ `guest_jni` | [gc.cc](../app/src/main/cpp/core/gc.cc#L37) 直接 include `guest_jni/jni_env.h` 以扫描 JNI 根；[jni_env.cc](../app/src/main/cpp/guest_jni/jni_env.cc#L17-L24) 又依赖 `core` 的 ClassLinker、Interpreter、Exception、ThreadRuntime |
| `core` ↔ `framework` | [framework_dialog.cc](../app/src/main/cpp/framework/intrinsics/framework_dialog.cc#L30) 使用 `framework/view_root_runtime.h` 的窗口管理器；[lifecycle_driver.cc](../app/src/main/cpp/framework/lifecycle_driver.cc#L19-L26) 使用 `core` 的 ClassLinker、内建注册和对象模型 |
| `core` ↔ `bridge` | [framework_view.cc](../app/src/main/cpp/framework/intrinsics/framework_view.cc#L48-L50)、[framework_gles.cc](../app/src/main/cpp/framework/intrinsics/framework_gles.cc#L79) 使用 bridge 的点击和 surface 接口；[ui_bridge_protocol.cc](../app/src/main/cpp/bridge/ui_bridge_protocol.cc#L24-L31) 又依赖 `core` 与 `framework` |
| `core` ↔ `runtime_session` | [framework_os.cc](../app/src/main/cpp/framework/intrinsics/framework_os.cc#L12) 和 [framework_os.cc:2153](../app/src/main/cpp/framework/intrinsics/framework_os.cc#L2153-L2164) 直接访问当前 AppProcess/SessionState；[app_process_manager.cc](../app/src/main/cpp/runtime_session/app_process_manager.cc#L12-L14) 又使用 `core` 的 VMState、scope 和 Heap |
| `runtime_session` ↔ `framework` | [guest_session.h](../app/src/main/cpp/runtime_session/guest_session.h#L9) include `framework/lifecycle_driver.h`；[view_root_runtime.h](../app/src/main/cpp/framework/view_root_runtime.h#L10) include `runtime_session/guest_window.h` |
| `nativevm` ↔ `native_binding` | [syscall_dispatch.cc](../app/src/main/cpp/nativevm/syscall_dispatch.cc#L9) include `native_binding/native_manager.h`；[native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc#L44-L46) 依赖 `nativevm`。这也是一个可直接移除的无效 include，见下文 |
| `core` ↔ `model` | [object_access.h:8](../app/src/main/cpp/model/object_access.h#L8) include `core/vm_types.h`；`core/builtins_api/common.h` 等又 include `model/object_access.h` |
| `core` ↔ `classpath` | [class_linker.h:17](../app/src/main/cpp/core/class_linker.h#L17) include `classpath/loader_registry.h`；[loader_registry.h:21](../app/src/main/cpp/classpath/loader_registry.h#L21) include `core/vm_types.h`，[loader_registry.cc:12](../app/src/main/cpp/classpath/loader_registry.cc#L12) include `framework/intrinsics/framework_api/misc.h` |
| `core` ↔ `apk_resources` | `core` 多个 builtins 与 [framework_builtins.h:16](../app/src/main/cpp/framework/intrinsics/framework_builtins.h#L16) include `apk_resources/session.h`；[apk_resources/session.cc:4–5](../app/src/main/cpp/apk_resources/session.cc#L4-L5) 又 include `core/guest_metrics.h`、`core/view_diag.h` |

CMake 也没有表达这些依赖：

- `dexvm_runtime_session` 只链接 `dexvm_model`，见 [CMakeLists.txt:50–57](../app/src/main/cpp/CMakeLists.txt#L50-L57)，但其源码依赖 `core`、`framework`、`bridge`。
- `dexvm_jni` 只链接 `dexvm_nativevm` 和 `dexvm_model`，见 [CMakeLists.txt:153–161](../app/src/main/cpp/CMakeLists.txt#L153-L161)，但其源码直接使用 `core`。
- `dexvm_framework` 只链接 `dexvm_model` 和 `dexvm_render_contract`，见 [CMakeLists.txt:221–228](../app/src/main/cpp/CMakeLists.txt#L221-L228)，但实现依赖 `core` 并间接触及 bridge。
- `dexvm_runtime` 只声明 `dexvm_hostbridge`、`dexvm_model`、`dexvm_runtime_primitives`，见 [CMakeLists.txt:149–151](../app/src/main/cpp/CMakeLists.txt#L149-L151)，但其源码使用 `classpath`、`apk_resources` 和 `guest_jni`。
- `dexvm_apk_resources` 只链接 `dexvm_model`，`dexvm_classpath` 也只链接 `dexvm_model` 与 `dexvm_apk_resources`，见 [CMakeLists.txt:207–215](../app/src/main/cpp/CMakeLists.txt#L207-L215)，但二者源码又反向 include 了 `core`，形成上表所述的双向依赖。
- `dexvm_apk_resources` 还直接包含 zlib 与 `hostbridge/host_values.h`，见 [session.cc:3–7](../app/src/main/cpp/apk_resources/session.cc#L3-L7)，但目标只链接 `dexvm_model`；zlib 的链接被推迟到最终共享库，hostbridge 依赖也未在目标层声明。
- 外部库依赖也不是按目标声明的：z 只出现在 `dexvm_diagnostics`、设备测试可执行目标和最终 `dexvm` 的链接行；`dexvm_runtime`（[builtins_io.cc:38](../app/src/main/cpp/core/builtins_io.cc#L38)）、`dexvm_nativevm`（[external_call.h:15](../app/src/main/cpp/nativevm/external_call.h#L15)、[native_runtime.cc:17](../app/src/main/cpp/nativevm/native_runtime.cc#L17)）和 `dexvm_apk_resources` 都直接使用 zlib，却没有在自己目标中声明 z。最终目标的全量链接再次掩盖了目标边界。
- 最终 [dexvm 目标](../app/src/main/cpp/CMakeLists.txt#L255-L288) 链接全部库，掩盖了缺失的依赖声明和环。单个静态库无法按 CMake 图独立链接，模块边界无法由构建系统验证。

[architecture_boundaries.sh](../tools/architecture_boundaries.sh#L22-L31) 本应发现部分问题，但规则自身已漂移：它仍检查已不存在的 `coroutine` 目录（第 29 行），而按第 26 行对 `nativevm` 禁止 `native_binding/` 的规则，[syscall_dispatch.cc:9](../app/src/main/cpp/nativevm/syscall_dispatch.cc#L9) 会直接命中。也就是说，静态脚本、实际依赖和 CMake 目标图现在不是同一个架构事实。

**影响：** 依赖方向无法通过编译或链接强制执行，任何一次修改都可能跨越 core、JNI、framework、session 和 scene 多层；后续拆分文件或增加 API 时，环会继续扩大。

#### 1.2.2 `GuestVmState` 是所有领域共享的可变状态集合，GC 根关系依赖隐含约定

[VMState](../app/src/main/cpp/core/interpreter.h#L196-L229) 持有 `GuestVmState* guest`，而 [GuestVmState](../app/src/main/cpp/vm/runtime_state.h#L69-L203) 把以下互不相同的状态放在同一个结构体中：

- Service、Provider、ContentResolver 生命周期；
- View 的全部属性、焦点、动画、Accessibility、点击监听、绘制命令；
- WindowManagerRuntime、Looper、ThreadLooper；
- GL/EGL surface；
- 进程身份、UID/PID、系统服务指针和显示指标 fallback；
- 与宿主 View、WebView、通知、传感器等有关的会话数据。

`VMState::guest` 在 C++ 中约有 490 处直接字段访问。更关键的是，这个结构体同时被 `core`、`framework`、`bridge`、`runtime_session`、`diagnostics` 和 JNI 层直接修改，没有明确的数据所有者。

GC 根处理也依赖分散约定。`MarkGuestVmStateRoots()` 只显式标记了点击监听、弹窗引用、输入法管理器、Service 记录和 JNI 强引用，见 [gc.cc:440–471](../app/src/main/cpp/core/gc.cc#L440-L471)。其余大量对象指针依赖各写入点在业务代码中调用 `heap->Pin(...)` 来保活，例如 [framework_view.cc:344–345](../app/src/main/cpp/framework/intrinsics/framework_view.cc#L344-L345)、[framework_view_state.cc:263–264](../app/src/main/cpp/framework/intrinsics/framework_view_state.cc#L263-L264) 和 [framework_view.cc:2621](../app/src/main/cpp/framework/intrinsics/framework_view.cc#L2621)。这意味着“字段是 GC 根”与“字段必须在使用点额外 Pin”之间没有集中约定，新增字段容易漏根或漏解绑。本文无法从静态代码证明当前存在具体漏根，但该结构本身具有高风险，且后续拆分必须把这部分作为首要验证对象。

会话解析同样存在隐式回退：[scope_state.h](../app/src/main/cpp/core/scope_state.h#L24-L31) 的 `CurrentVMState()` 在没有 TLS 绑定时会回退到进程级 `g_active_vm_state`。只要某个宿主线程漏掉显式作用域绑定，就可能操作另一个 AppProcess 的状态。

#### 1.2.3 JNI contract 承担了 VM 启动与会话编排，边界过重

[runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3366-L3833) 同时包含：

- 应用/会话启动：读取路径、加载 DEX、注册内建类、安装资源、运行生命周期、回灌进度；
- 应用进程启动与释放；
- Java/Native 桥接与宿主类解析；
- Bridge metadata 扫描和解析；
- UI、TLS、字体、SQLite 等原生入口；
- JNI 方法注册表，见 [runtime_contract.cpp:4353](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4353-L4490)。

其中 `RunApkLifecycleImpl()` 约 470 行，[NativeRunApkSession()](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3837-L3877) 和 [NativeRunAppProcess()](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3913-L3957) 又各自完成一套会话状态切换、运行标志维护、清理和字符串返回。真正的会话状态机和启动序列应属于 `runtime_session`；JNI 层只保留参数/结果转换、宿主集成接线和异常边界。目前 JNI 层既无法被直接单元测试，也让“legacy 单会话路径”和“多 AppProcess 路径”容易继续分叉。

同一个文件里的宿主类借用链路还被源码中的注释开关禁用：[SetBridgeClassResolver / SetBridgeMethodRefresher](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3446-L3451) 已被注释，但相关的 `HostBridgeResolveClass`、`HostEnsureBridgeMethod`、metadata 解析和入口 API 仍保留。如果禁用是永久产品决策，这些代码就是高置信死路径；若只是临时关闭，应改为明确的构建/运行配置，而不是靠注释保留。

此外，[device_exam.cc](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc#L1) 有 6,243 行诊断/生命周期探针代码，仍被编入最终 VM。它是产品诊断能力而非纯单元测试，但当前文件混合了设备测试、信号保护、生命周期复现、UI 桥和各类探针，难以维护。

下表列出当前最明显的“职责混合”文件；其中大文件不一定都需要拆，像 4,057 行的[解释器主循环](../app/src/main/cpp/core/interpreter.cc)和 [SceneStore](../app/src/main/java/com/dexvm/host/scene/model/SceneStore.java) 的事务模型本身有较强的内聚性，不应只因行数拆分。

| 文件 | 行数 | 主要职责混合 |
| --- | ---: | --- |
| [runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp) | 5,132 | JNI + 会话启动 + 应用进程管理 + 宿主反射 + bridge metadata + UI/TLS 入口 |
| [framework_builtins.cc](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc) | 5,004 | 内建类注册、Framework API、服务、View seam、系统属性、窗口/组件语义 |
| [device_exam.cc](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc) | 6,243 | 设备考卷、启动复现、信号保护、生命周期与 UI 探针 |
| [framework_resources_theme.cc](../app/src/main/cpp/framework/intrinsics/framework_resources_theme.cc) | 4,115 | Resources、Theme、AXML、Assets、Drawable、ColorStateList、VectorDrawable |
| [HostObjectBridge.java](../app/src/main/java/com/dexvm/host/platform/HostObjectBridge.java) | 995 | 宿主对象句柄、反射调用、参数编解码、UI 队列、MediaPlayer 兜底 |
| [MainActivity.java](../app/src/main/java/com/dexvm/host/ui/MainActivity.java) | 854 | 桌面 UI、APK 导入、任务表、会话启动/停止、桥接线程启动、帧轮询、最近任务切换 |
| [InputRouter.java](../app/src/main/java/com/dexvm/host/scene/controller/InputRouter.java) | 1,003 | 触摸、手势、长按、Host 控件、IME、按键、滚轮、滚动、Drawer、选择器 |
| [McpHttpServer.java](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java) | 776 | HTTP 传输、JSON-RPC、工具分发、上传、截图、日志、UI 等待 |

同样存在过长函数。例如 [RegisterOsPlatformBuiltins()](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L1981-L2536) 约 555 行，[RegisterViewDomainBuiltins()](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L2536-L3004) 约 468 行，[RegisterContentResourcesBuiltins()](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L3004-L3626) 约 622 行，[RegisterBridgeOnlySeams()](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L4265-L4746) 约 481 行。它们以重复的 `AddIntrinsicMethod`/`MakeClass` 语句为主，适合按领域拆成注册编译单元，并在领域内用小型绑定表减少重复，而不需要引入通用注册框架。

#### 1.2.4 关键配置存在多份来源，且已出现值不一致

- [runtime-lib/build.gradle.kts:56–59](../runtime-lib/build.gradle.kts#L56-L59) 在环境变量缺失时回退到 `/Users/cao/Library/Android/sdk`，这是开发机私有路径，直接破坏可移植构建。
- Java 端默认窗口为 `720x1600`，见 [SurfaceHost.java:52–53](../app/src/main/java/com/dexvm/host/runtime/SurfaceHost.java#L52-L53)、[AppTask.java:13–14](../app/src/main/java/com/dexvm/host/runtime/AppTask.java#L13-L14)；C++ 端默认窗口为 `720x1280`，见 [app_process_manager.h:38–39](../app/src/main/cpp/runtime_session/app_process_manager.h#L38-L39)、[guest_window.cc:10–11](../app/src/main/cpp/runtime_session/guest_window.cc#L10-L11)。现有代码通常会在启动前由 Java 覆盖窗口尺寸，但这两组默认值代表不同的边界约定，缺少单一说明；不能仅凭“更合理”就擅自统一，需要确认意图和所有无窗口尺寸入口。
- 同一个窗口钳制规则在 C++ 的两个 JNI 函数中重复，并在 Java 再复制一份：[runtime_control_jni.cc:342–344](../app/src/main/cpp/contract/host_jni/runtime_control_jni.cc#L342-L344)、[runtime_contract.cpp:4051–4053](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4051-L4053)、[SurfaceHost.java:23–34](../app/src/main/java/com/dexvm/host/runtime/SurfaceHost.java#L23-L34)。
- Scene 协议实际版本为 12：[scene_protocol.h:12](../app/src/main/cpp/bridge/scene_protocol.h#L12)、[SceneSemantics.java:5](../app/src/main/java/com/dexvm/host/scene/model/SceneSemantics.java#L5)，但 README、框架文档、多个 codec 注释和测试标签仍是 “SCN1 v11”，见 [README.md:222](../README.md#L222)、[docs/framework.md:501](../docs/framework.md#L501) 和 [SceneReader.java:22](../app/src/main/java/com/dexvm/host/scene/codec/SceneReader.java#L22)。代码比较的是当前常量，不会因此误判，但文档/测试意图已经失真。
- MCP 默认端口 `18765` 在 13 个 PowerShell 脚本中重复作为参数默认值，例如 [scene_runtime_tests.ps1:3](../tools/scene_runtime_tests.ps1#L3) 和 [mcp_forward.ps1:3](../tools/mcp_forward.ps1#L3)；生产 Java 侧本身已通过 [McpHttpServer.PORT](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L46-L47) 集中，但脚本仍各自维护同一数字。
- `host_env.sh` 解析 Android 平台时选择“最新安装的 platform”，见 [host_env.sh:140–147](../tools/host_env.sh#L140-L147)，而 `runtime-lib` 固定以 API 35 编译，见 [runtime-lib/build.gradle.kts:56–59](../runtime-lib/build.gradle.kts#L56-L59)。主机测试与 guest boot 库可能使用不同 platform 的 `android.jar`，这在 API 兼容层中会制造难以发现的测试偏差。
- 部分测试脚本仍绕过 `host_env.sh` 硬编码 Android Studio JBR，见 [scene_runtime_tests.sh:7–10](../tools/scene_runtime_tests.sh#L7-L10) 和 [build_runtime_dex.sh:24–25](../tools/build_runtime_dex.sh#L24-L25)。这是工具层配置散落的直接例子。

#### 1.2.5 目标应用/私有库特判进入了生产内核

README 明确规定不得依赖包名特判、类名特判或应用专用补丁，见 [README.md:7–9](../README.md#L7-L9)。但源码仍存在以下特殊分支：

| 位置 | 特判 | 性质 |
| --- | --- | --- |
| [native_manager.cc:1298–1306](../app/src/main/cpp/native_binding/native_manager.cc#L1298-L1306) | `libsgmainso` 触发 JIT watch base 和专门诊断 | 生产路径；至少影响诊断/JIT 观测 |
| [guest_native_jni_runtime.cc:563–610](../app/src/main/cpp/native_binding/guest_native_jni_runtime.cc#L563-L610) | `doCommandNative`、`libsgmainso` 控制 JNI 日志与记录 | 诊断路径，但含运行时字符串搜索 |
| [jni_env.cc:628–643](../app/src/main/cpp/guest_jni/jni_env.cc#L628-L643) | `doCommandNative`、`cL` 控制 JNI ring 记录 | 热路径上的诊断记录 |
| [syscall_vfs.cc:86–89](../app/src/main/cpp/nativevm/syscall_vfs.cc#L86-L89) | `SGLib`、`sgmain` 路径专门记录日志 | 日志分支 |
| [loader_registry.cc:26–36](../app/src/main/cpp/classpath/loader_registry.cc#L26-L36) | `sgmain`、`SGLib` 打开成功/失败专门记录日志 | 日志分支 |
| [scene_protocol.cc:1035–1045](../app/src/main/cpp/bridge/scene_protocol.cc#L1035-L1045) | `ZUILinearLayout2` 类名触发场景日志 | 生产构建中的日志分支 |
| [external_call_process.cc:779–782](../app/src/main/cpp/nativevm/external_call_process.cc#L779-L782) | 无包名时把 logcat 伪装成 `com.coke.testapp` | 命令模拟输出 |
| [HostDiagnosticsController.java:46–53](../app/src/main/java/com/dexvm/host/diagnostics/HostDiagnosticsController.java#L46-L53)、[ApkCatalog.java:144–149](../app/src/main/java/com/dexvm/host/catalog/ApkCatalog.java#L144-L149) | 按名称找 “zhihu”，并回退到 `zhihu.apk` | 显式测试应用诊断 |

其中多数是日志或诊断开关，不等于业务逻辑错误，但它们违反了项目自述的“泛化 VM”原则，并把测试目标的名字、库名和命令名固化到 VM 内核。更严重的是，这些判断会参与热路径（JNI、syscall、Scene 生成），使性能与日志行为依赖具体应用。

建议把这些内容移入独立的、可配置的 probe/diagnostic 组件：VM 核心不识别具体应用或安全库名称；确需保留的复现能力通过显式实验参数或诊断入口注入，不能成为默认分支。删除日志会产生可观察的日志差异，必须同步调整依赖这些日志的验收脚本。

#### 1.2.6 文档、测试入口和协议说明已经与当前代码相互矛盾

- README 仍宣称存在 GuestTask、多 Carrier、work stealing 和 `coroutine/` 目录，见 [README.md:24–38](../README.md#L24-L38)、[README.md:83–90](../README.md#L83-L90) 和 [README.md:213–222](../README.md#L213-L222)。这些目录/测试文件已不存在；CMake 也没有 `dexvm_coroutine` 目标。源码实际采用“一个 Java 线程对应一个宿主 OS 线程”的模型，见 [builtins_thread.cc:1–6](../app/src/main/cpp/core/builtins_thread.cc#L1-L6)。
- [docs/framework.md:367–398](../docs/framework.md#L367-L398) 仍把已删除的协程调度器写成当前架构，并指向不存在的 `coroutine/scheduler.h`；第 123 行、第 192 行也有失效描述。
- `docs/runtime-implementation.md` 开头仍标注“当前尚未实施”，见 [docs/runtime-implementation.md:1–5](../docs/runtime-implementation.md#L1-L5)，但第 9.10 节记录该线程改造已经完成，见 [同一文件:609–619](../docs/runtime-implementation.md#L609-L619)。文档状态自相矛盾。
- [tools/device_tests.ps1:24](../tools/device_tests.ps1#L24) 默认包含 `coroutine_smoke`，[第 88–92 行](../tools/device_tests.ps1#L88-L92) 指向不存在的 `tests/core/coroutine_smoke.cc`。按当前文件清单，默认设备测试入口无法完整构建。
- [README.md:219](../README.md#L219) 列出的 `coroutine_tests.sh` 不存在；[README.md:258](../README.md#L258) 指向不存在的 scheduler 头文件。
- 测试文本仍标记 v11，例如 [scene_protocol_smoke.cc:199–200](../app/src/main/cpp/tests/core/scene_protocol_smoke.cc#L199-L200) 和 [SceneRuntimeSelfTest.java:135–136](../tests/scene-runtime-src/SceneRuntimeSelfTest.java#L135-L136)。这些断言比较的是当前常量，不是硬编码的 11，因此当前不会因版本 12 失败，但标签会误导维护者。
- 很多源码注释继续引用不存在的设计文档，例如 [heap.cc:4](../app/src/main/cpp/memory/heap.cc#L4) 的 `docs/multi-carrier-coroutine-implementation.md` 和 [interpreter.h:215](../app/src/main/cpp/core/interpreter.h#L215-L217)。

这些问题不影响当前运行，却会直接误导下一轮重构：源码说明的架构并不是构建出来的架构。

### 1.3 中低优先级问题

#### 1.3.1 重复实现

1. **ViewTreeExporter 注册表有两套。** [bridge.h:46–47](../app/src/main/cpp/bridge/bridge.h#L46-L47) 和 [render_output.h:131–146](../app/src/main/cpp/render_contract/render_output.h#L131-L146) 各自保存一份 exporter；[RegisterUiBridgeProtocol()](../app/src/main/cpp/bridge/ui_bridge_protocol.cc#L2554-L2557) 每次都要同时设置两份。生产首帧使用 `dexvm::render` 的一份，[render.cc:4856–4857](../app/src/main/cpp/framework/render.cc#L4856-L4857)；诊断代码仍读 bridge 的一份，[device_exam.cc:4347](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc#L4347)。这是重复状态源，存在两边不同步的风险。
2. **窗口钳制和默认尺寸至少四份。** C++ 两处相同钳制，Java 常量及 Java fallback 各一份；默认高度还出现 1280/1600 分叉，见 1.2.4。应至少抽取 C++ 公共函数，并决定是否统一 Java/C++ 默认值。
3. **会话启动序列重复。** Native 单会话入口和 AppProcess 入口都包含 running 标记、锁、清理和结果处理；[MainActivity](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L677-L731) 中又有多处“设置 active process + 窗口尺寸 + 请求 snapshot”的重复组合。前两项应分别收敛到 `runtime_session` 与宿主任务状态对象。
4. **同一行重复调用。** [MainActivity.java:712–716](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L712-L716) 连续两次调用 `surfaceHost.setProcessId(createdId)`。这是确定无作用的重复语句，可直接删除。
5. **测试编译与执行方式重复。** 多个 shell 手工列出完整 C++ 源文件与编译参数，例如 [nativevm_tests.sh:825–847](../tools/nativevm_tests.sh#L825-L847) 和 [core_tests.sh:11–24](../tools/core_tests.sh#L11-L24)。每增加一个源文件/链接依赖都要同步多处，且与 CMake 图不是同一事实源。应先增加一个公共的 host test 构建函数/目标，再逐步迁移，避免一次性重写所有测试脚本。

#### 1.3.2 死代码、空实现和调试残留

- [binder_domain.cc](../app/src/main/cpp/binder/binder_domain.cc#L1-L2)、[memory/handle_table.cc](../app/src/main/cpp/memory/handle_table.cc#L1-L2)、[framework/framework.cc](../app/src/main/cpp/framework/framework.cc#L1-L2) 都是两行空命名空间；`binder_domain.cc` 是空 `dexvm_binder` 目标的唯一实现文件，另外两个文件也只是加入了各自库的空编译单元。它们被 CMake 和最终共享库静态链接，确定未提供任何行为。
- `bridge::LastPresentedViewTree()`、`ClearLastPresentedViewTree()` 没有调用点，见 [bridge.cc:26–39](../app/src/main/cpp/bridge/bridge.cc#L26-L39)；`UIBridge::first_full_tree()` 只被赋值、从未读取，见 [bridge.h:66–76](../app/src/main/cpp/bridge/bridge.h#L66-L76)。
- `runtime_contract.cpp` 中 `g_host_view_class_map` 只在 [第 3562 行](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3562-L3569) 用于打印一次数量；对应的设置函数 [NativeSetHostViewClassMap()](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4340-L4351) 未在 JNI 注册表中，也没有 Java 声明。整条路径是死的。
- [g_app_process_host_context](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3882-L3895) 只有写和删除，没有任何读取；它可能是为宿主 Context 保留的全局引用锚点，但当前注释也说明“只存不用”。这类隐式生命周期锚点应改成显式 `AppProcess` 持有，或删除。
- [jni_env.cc:628–643](../app/src/main/cpp/guest_jni/jni_env.cc#L628-L643) 的 JNI 调用环是每线程 512 个，操作记录 1024 个 `std::string`，并且每次 JNI 调用都会无条件写入（[jni_env.cc:666](../app/src/main/cpp/guest_jni/jni_env.cc#L666)）。实际读取只发生在 `native_verbose` 路径。即使功能正确，这也是给每条 JNI 调用增加字符串构造、动态分配和每线程约 50KB 对象开销的诊断残留。
- `CarrierThreadHandle` 的 `start()` 在协程调度器删除后固定抛出 `UnsupportedOperationException`，实现见 [builtins_runtime_primitives.cc:249–257](../app/src/main/cpp/core/builtins_runtime_primitives.cc#L249-L257)。当前只剩测试和测试 probe 使用，属于旧调度模型残留，见 [CarrierThreadHandle.java:1–74](../runtime-lib/src/main/java/java/lang/CarrierThreadHandle.java#L1-L74) 和 [PrimitiveFacadeProbe.java:36–52](../app/src/main/cpp/tests/thread_wait-src/twtest/PrimitiveFacadeProbe.java#L36-L52)。
- 未使用 import/include 已明确存在：`MainActivity` 的 `android.graphics.Color`、`android.view.ViewGroup`，见 [MainActivity.java:6](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L6)、[第 15 行](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L15)；[framework_builtins.cc:43](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L43) 引入 `device_exam_api.h` 未使用；[framework_builtins.cc:45 和 62](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L45-L62) 重复 include `framework/input/ui_bridge_input.h`；[builtins_thread.cc:74](../app/src/main/cpp/core/builtins_thread.cc#L74) 引入 `framework/view_root_runtime.h` 未使用；[syscall_dispatch.cc:9](../app/src/main/cpp/nativevm/syscall_dispatch.cc#L9) 引入 `native_binding/native_manager.h` 未使用。
- [host_bridge.h](../app/src/main/cpp/core/host_bridge.h#L1-L34) 的 `HostBridgeOps`/`SetHostBridgeOps`/`HostBridge` 没有被任何源文件 include，函数也没有实现或调用；它应是早期宿主桥接口的遗留头文件。
- [guest_view_text.h](../app/src/main/cpp/core/guest_view_text.h#L1-L33) 也没有被任何源文件 include；它声明的 `GetGuestViewTextState` 与 `GuestViewDefaultTextSizePx` 在仓库内没有定义或调用，当前是孤立头文件。
- 这些无效 include 中有几项恰好参与了表面上的“模块环”（例如 `syscall_dispatch` 的 native binding include），因此先清理 include 可以降低一部分假依赖；但 `core` 与 JNI、framework、bridge、session 的真实功能依赖不能只靠删 include 解决。

#### 1.3.3 异常处理与资源管理

- 宿主 Java 中有大量 `catch (Throwable ignored)`，例如 [SurfaceHost.java:78–85](../app/src/main/java/com/dexvm/host/runtime/SurfaceHost.java#L78-L85)、[MainActivity.java:602–624](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L602-L624)。其中不少是有意的能力探测或可选平台桥兜底，但如果异常来自 JNI contract、状态切换或 Scene 事务，静默吞掉会造成宿主与 VM 状态不一致。建议区分“允许降级的能力探测”和“必须传播的边界错误”，统一记录一次可诊断的失败信息，而不是把所有 `Throwable` 都当作可忽略。
- `McpHttpServer` 使用无上限的 `newCachedThreadPool()`，见 [McpHttpServer.java:59](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L59)；MCP 服务还监听 `0.0.0.0`（[McpHttpServer.java:87–88](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L87-L88)），响应带 `Access-Control-Allow-Origin: *`（[第 609 行](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L609)），并且源码中未见认证检查。README 已警告不要暴露（[README.md:198–199](../README.md#L198-L199)），但这仍是独立的安全/产品决策，不能作为普通重构顺手修改。
- [runtime_contract.cpp:1142–1218](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L1142-L1218) 创建 4 个只在首次使用时启动、随后永久 detach 的宿主线程。以进程生命周期看可以接受，但缺少停止协议和 owner 说明；如果 native 库被卸载或测试需要有序收尾，这会成为资源泄漏点。

## 2. 目标架构设计

### 2.1 目标原则

1. 保持三个 Gradle 模块不变，不新增“大而全”的公共模块或配置单例。
2. 只对真实存在的双向依赖引入最小接口；不为每个目录制造接口、事件总线或 DI 框架。
3. 先做纯移动、纯删除和构建依赖修正，再改状态所有权和生命周期；不在一次提交中重写解释器、GC 和 UI 运行时。
4. 任何跨边界变化都保留现有消息格式、函数返回值和错误语义；无法证明等价的部分单独列为高风险。

### 2.2 目标依赖方向

采用“底层层不依赖上层”的规则，而不是仅以目录名区分：

| 层/类型 | 组件 | 目标约束 |
| --- | --- | --- |
| L0 基础 | `model/`、`render_contract/`、`dex/`、`memory/`、`runtime_lib/`、`hostbridge/`、`nativevm/`、`apk_resources/`、`classpath/` | 只依赖标准库和彼此之间的低层库；`nativevm` 不依赖 core、JNI、session 或 native_binding；`model` 不含实现依赖或 core 头文件；`classpath` 只依赖 DEX/model 并持有自己的 loader 状态机，路径映射由调用方注入 |
| L1 核心与协议 | `core/`、`bridge/`（纯 Scene wire） | `core` 只依赖 L0，不包含 `framework`、`bridge`、`vm_jni`、`runtime_session`、`diagnostics`、`host_jni` 的头文件；`bridge` 只能依赖 `model`/`render_contract`，不能依赖 VM 或 framework |
| L2 适配与语义 | `vm_jni/`、`native_binding/`、`framework/`（lifecycle、render、window、input、intrinsics） | 依赖 L0/L1；`framework` 不反向依赖 `runtime_session`、JNI contract 或 diagnostics |
| L3 会话编排 | `runtime_session/` | 持有 AppProcess、VMState 生命周期、启动流程、窗口和输入队列；依赖 core/framework/bridge |
| L4 集成与诊断 | `contract/host_jni/`、`diagnostics/` | JNI 做参数/结果转换与宿主集成接线，不持有生命周期状态机；诊断只观察，不被下层 include |

为避免“代码迁移后又形成新的环”，还需要以下具体约束：

- `core` 需要的 JNI 根扫描能力，由 `vm_jni` 在初始化时通过现有 `gc::AddExternalRootVisitorForHeap` 一类回调注册，而不是由 `gc.cc` 直接调用 `VisitJniStrongRootsForState`。
- `core` 需要的“进程请求退出”能力，通过 `VMState` 上预先注入的回调或会话事件完成；`framework_os.cc` 不再 include AppProcessManager。
- `framework` 生成纯 `ViewSnapshot`/`SceneFrame`；`bridge` 只处理纯模型的转换与 SCN1 编码。当前 `bridge/ui_bridge_protocol.cc` 中访问 VM、VObject、WindowManager 的部分移动到 `framework/`。
- 输入注入实现从 `framework/intrinsics/framework_view*` 移到 `framework/input`；桥层只负责传输宿主事件，不再拥有 Guest 点击语义。
- `diagnostics` 通过显式入口调用上层；`core` 不再残留对 `device_exam_api.h` 的 include。`device_exam` 可以保持独立诊断模块，但不得成为下层的依赖。
- `model/object_access.h` 实际包含对象模型实现，应移到 `core/`；`model/` 只保留纯数据定义。
- `classpath/` 通过前向声明和参数注入路径解析来移除对 `core` 的 include；`apk_resources/` 通过传入的显示密度/资源上下文与诊断回调，移除对 `core/guest_metrics.h`、`core/view_diag.h` 的直接依赖。在这两处解决前，它们不能算作稳定的 L0 层。
- `nativevm` 当前在 5 个源/头文件中 include `core/diag_log.h`，应把通用日志接口下沉到无 VM 依赖的公共头，否则它仍不能成为真正的 L0。

### 2.3 目标目录结构

以下是建议的目录归属，不要求一次性创建；重点是每个目录的实现都遵守上节依赖方向。目标仓库根为 `nestVM`，Java 包路径为 `com/nestvm/host`；当前工作区目录仍为 `android-vm`，当前源码链接也仍指向迁移前的 `com/dexvm/host`，迁移边界见 2.6.1。

Java 宿主展开到包和源码文件；C++ 侧展开到模块、关键文件及全部新增/迁入项。文件注释中的“原”指迁移前名称；同类实现的细节继续以第 1、2.4 节的证据为准。

**A. 顶层、Java 宿主与支持目录**

```text
nestVM/
├── settings.gradle.kts              # include(:app, :runtime-lib, :target-app)；rootProject.name 目标值见 2.6.1
├── build.gradle.kts
├── gradle.properties                # 构建属性与旧名迁移见 2.6.1
├── README.md
├── app/
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/com/nestvm/host/
│       │   ├── HostApplication.java
│       │   ├── NativeBridge.java
│       │   ├── catalog/
│       │   │   ├── ApkCatalog.java
│       │   │   ├── ApkCatalogController.java
│       │   │   ├── ApkEntry.java
│       │   │   └── AssetInstaller.java
│       │   ├── diagnostics/
│       │   │   ├── DiagnosticsRunner.java
│       │   │   └── HostDiagnosticsController.java
│       │   ├── mcp/
│       │   │   ├── McpAppService.java
│       │   │   ├── McpArgs.java
│       │   │   ├── McpHttpServer.java
│       │   │   ├── McpImportClient.java
│       │   │   ├── McpServerService.java
│       │   │   ├── McpToolCatalog.java
│       │   │   ├── McpVmGateway.java
│       │   │   └── SceneUiQuery.java
│       │   ├── platform/
│       │   │   ├── FontBridge.java
│       │   │   ├── HostClassResolver.java
│       │   │   ├── HostObjectBridge.java
│       │   │   ├── HostUiBridge.java
│       │   │   ├── NotificationBridge.java
│       │   │   ├── PopupMenuBridge.java
│       │   │   ├── SensorBridge.java
│       │   │   ├── SkiaPathBridge.java
│       │   │   ├── SqliteBridge.java
│       │   │   ├── TlsBridge.java
│       │   │   └── ToastBridge.java
│       │   ├── runtime/
│       │   │   ├── AppTask.java                # 原 AppTask.java
│       │   │   ├── AppTaskManager.java         # 新增
│       │   │   ├── BridgeBoot.java
│       │   │   ├── BridgeBufferReader.java
│       │   │   ├── BridgePump.java
│       │   │   ├── HostGmsBridge.java
│       │   │   ├── HostServiceSnapshot.java
│       │   │   ├── LocationInfoSnapshot.java
│       │   │   ├── NetworkInfoSnapshot.java
│       │   │   ├── SessionCoordinator.java     # 原 SessionCoordinator.java
│       │   │   ├── SessionGateway.java         # 原 SessionGateway.java
│       │   │   ├── SessionPump.java            # 原 SessionPump.java
│       │   │   └── SurfaceHost.java            # 原 SurfaceHost.java
│       │   ├── scene/
│       │   │   ├── ApkDrawableLoader.java
│       │   │   ├── EditorView.java             # 原 EditorView.java
│       │   │   ├── SceneMediaResolver.java
│       │   │   ├── SceneView.java              # 原 SceneView.java
│       │   │   ├── SurfaceHostView.java        # 原 SurfaceHostView.java
│       │   │   ├── WebViewDialogBridge.java
│       │   │   ├── accessibility/
│       │   │   │   └── AccessibilityAdapter.java
│       │   │   ├── adapter/
│       │   │   │   ├── ActionAdapter.java
│       │   │   │   ├── CollectionAdapter.java
│       │   │   │   ├── ContainerAdapter.java
│       │   │   │   ├── EditableAdapter.java
│       │   │   │   ├── HostViewBinder.java
│       │   │   │   ├── HostViewSupport.java
│       │   │   │   ├── HostWidgetAdapter.java
│       │   │   │   ├── HostWidgetAdapterRegistry.java
│       │   │   │   ├── ImageAdapter.java
│       │   │   │   ├── MediaAdapter.java
│       │   │   │   ├── NodeImageSupport.java
│       │   │   │   ├── RangeAdapter.java
│       │   │   │   ├── SceneAdapterEnvironment.java
│       │   │   │   ├── SurfaceAdapter.java
│       │   │   │   ├── TextAdapter.java
│       │   │   │   ├── ToggleAdapter.java
│       │   │   │   ├── ToolbarAdapter.java
│       │   │   │   ├── ViewBinding.java
│       │   │   │   └── WebContentAdapter.java
│       │   │   ├── codec/
│       │   │   │   ├── SceneCodec.java
│       │   │   │   ├── SceneReader.java
│       │   │   │   └── SceneWriter.java
│       │   │   ├── controller/
│       │   │   │   ├── EditorController.java
│       │   │   │   ├── InputRouter.java
│       │   │   │   ├── OverlayController.java
│       │   │   │   ├── PressFeedbackHost.java
│       │   │   │   ├── SceneRoutedEvent.java
│       │   │   │   ├── SurfaceController.java
│       │   │   │   └── ViewportController.java
│       │   │   ├── diagnostics/
│       │   │   │   └── SceneDiagnostics.java
│       │   │   ├── geometry/
│       │   │   │   ├── SceneClipResolver.java
│       │   │   │   ├── SceneGeometry.java
│       │   │   │   └── SceneHitTester.java
│       │   │   ├── model/
│       │   │   │   ├── SceneCommittedEvent.java
│       │   │   │   ├── SceneFrame.java
│       │   │   │   ├── SceneIndex.java
│       │   │   │   ├── SceneLayer.java
│       │   │   │   ├── SceneNode.java
│       │   │   │   ├── ScenePatch.java
│       │   │   │   ├── SceneResource.java
│       │   │   │   ├── SceneSemantics.java
│       │   │   │   ├── SceneStore.java
│       │   │   │   └── SceneTypedProperty.java
│       │   │   └── paint/
│       │   │       ├── SceneCanvasBand.java
│       │   │       ├── SceneCanvasRenderer.java
│       │   │       ├── SceneDrawCommandDrawable.java
│       │   │       ├── SceneDrawableDecoder.java
│       │   │       ├── SceneLayerDimView.java
│       │   │       └── ScenePainter.java
│       │   ├── settings/
│       │   │   └── VmSettings.java
│       │   └── ui/
│       │       ├── ActivitySessionGateway.java
│       │       ├── ApkGridAdapter.java
│       │       ├── DesktopBackdrop.java
│       │       ├── HostShell.java
│       │       ├── HostTheme.java
│       │       ├── HostViewportController.java  # 原 HostViewportController.java
│       │       ├── MainActivity.java
│       │       ├── PresentationController.java  # 原 PresentationController.java
│       │       ├── RecentsSwitcher.java
│       │       └── SettingsView.java
│       ├── res/                       # 宿主 UI、菜单与安全配置资源
│       ├── assets/                    # 宿主导入/测试资产
│       └── cpp/                       # C++ 目标见 B
├── runtime-lib/
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml
│       └── java/
│           ├── android/               # 目标应用可用的 Android API surface
│           └── java/                  # JDK/VM seam；nio/file: VmPath、VmFileSystem、VmPathSupport
├── target-app/
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/com/coke/target/      # 兼容性 fixture 类
│       ├── java/com/coke/vm/          # hardened native loader fixture
│       ├── cpp/                       # hardened C++/AArch64 fixture
│       ├── res/                       # fixture 资源
│       └── assets/
├── tests/
│   ├── minimal-second-app/            # 第二个目标应用的测试 fixture
│   └── scene-runtime-src/
│       └── SceneRuntimeSelfTest.java  # import 随 com/nestvm/host 包迁移更新
├── tools/
│   ├── host_env.sh, device_env.sh
│   ├── host_tests.sh, core_tests.sh, jni_tests.sh
│   ├── device_tests.ps1, scene_runtime_tests.{sh,ps1}, scene_multiapp_tests.ps1
│   ├── architecture_boundaries.sh, render_tests.sh
│   ├── demand_report/
│   └── ...
└── docs/
    ├── framework.md
    ├── platform-capabilities.md
    ├── ui-architecture.md
    ├── native-runtime.md              # 原 native-runtime.md
    ├── runtime-implementation.md      # 原 runtime-implementation.md
    ├── bdms-consistency-implementation.md
    ├── sqlite-host-bridge.md
    ├── zhihu-runtime-findings.md
    ├── startup-performance-optimization.md
    └── code-refactor-report.md
```

**B. C++ VM、宿主适配与 JNI**

```text
app/src/main/cpp/
├── CMakeLists.txt                    # 目标划分见 2.3.1；目标名迁移见 2.6.1
├── contract/host_jni/
│   ├── runtime_contract.cpp
│   ├── runtime_backend_jni.{h,cc}
│   ├── runtime_control_jni.{h,cc}
│   ├── host_event_bridge_jni.{h,cc}
│   └── ui_bridge_jni.cc
├── runtime_session/
│   ├── app_process_manager.{h,cc}
│   ├── session_controller.{h,cc}      # 新增：从 runtime_contract 下沉的启动/停止编排
│   ├── session.{h,cc}                 # 原 guest_session.*
│   ├── session_state.{h,cc}           # 状态保留；纯输入事件移入 model/input_types.h
│   ├── presentation_state.{h,cc}
│   ├── window_runtime.{h,cc}          # 窗口尺寸/访问器；纯窗口类型移入 model/app_window.h
│   └── runtime_context.h
├── framework/
│   ├── framework_canvas.cc
│   ├── lifecycle_driver.{h,cc}
│   ├── render.{h,cc}
│   ├── ui_dispatcher.{h,cc}
│   ├── view_root_runtime.h
│   ├── view_snapshot.h                # 新增：VM 状态到纯快照/SceneFrame 的入口
│   ├── input/                         # 原 framework/input/ui_bridge_input.h 与 framework/intrinsics/framework_view* 的实现
│   └── intrinsics/                    # 原 framework/intrinsics/framework_*.cc、framework_api、builtins_view_seams 等
├── bridge/
│   ├── bridge.{h,cc}
│   ├── scene_protocol.{h,cc}
│   ├── ui_bridge_protocol.{h,cc}      # 纯 ViewSnapshot/ViewPatch 与 wire；VM builder 已移出
│   └── draw_image_registry.h
├── core/
│   ├── vm_types.h
│   ├── interpreter.{h,cc}
│   ├── interpreter_diagnostics.{h,cc}
│   ├── class_linker.{h,cc}
│   ├── gc.{h,cc}
│   ├── object_model.cc
│   ├── object_access.h                # 原 model/object_access.h
│   ├── exception.{h,cc}
│   ├── execution_context.{h,cc}
│   ├── builtins.cc
│   ├── builtins_*.cc                  # VM 基础 builtins；Android 语义实现迁入 framework/intrinsics
│   ├── builtins_api/
│   ├── scope_state.h
│   ├── thread_runtime.h
│   ├── runtime_metrics.h              # 原 guest_metrics.h
│   ├── thread_tls.h                   # 原 guest_thread_tls.h
│   └── ...                            # 其余 VM/对象/线程实现保留
├── vm_jni/
│   ├── jni_env.{h,cc}
│   ├── handle_table.{h,cc}
│   ├── reflection.{h,cc}
│   └── native_shield.S
├── native_binding/
│   ├── native_manager.{h,cc}
│   ├── native_jni_runtime.{h,cc}      # 原 guest_native_jni_runtime.*
│   └── native_search.{h,cc}           # 原 guest_native_search.*
├── nativevm/
│   ├── a64_cpu*.{h,cc}, a64_crypto.{h,cc}
│   ├── elf_image.{h,cc}, library_paths.h, module_loader.cc
│   ├── native_runtime.{h,cc}, process_fs.cc, fork_mutex_reset.h
│   ├── syscall_*.{h,cc}
│   ├── external_call.h, external_call_*.{h,cc}
│   ├── thread_*.{h,cc}
│   ├── vm_thread.{h,cc}, vm_signal.{h,cc}, vm_futex.{h,cc}
│   ├── vm_math.{h,cc}, vm_string.{h,cc}, vm_format.{h,cc}
│   ├── vm_address_space.{h,cc}, vm_heap_allocator.{h,cc}
│   └── native_types.h
├── hostbridge/
│   ├── host_bridge_codec.h
│   ├── notification_bridge.{h,cc}
│   ├── toast_bridge.{h,cc}
│   ├── popup_bridge.{h,cc}
│   ├── sensor_bridge.{h,cc}
│   ├── ui_host_bridge.{h,cc}
│   ├── host_values.h
│   └── host_vm.{h,cc}                 # 新增：SetHostJavaVM/HostJavaVM
├── apk_resources/
│   └── session.{h,cc}
├── classpath/
│   └── loader_registry.{h,cc}
├── dex/
│   ├── dex_file.{h,cc}, dex_verify.{h,cc}
│   └── leb128.{h,cc}, mutf8.{h,cc}, opcodes.{h,cc}
├── memory/
│   └── heap.{h,cc}                    # 空 handle_table.cc 删除
├── runtime_lib/
│   ├── atomic.h, condition_variable.h, fence.h
│   ├── mutex.h, primitives.h, shared_mutex.h
│   └── timer_queue.{h,cc}             # carrier_thread.h 随旧 carrier 路径删除
├── model/
│   ├── app_window.h                   # 原 guest_window.h 的纯窗口值类型
│   ├── input_types.h                  # 原 session_state.h 的纯输入事件
│   └── resource_types.h
├── render_contract/
│   ├── draw_model.h
│   ├── render_output.h
│   └── scene_graph.h
├── diagnostics/
│   ├── progress_log.{h,cc}
│   ├── fork_child_log.cc
│   └── device_exam/
└── tests/
    ├── core/                          # VM/JNI 与 intrinsic smoke tests
    ├── nativevm/                      # ELF、AArch64、syscall、线程 smoke tests
    └── ...                            # 各特性 fixture 源码；目标文件名按 2.6.2 去 guest
```

上述两棵树是迁移后的目标结构，`reference/`、`runtime-libs/`、各模块 `build/`、`.cxx/` 和 `tests/out/` 仍为参考或生成物，不进入目标源码树。Java 宿主包按文件展开；C++ 中 `nativevm` 的同类 AArch64/线程/syscall 文件、`core` 的普通 builtins 文件和各 `tests` fixture 只列入口或分组。旧 `ui-bridge-src` 在第 3 节删除，因此目标树不保留。

### 2.3.1 CMake 目标边界补充

- `dexvm_hostbridge` 应真正由 `hostbridge/` 目录承载。当前它从 `core/` 编译 toast、notification、popup、sensor 和 UI bridge 实现；这些源文件及其 codec 应迁入 `hostbridge/`，否则目标层表和源码目录仍不一致。
- `dexvm_jni` 当前同时包含 `vm_jni/` 和 `native_binding/` 两类源码。两者同属 L2，不需要为了图上的分层立即拆成两个 CMake 目标；只有出现独立复用或不同依赖方向时再拆。
- `dexvm_model`、`dexvm_render_contract` 继续作为接口目标，不承载实现；`dexvm_dex`、`dexvm_memory`、`dexvm_runtime_primitives` 是明确的底层静态库。
- `dexvm_nativevm`、`dexvm_runtime`、`dexvm_apk_resources` 应按直接使用声明 zlib；`dexvm_apk_resources` 还应声明 `dexvm_hostbridge`（source 已包含 `<zlib.h>` 与 `host_values.h`），不能依赖最终共享库恰好链接 `z` 来掩盖。`dexvm_classpath` 继续显式依赖它需要的 model/apk 目标。
- `dexvm_diagnostics` 只能作为上层消费者；如果它仍被 `dexvm_runtime` 反向依赖，应删除反向 include，而不是把诊断代码继续下移。
- `dexvm` 是唯一的 SHARED 目标，只承载 `contract/host_jni/` 及静态库组装；功能实现不得再直接加入共享库源文件。其项目/目标名的品牌迁移按 2.6.1 单列。

`app/src/main/cpp/vm/` 目前只有 `runtime_state.h`、`virtual_invoke.h` 等零散文件，建议合并：纯数据移入 `model/` 或 `runtime_session/`，执行相关代码移入 `core/`，不再保留一个含义模糊的 `vm/` 目录。`binder/` 当前只有空实现，不应继续作为生产目标存在。

### 2.4 主要迁移映射

| 当前实现 | 目标归属 | 迁移方式 |
| --- | --- | --- |
| `framework/intrinsics/framework_*.cc`、`framework/intrinsics/framework_api/*`、`framework/intrinsics/framework_*_internal.h`、`framework/intrinsics/builtins_view_seams.cc` 等 Android 语义实现 | `framework/intrinsics/` | 先纯移动文件并更新 include，再处理函数内的下层依赖；不修改函数体的行为 |
| [model/object_access.h](../app/src/main/cpp/model/object_access.h) | `core/` | 字段访问函数依赖 `VClass`/`VField`，不是纯数据；移入核心后 `model/` 才能成为真正的叶层 |
| `classpath/` 对 `core` 的 include；`apk_resources/` 对 `core` 的密度/诊断依赖 | `classpath/`、`apk_resources/` 自身 | 路径转换改为显式注入；资源密度由调用方传入，诊断改为外部回调；行为值保持不变 |
| `nativevm` 对 `core/diag_log.h` 的 include | L0 公共日志头 | 将 `VerboseDiagnosticsEnabled`/日志宏下沉；`nativevm` 不引用 VM 诊断实现 |
| [notification_bridge.cc](../app/src/main/cpp/core/notification_bridge.cc)、[toast_bridge.cc](../app/src/main/cpp/core/toast_bridge.cc)、[popup_bridge.cc](../app/src/main/cpp/core/popup_bridge.cc)、[sensor_bridge.cc](../app/src/main/cpp/core/sensor_bridge.cc)、[ui_host_bridge.cc](../app/src/main/cpp/core/ui_host_bridge.cc)、[host_bridge_codec.h](../app/src/main/cpp/core/host_bridge_codec.h) 及同名头文件 | `hostbridge/` | 这些是实现 [`dexvm_hostbridge`](../app/src/main/cpp/CMakeLists.txt#L77-L83) 目标的文件；随目标一起迁入 L0 目录并更新 include/CMake |
| [host_java.h](../app/src/main/cpp/core/host_java.h) 及 [framework_font.cc:116–117](../app/src/main/cpp/framework/intrinsics/framework_font.cc#L116-L117) 中的 `SetHostJavaVM`/`HostJavaVM` | `hostbridge/host_vm.*` | 宿主 JavaVM 句柄属于宿主集成基础设施，不应寄居在字体实现文件；移动后 core 删除未使用的 include |
| `guest_jni/` 目录 | `vm_jni/` | 仅命名迁移；更新 include、CMake 源文件列表和防回退检查，不改变 JNI 行为 |
| [runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3366-L3833) 的生命周期/启动主体 | `runtime_session/session_controller.*` | 先把现有函数体原样下沉，再把 JNI 参数/结果转换、轻量查找和宿主接线留在 contract |
| [ui_bridge_protocol.cc](../app/src/main/cpp/bridge/ui_bridge_protocol.cc) 中 `VMState`、`VObject`、`WindowManagerRuntime` 访问 | `framework/view_snapshot.h` | 输出纯 `ViewSnapshot`/`SceneFrame`；`bridge` 只负责 wire 编解码 |
| [framework/input/ui_bridge_input.h](../app/src/main/cpp/framework/input/ui_bridge_input.h) 中注入接口及其在 `framework/intrinsics/framework_view*` 的实现 | `framework/input` | 先把接口和实现放到同一层，后续由 runtime_session/JNI 调用 |
| `runtime_session/guest_window.h`、`session_state.h` 中的纯值类型 | `model/app_window.h`、`model/input_types.h` | 先移动窗口和输入事件值类型；窗口尺寸状态与访问器留在 `runtime_session/window_runtime.*`，框架/桥不再依赖 session |
| [MainActivity.java](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L105-L106) 的任务表、状态、启动/停止/恢复逻辑 | `runtime/AppTaskManager.java` | 初期仍由 MainActivity 持有，确保 Activity 销毁时的现有行为不变 |
| `VMState::guest` 的跨域字段 | 按 View/Service/Window/GL/ProcessIdentity 分组的子状态 | 最后进行；每组提供明确 owner 和 GC 根注册，不做一次性重构 |
| 空 `memory/handle_table.cc`、`binder/binder_domain.cc`、`framework/framework.cc` | 删除 | 连同 CMake 目标和链接项一起移除 |

### 2.5 构建与一致性验证

- 每个 CMake 静态库应声明自己的直接依赖；最终 `dexvm` 目标可以继续链接它们，但不能成为唯一记录依赖关系的位置。
- 修正 `architecture_boundaries.sh` 后，应在代码审查/CI 中执行；同时补充 `core` 禁止 `framework`/`bridge`/`vm_jni`/`runtime_session`、`bridge` 禁止 VM include 等规则，删除对不存在 `coroutine` 目录的检查。
- 协议版本和跨语言常量不引入通用代码生成器：继续保存在各自协议文件中，由现有运行期版本握手和 `scene_*` 自测做一致性保护，但需要更新所有 v11 文档/标签。
- 每个迁移批次都必须能独立回退；特别是 GC、会话切换、Scene codec 和 JNI 的变化，不能与其他大搬迁混在同一个无法二分定位的提交中。

### 2.6 项目更名与文件名去 guest 方案

项目对外名称统一为 `nestVM`。更名不是功能变更，但不等于可以安全地批量替换旧标识：应用安装身份、JNI 符号和持久化数据位置属于兼容性契约，必须与品牌文案分开处理。

#### 2.6.1 项目名称与标识迁移边界

| 范围 | 当前 | 目标 | 处理原则 |
| --- | --- | --- | --- |
| 项目/产品文案 | [README.md:1](../README.md#L1) 的 `DexVM`、[AndroidManifest.xml:27](../app/src/main/AndroidManifest.xml#L27) 的 `DexVM Host` | `nestVM`、`nestVM Host`（正式显示名由产品最终确认） | 文档、标题、应用显示名、MCP 展示信息随品牌更新；属于可见文本变更 |
| Gradle 根项目名 | [settings.gradle.kts:18](../settings.gradle.kts#L18) 的 `android-vm` | `nestVM` | 只影响 Gradle/IDE 的根项目标识，不改变模块坐标；仓库目录名不强制同时修改 |
| C++ 项目、CMake 目标与 namespace | [CMakeLists.txt:4](../app/src/main/cpp/CMakeLists.txt#L4) 的 `project(dexvm)`、[全部 `dexvm_*` 目标](../app/src/main/cpp/CMakeLists.txt)、[CMakeLists.txt:255](../app/src/main/cpp/CMakeLists.txt#L255) 的共享库 `dexvm`、以及源码中的 `namespace dexvm` | `nestvm`、`nestvm_*` 目标、共享库 `nestvm`、`namespace nestvm` | 与文件名迁移分开做一次可编译的机械改名；全部 CMake target 引用、测试命令和 JNI 装载路径同步更新，功能和 ABI 不变 |
| 构建开关与测试环境变量 | [app/build.gradle.kts:22–29](../app/build.gradle.kts#L22-L29) 的 `dexvm*` 属性、`DEXVM_*` CMake 宏、`DEXVM_CXX` 等工具环境变量 | `nestvm*`、`NESTVM_*` | 属于内部构建标识，可独立机械迁移；须同步所有脚本和测试命令，不能与包名迁移混做 |
| 运行时版本、线程名与 guest 可见标识 | [runtime_control_jni.cc:55](../app/src/main/cpp/contract/host_jni/runtime_control_jni.cc#L55) 的 `dexvm-m1`、[McpHttpServer.java:471](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L471) 的 `ro.serialno=dexvm-local`、[McpHttpServer.java:91](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L91) 等 `dexvm-*` 线程名，以及 [syscall_vfs.cc:737–741](../app/src/main/cpp/nativevm/syscall_vfs.cc#L737-L741) 的 `dexvm-memfd` | `nestvm-*`（版本串随版本策略单独确认） | 线程名和 memfd 名是诊断身份；版本串和 `ro.serialno` 对宿主/目标应用可见，属于行为面，不能与文件名或文案更新混在一次提交中；`dexvm_settings` 等持久化键按上表保持 |
| Java 源码包、namespace 与 JNI 类名 | [app/build.gradle.kts:6–10](../app/build.gradle.kts#L6-L10) 的 `com.dexvm.host`、[NativeBridge.java:1](../app/src/main/java/com/dexvm/host/NativeBridge.java#L1) 的 package、[runtime_contract.cpp:116](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L116) 的类查找名、[ui_bridge_jni.cc:2–3](../app/src/main/cpp/contract/host_jni/ui_bridge_jni.cc#L2-L3) 说明的静态 JNI 符号前缀，以及 [SceneRuntimeSelfTest.java:1–12](../tests/scene-runtime-src/SceneRuntimeSelfTest.java#L1-L12) 等测试源码中的 `import com.dexvm.host.scene.*` | Java 包路径与 namespace 为 `com.nestvm.host`，JNI 类查找名和 `Java_com_nestvm_host_*` 符号随之更新 | package 声明、import、目录、`FindClass` 和静态 JNI 导出必须一起迁移并编译验证；Java 包改名本身不改安装身份，`applicationId` 是否改名仍需单独决定 |
| 外部操作协议 | MCP 端口 [McpHttpServer.java:46](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L46)、路径 `/mcp`、偏好键和 intent extra | 保持现值 | 改名不得改变设备自动化、导入流程或已保存设置的兼容性 |

该表明确了一个边界：**项目品牌改成 `nestVM`，不等于所有 `dexvm` 技术标识都必须立即消失**；但目标 Java 包路径已定为 `com/nestvm/host`。该包迁移会影响 JNI 类查找和静态导出符号，必须与 C++ 侧成组验证；`applicationId` 和共享库文件名属于安装身份或外部装载契约，若变更应另立兼容方案，不能与纯重构混在一起。

#### 2.6.2 文件名必须移除 `guest`

从下一次文件重命名开始，纳入版本控制的源码、测试、文档和工具文件名/目录名不得再包含 `guest`（大小写不敏感）。现有 `guest` 文件必须在独立的、可机械验证的提交中移除；替换词的优先顺序是“删除冗余修饰词，其次使用 `vm`/`app`/`runtime`/`scene` 等领域词”，不统一硬塞 `nest` 前缀。

| 当前路径/名称 | 目标命名 | 说明 |
| --- | --- | --- |
| `app/src/main/cpp/guest_jni/` | `app/src/main/cpp/vm_jni/` | 与 `contract/host_jni/` 区分，表示 VM 内部的 JNI 环境 |
| `nativevm/guest_thread.*`、`guest_address_space.*`、`guest_signal.*` 等 | `nativevm/vm_thread.*`、`vm_address_space.*`、`vm_signal.*` 等 | 同目录的 `guest_math`、`guest_format`、`guest_futex`、`guest_string`、`guest_heap_allocator` 同样处理；`guest_native_types.h` 改为 `native_types.h` |
| `native_binding/guest_native_jni_runtime.*`、`guest_native_search.*` | `native_binding/native_jni_runtime.*`、`native_search.*` | 去掉重复上下文词，保留 native 语义 |
| `runtime_session/guest_session.*` | `runtime_session/session.*` | 会话运行流程；与窗口/输入纯数据类型迁移分开提交 |
| `runtime_session/guest_window.*` | `model/app_window.h` + `runtime_session/window_runtime.{h,cc}` | 纯窗口类型上移到 model；窗口尺寸和访问器留在会话层 |
| `core/guest_metrics.h`、`core/guest_thread_tls.h` | `core/runtime_metrics.h`、`core/thread_tls.h` | 避免与公共类型重名；类型名随文件同步整理。`guest_view_text.h` 无引用，按第 3 节删除 |
| `AppTask.java`、`SurfaceHost.java`、`SceneView.java`、`EditorView.java` 等宿主类 | `AppTask.java`、`SurfaceHost.java`、`SceneView.java`、`EditorView.java` 等 | Java 公共类名必须与文件名一致，因此类和构造/引用同步修改 |
| `HostViewportController.java` | `HostViewportController.java` | 避免与 `scene/controller/ViewportController` 混淆 |
| `GuestSession*`、`PresentationController`、`SurfaceHostView` | `Session*`、`PresentationController`、`SurfaceHostView` | 去掉角色限定词；检查是否有同名类后按领域词校正 |
| `runtime-lib/.../VmPath.java`、`VmFileSystem.java`、`VmPathSupport.java` | `VmPath.java`、`VmFileSystem.java`、`VmPathSupport.java`（避免与 `java.nio.file.Path` 冲突） | package-private 类；若涉及 intrinsic/JNI 绑定，同步改名并验证 |
| `docs/native-runtime.md`、`docs/runtime-implementation.md` | `docs/native-runtime.md`、`docs/runtime-implementation.md` | 更新所有 README、docs 和跨文档链接 |
| `tools/abi_layout_probe.cc` 及 `tests/nativevm/guest_*` | 去掉 `guest_`，使用 `abi_layout_probe.cc`、`vm_*` 或 `native_*` | 保持测试行为、参数和 fixture 路径同步更新 |

执行规则：

1. 先做文件/目录重命名，再以编译错误驱动更新 include、CMake 源文件列表、测试入口和文档链接；不在同一次提交中改变函数逻辑。
2. Java 文件名变化必须连带公共类名变化；C++ 文件的主类和 namespace 建议同批整理，避免出现“文件名已改、类型名仍叫 Guest*”的混合状态。C++ ABI、JNI 符号和 Java 包名不随文件重命名做无审查的字符串替换。
3. 不把正文中作为技术概念出现的 `guest` 一并盲目替换；本次硬约束是**文件/目录路径**。如项目随后决定统一术语，应另立文档和 API 迁移项，而不是夹在目录移动里。
4. 添加防回退检查，确保源码树中不再新增 `guest` 路径（排除构建产物和未纳入构建的参考资料）：

```bash
git ls-files | grep -i guest
```

该命令迁移完成后应无输出。当前报告中的 `guest` 文件链接是迁移前现状定位，不在重命名提交中改写为不存在的新路径。

## 3. 删除内容清单

下表仅列出有明确静态证据的内容。“确定无用”指仓库内没有可达的构建/调用路径；由于本次未运行构建或测试，删除前仍应按第 6 节验证。

| 文件路径 | 删除内容 | 删除理由 | 置信度 | 风险 |
| --- | --- | --- | --- | --- |
| [binder_domain.cc:1–2](../app/src/main/cpp/binder/binder_domain.cc#L1-L2)<br>[memory/handle_table.cc:1–2](../app/src/main/cpp/memory/handle_table.cc#L1-L2)<br>[framework.cc:1–2](../app/src/main/cpp/framework/framework.cc#L1-L2)<br>[CMakeLists.txt:69](../app/src/main/cpp/CMakeLists.txt#L69)、[217–222](../app/src/main/cpp/CMakeLists.txt#L217-L222)、[275](../app/src/main/cpp/CMakeLists.txt#L275)、[310](../app/src/main/cpp/CMakeLists.txt#L310) | 三个只有空命名空间的源文件；`dexvm_binder` 目标及最终链接项；`dexvm_memory`、`dexvm_framework` 中的空源文件 | 文件无定义、无符号、无调用；`dexvm_binder` 是纯空静态库；真正的 JNI handle 表在 `guest_jni/` | 确定无用 | 低 |
| [host_bridge.h:1–34](../app/src/main/cpp/core/host_bridge.h#L1-L34)<br>[guest_view_text.h:1–33](../app/src/main/cpp/core/guest_view_text.h#L1-L33) | 整个 `host_bridge.h`：`HostBridgeOps`、`SetHostBridgeOps`、`HostBridge`；整个 `guest_view_text.h`：`GuestViewTextSnapshot`、`GetGuestViewTextState`、`GuestViewDefaultTextSizePx` | 仓库内没有任何 include，且所声明函数没有定义或调用；`host_bridge` 已被 mailbox 接缝取代，`guest_view_text` 未接入任何实现 | 确定无用 | 低 |
| [ui_bridge_smoke.cc](../app/src/main/cpp/tests/core/ui_bridge_smoke.cc)<br>[render_smoke.cc](../app/src/main/cpp/tests/core/render_smoke.cc)<br>[make_ui_bridge_fixture.sh](../tools/make_ui_bridge_fixture.sh)<br>[UiBridgeClickProbe.java](../tests/ui-bridge-src/UiBridgeClickProbe.java)<br>[ui_bridge_tests.sh](../tools/ui_bridge_tests.sh) | 旧 UI bridge/render 测试及资源探针；同时删除只服务它的 fixture 生成流程（生成的 `.dex` 由 `tests/out/` 忽略），并更新 README 中的退役入口说明 | 仓库内无 CMake target、无测试入口；`render_tests.sh` 已改转当前 Scene 自测；`ui_bridge_tests.sh` 自身声明已退役并只打印提示 | 确定无用（仅构建/测试资产） | 低 |
| [device_tests.ps1:24](../tools/device_tests.ps1#L24)、[88–92](../tools/device_tests.ps1#L88-L92) | 默认 suite 和 suite 表中的 `coroutine_smoke` | `tests/core/coroutine_smoke.cc` 不存在；当前线程模型由 `thread_wait_smoke` 等覆盖 | 确定无用 | 低 |
| [bridge.h:66–76](../app/src/main/cpp/bridge/bridge.h#L66-L76)、[bridge.cc:26–39](../app/src/main/cpp/bridge/bridge.cc#L26-L39) | `UIBridge::first_full_tree()` 及其成员；`LastPresentedViewTree()`；`ClearLastPresentedViewTree()` | 仓库内没有读取/调用；`last_view_tree_` 与全局副本仍由 `CopyLastPresentedViewTree()` 使用，二者不同，删除上述接口不影响导出 | 确定无用 | 低 |
| [runtime_contract.cpp:120–121](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L120-L121)、[179–182](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L179-L182)、[3562–3569](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3562-L3569)、[4340–4351](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4340-L4351) | `g_host_view_class_map`、`HostViewClassMapSnapshot()`、`NativeSetHostViewClassMap()`；以及仅用于统计调试输出的 host view class map 分支 | 该全局只在调试计数时被读取；`NativeSetHostViewClassMap()` 不在 `kMethods` 注册表中，也无 Java 声明/调用，值永远是空的 | 确定无用 | 低 |
| [runtime_contract.cpp:3882–3895](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3882-L3895)、[4010–4017](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4010-L4017) | `g_app_process_host_context` 及 NewGlobalRef/DeleteGlobalRef 管理 | 全局变量只被写入和删除，从未读取；保留它只延长宿主 Context 生命周期。若确实需要生命周期锚点，应改为显式 `AppProcess` 成员 | 高度疑似无用 | 低（需确认无宿主生命周期依赖） |
| [NativeBridge.java:14–19](../app/src/main/java/com/dexvm/host/NativeBridge.java#L14-L19)、[112](../app/src/main/java/com/dexvm/host/NativeBridge.java#L112)；[runtime_contract.cpp:3837–3877](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3837-L3877)、[4229](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4229)、[4316](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L4316) | 无调用者的单会话入口 `nativeRunApkSession`；host class source / bridge demand 接口；以及在禁用借用后被注释开关隔离的 `HostBridgeResolveClass`、`HostEnsureBridgeMethod` 及相关 metadata 路径 | 仓库内没有 Java/tool 调用；宿主类借用的注册已被注释（[3450–3451](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L3450-L3451)），当前不会进入这些分支 | 需进一步验证（外部自动化/未来恢复借用仍可能依赖） | 中~高 |
| [CarrierThreadHandle.java](../runtime-lib/src/main/java/java/lang/CarrierThreadHandle.java)、[carrier_thread.h](../app/src/main/cpp/runtime_lib/carrier_thread.h)、[builtins_runtime_primitives.cc:236–323](../app/src/main/cpp/core/builtins_runtime_primitives.cc#L236-L323) 及相关测试/绑定 | 旧调度器的 carrier handle Java facade、C++ thread handle、JNI 绑定和探针 | 协程调度器已删除；`start()` 固定抛 `UnsupportedOperationException`，仅测试使用。`VmTimerQueue` 仍是可工作的内部 timer 原语，不应与它一并删除 | 高度疑似无用 | 中（若曾作为 guest 内部 API，删除会改变可反射到的类） |
| [MainActivity.java:6](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L6)、[15](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L15)、[713–715](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L713-L715)；[framework_builtins.cc:43–45](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L43-L45)、[62](../app/src/main/cpp/framework/intrinsics/framework_builtins.cc#L62)；[builtins_thread.cc:74](../app/src/main/cpp/core/builtins_thread.cc#L74)；[syscall_dispatch.cc:9](../app/src/main/cpp/nativevm/syscall_dispatch.cc#L9) | 未使用 Java import；`device_exam_api.h` include；重复 `ui_bridge_input.h` include；未使用 `view_root_runtime.h`、`native_manager.h` include；重复 `setProcessId` 调用 | 由符号检索和直接读取确认；删除不改变编译行为（重复调用只保留一次） | 确定无用 | 低 |
| [README.md:31](../README.md#L31)、[61](../README.md#L61)、[86](../README.md#L86)、[219](../README.md#L219)、[258](../README.md#L258)；[docs/framework.md:123](../docs/framework.md#L123)、[367–398](../docs/framework.md#L367-L398)；[docs/runtime-implementation.md:1–5](../docs/runtime-implementation.md#L1-L5) | 已删除的 GuestTask/Coroutine/Carrier/Scheduler 描述、失效链接、矛盾的文档状态；同时更新 protocol 的 v11 标记/测试标签 | 对应目录、CMake target、测试脚本和头文件已不存在；当前源码为 OS 线程模型，协议常量为 12 | 确定无效 | 低（文档，同步更新引用即可） |
| [builtin_lib_audit.py:6–26](../tools/builtin_lib_audit.py#L6-L26)；[sync_art.sh:4–14](../tools/sync_art.sh#L4-L14)；[architecture_boundaries.sh:26–29](../tools/architecture_boundaries.sh#L26-L29) | 指向旧 `runtime-libs/src/main/java` 的审计工具默认路径；写入当前仓库不存在的 `third_party/art` 的同步路径；对不存在 `coroutine` 目录的边界检查 | 工具当前无法按默认方式工作或已与仓库布局不一致；`builtin_lib_audit.py` 的失效也已在文档中注明。应更新或删除，避免保留“看似可用”的脚本 | 需进一步验证（可能仍被个人脚本使用） | 低（仅工具链） |

说明：**不建议按“没有 grep 到引用”直接删除 `runtime-lib` 的 JDK/Android 源码类**。这些类可能通过类加载器、反射、序列化、ServiceLoader 或目标 APK 动态访问；需要基于运行时覆盖矩阵和实际加载日志再做决定。`target-app` 的依赖和源码也不属于可凭宿主引用清理的事务性代码。`reference/`、`runtime-libs/build` 等生成/参考目录不列入删除表。

## 4. 配置统一方案

### 4.1 配置分类与归属

不建议新建一个“全局 Config”来收纳所有数字。应按“谁拥有、谁可以修改、跨多少边界”分类：

| 类别 | 权威位置 | 当前问题 | 迁移方案 |
| --- | --- | --- | --- |
| 环境/工具链 | `local.properties`（SDK）、环境变量、AGP Variant API；测试脚本统一 source [host_env.sh](../tools/host_env.sh) | Gradle 源码内有机器绝对路径；部分脚本再次硬编码 JDK | 删除源码中的 `/Users/cao` 回退；所有脚本使用同一环境解析；默认 API level 明确写为配置，避免“最新 platform”隐式漂移 |
| 构建/运行开关 | 根 [gradle.properties](../gradle.properties) 记录默认值，模块构建脚本读取；CMake 定义对应 `option` | 三个 `dexvm*` 属性只存在于命令行用法；部分诊断宏散落在 `.cc` | 为现有三个外部开关写默认值 `false`，保留 `-P` 优先级；仅本地调试用宏保留在所属源文件，不要全部提升为全局配置 |
| 宿主系统参数 | 各自服务拥有的常量/小配置类；MCP 的 port/path 由 MCP 自己拥有，轮询归 `SessionPump`（迁移后 `SessionPump`），窗口归表面层 | 端口默认值复制到 13 个 PowerShell 脚本；轮询常量未命名；Java/C++ 窗口默认值不一致 | 保留“服务拥有自己的常量”；测试脚本通过共享 PowerShell 片段引用端口；窗口默认值在确认产品意图后只保留一个权威来源 |
| 协议常量 | Scene C++ 协议头、Java Scene 模型/编解码器 | 版本号、上限和属性号跨语言重复；v11 文档滞后 | 不放进通用配置中心；继续由协议文件拥有，依靠运行期握手 + 场景回归测试保持一致；更新 v11→12 的文档和测试名称 |
| VM 运行参数 | `runtime_session` 的启动配置、`Heap` 默认值、线程栈策略 | 堆容量、栈大小、largeHeap 覆盖值分布在不同层 | 只对需要由会话启动决定的参数引入一个不可变的 `VmRuntimeConfig`；局部常量不集中。值保持原默认，迁移时逐项建立对应测试 |
| 用户设置 | 继续由 [VmSettings](../app/src/main/java/com/dexvm/host/settings/VmSettings.java) 和 `SharedPreferences` 管理 | 无主要问题 | 不并入编译配置；不改变键名、默认值和 apply 语义 |
| 局部常量 | 使用点附近的 `static final`/`constexpr` | `SessionPump` 的 16ms/400ms 等直接字面量 | 只补命名和注释，不搬到全局文件 |

### 4.2 具体迁移

1. **构建 SDK 路径改由 AGP 提供。** [runtime-lib/build.gradle.kts:56–59](../runtime-lib/build.gradle.kts#L56-L59) 当前在进程环境变量未设置时使用开发机绝对路径。应改用 `androidComponents.sdkComponents.sdkDirectory` 等 Gradle 提供的 Provider；缺少 SDK 时由构建系统直接报错，而不是悄悄依赖某个开发者目录。
2. **为现有构建开关补默认值并去除重复表达式。** [app/build.gradle.kts:21–29](../app/build.gradle.kts#L21-L29) 重复三次相同的属性读取。可统一成一个局部函数；并在 `gradle.properties` 中声明三个默认值，维持“命令行覆盖 > 属性文件 > false”的优先级。
3. **统一测试工具链与 API level。** `host_env.sh` 已集中解析编译器、JDK、d8、aapt2、android.jar 和 NDK include；应让仍绕过它的脚本改用该文件。`android.jar` 默认使用“最新安装 platform”与 `runtime-lib` 固定 API 35 的差异必须消除：至少为 guest boot 测试固定同一 API，target-app 的 API 37 作为独立目标显式声明。
4. **为跨语言窗口约定建立一致性保护。** 先确认 `720x1280`（C++ 默认）和 `720x1600`（Java fallback）哪个是预期行为，再决定统一值。不要为了“看起来整齐”直接改其中一边；当前 Java 启动链路通常会覆盖尺寸，但无窗口入口仍可能受影响。先补一个覆盖“未设置窗口尺寸”的测试，再改常量。
5. **MCP 端口默认值收敛到测试层自己的公共变量。** 生产端已有 [McpHttpServer.PORT](../app/src/main/java/com/dexvm/host/mcp/McpHttpServer.java#L46-L47)，脚本中的 13 份 `18765` 不应继续各自复制。不要把它放进一个所有语言共用的配置文件；测试工具只需共享自己的 MCP 默认参数。
6. **协议版本不做代码生成。** 保持 C++/Java 两端各自协议常量，依赖现有握手拒绝不匹配版本，并同步修正所有 v11 文档/测试名称。当前版本号只有两个消费端，新增生成机制会增加构建复杂度，不符合 KISS。

### 4.3 示例：SDK 路径与开关读取

```kotlin
// runtime-lib/build.gradle.kts
val androidSdkDir = androidComponents.sdkComponents.sdkDirectory
val androidJar = androidSdkDir.map { it.file("platforms/android-35/android.jar") }
```

```kotlin
// 任务内继续通过 Provider 读取，不在配置阶段取机器相关文件
inputs.file(androidJar)
// doLast 中：
ZipFile(androidJar.get().asFile).use { input ->
    // 原有 android/ 条目过滤和打包逻辑不变
}
```

```kotlin
// app/build.gradle.kts
fun dexvmFlag(name: String): Boolean =
    providers.gradleProperty(name).orNull?.toBoolean() == true

android {
    // ...
    externalNativeBuild {
        cmake {
            arguments += "-DDEXVM_VIEW_DIAG=" + dexvmFlag("dexvmViewDiag").toString().uppercase()
            arguments += "-DDEXVM_CALL_DIAGNOSTICS=" + dexvmFlag("dexvmCallDiagnostics").toString().uppercase()
            arguments += "-DDEXVM_ALLOW_HOST_ABI_GUEST=" + dexvmFlag("dexvmAllowHostAbiGuest").toString().uppercase()
        }
    }
}
```

```properties
# gradle.properties：保留现有默认行为，只让默认值可见
dexvmViewDiag=false
dexvmCallDiagnostics=false
dexvmAllowHostAbiGuest=false
```

涉及 AGP API 的代码示例不能替代实际构建验证；本次没有运行 Gradle，迁移时应确认所使用 AGP 9.3 的 Provider API 可用性。

## 5. 重构后的代码建议

以下是针对高优先级边界的示例，不展示完整文件，也不改变现有错误消息和业务顺序。示例沿用当前的 `dexvm` namespace/CMake 目标名，便于与现有源码对照；项目品牌、去 guest 文件名和 ABI 标识的完整迁移见 2.6。

### 5.1 把会话启动从 JNI 层下沉到 `runtime_session`

现状：`NativeRunApkSession()` 和 `NativeRunAppProcess()` 在 JNI 文件中完成大部分状态管理和启动。目标是将现有主体移动到会话层；JNI 保留参数/结果转换、轻量会话查找和宿主 JavaVM 接线。

```cpp
// runtime_session/session_controller.h
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace dexvm::session {

struct AppProcess;

std::shared_ptr<AppProcess> FindAppProcess(int32_t process_id);

// process 由调用方持有；running 状态、锁、BindCurrentAppProcess、
// RunApkLifecycleImpl 和最终清理原样迁入，返回值文本保持不变。
std::string RunAppProcess(std::shared_ptr<AppProcess> process,
                          const std::string& runtime_dex_path,
                          const std::string& apk_path);

}  // namespace dexvm::session
```

```cpp
// 迁移后的 JNI 边界：参数/结果转换与宿主集成接线
jstring NativeRunAppProcess(JNIEnv* env, jclass, jint id,
                            jstring runtime_dex_path, jstring apk_path) {
  auto process = dexvm::session::FindAppProcess(id);
  if (process == nullptr) {
    return env->functions->NewStringUTF(env, "FAIL unknown app process");
  }

  JavaVM* host_vm = nullptr;
  env->functions->GetJavaVM(env, &host_vm);
  dexvm::runtime::SetHostJavaVM(reinterpret_cast<void*>(host_vm));

  const char* runtime = env->functions->GetStringUTFChars(
      env, runtime_dex_path, nullptr);
  const char* apk = env->functions->GetStringUTFChars(
      env, apk_path, nullptr);

  // running 状态、BindCurrentAppProcess、RunApkLifecycleImpl 和最终清理
  // 迁入 RunAppProcess。
  std::string report =
      dexvm::session::RunAppProcess(process, runtime, apk);

  env->functions->ReleaseStringUTFChars(env, runtime_dex_path, runtime);
  env->functions->ReleaseStringUTFChars(env, apk_path, apk);
  if (env->functions->ExceptionCheck(env)) {
    env->functions->ExceptionClear(env);
    if (report.empty()) report = "OK stopped";
  }
  return env->functions->NewStringUTF(env, report.c_str());
}
```

这样可以直接在 C++ 测试中调用 `RunAppProcess`，并为后续让两条启动入口复用同一会话控制器、或移除旧单会话入口奠定基础。旧的单会话入口是否保留，需在第 3 节确认后再删除。

该示例不新增 null 参数保护：当前 JNI 入口先调用 `GetStringUTFChars`，把“增加空参数检查”与纯重构混在一起会改变可观察行为。若需要补检查，应作为独立缺陷修复并单独验证。

示例中的查找仍留在 JNI 入口，是为了保持当前“未知 process 不触碰字符串参数”的错误分支；`SetHostJavaVM` 也仍在进程查找成功之后调用。`FindAppProcess` 只是对现有 `AppProcessManager::Find` 的会话层入口，不复制进程状态。

### 5.2 将 VM 相关快照代码移出 bridge，切断 core 与 bridge 的环

目标不是把所有 include 删掉，而是把“生成纯快照”的代码放回它依赖的业务层，把 wire 编解码留在桥层：

```cpp
// framework/view_snapshot.h
#pragma once

#include "render_contract/scene_graph.h"

namespace dexvm::runtime {
struct VMState;
struct VObject;
}

namespace dexvm::framework {

render::SceneFrame CaptureAppSceneView(runtime::VMState& state,
                                         runtime::VObject* content_view,
                                         int32_t width,
                                         int32_t height);

}  // namespace dexvm::framework
```

`bridge` 层只接收纯 `render::SceneFrame`/`ViewSnapshot`，不再 include `core/class_linker.h` 或 `framework/view_root_runtime.h`。依赖应体现为：

```cmake
# 目标依赖示意：bridge 只依赖无实现依赖的协议模型
target_link_libraries(dexvm_bridge
  PUBLIC dexvm_render_contract
         dexvm_model
)
# 不应再出现 dexvm_runtime / dexvm_framework / dexvm_runtime_session

# core 的依赖也应满足：不包含 framework/JNI/session/diagnostics
target_link_libraries(dexvm_runtime
  PUBLIC dexvm_dex
         dexvm_memory
         dexvm_model
         dexvm_classpath
         dexvm_apk_resources
)
```

实际完整依赖集合应以迁移后的源码为准；关键是让 CMake 目标图能够独立编译并暴露真实依赖，而不是继续用最终 `dexvm` 目标掩盖环。

### 5.3 将宿主任务状态从字符串改为枚举（目标类名 `AppTask`）

[AppTask.state](../app/src/main/java/com/dexvm/host/runtime/AppTask.java#L9-L14) 目前是公开的 `volatile String`，字符串在 [MainActivity](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L301) 和 [RecentsSwitcher](../app/src/main/java/com/dexvm/host/ui/RecentsSwitcher.java#L113) 中散布。按 2.6 去掉文件名中的 `guest` 后，目标类为 `AppTask`。可先不改变线程模型，只把状态收紧：

```java
public final class AppTask {
    public enum TaskState {
        CREATED,
        STARTING,
        RUNNING,
        STOPPING,
        STOPPED,
        FAILED
    }

    public volatile TaskState state = TaskState.CREATED;

    public boolean isAlive() {
        if (state == TaskState.STARTING) return true;
        return state == TaskState.RUNNING && hasLiveProcess();
    }
}
```

迁移时保留原有判定：

- `STARTING` 视为存活，即使进程 ID 尚未产生；
- `RUNNING` 需要 `hasLiveProcess()` 为真；
- `STOPPING/STOPPED/FAILED` 为无效状态；
- UI 中的“启动中/后台”等中文标签在 `RecentsSwitcher` 的目标状态上继续映射，不改变文本。

同时删除 [MainActivity.java:713–715](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L713-L715) 的重复 `setProcessId`。后续再把任务表、启动/停止/恢复编排提取为 `AppTaskManager`；第一阶段仍由 Activity 持有，避免改变现有销毁和切换语义。

### 5.4 合并窗口钳制实现

将现有 C++ 规则原样集中到 `runtime_session` 的窗口头/source，两个 JNI 入口都调用同一函数：

```cpp
// runtime_session/window_runtime.h（窗口纯类型已拆到 model/app_window.h）
#pragma once
#include <cstdint>

namespace dexvm::session {

inline int32_t ClampGuestWindowWidth(int32_t width) {
  return width < 320 ? 320 : (width > 2048 ? 2048 : width);
}

inline int32_t ClampGuestWindowHeight(int32_t height) {
  return height < 480 ? 480 : (height > 4096 ? 4096 : height);
}

}
```

```cpp
// 两个 JNI 入口均只调用统一函数，不再重复阈值
void NativeSetGuestWindowSize(JNIEnv*, jclass, jint width, jint height) {
  const int32_t w = session::ClampGuestWindowWidth(width);
  const int32_t h = session::ClampGuestWindowHeight(height);
  // 原有 SetGuestWindowSize / SessionState 行为不变
}
```

Java 端仍需对 UI 视口做限制，因此可保留当前 `SurfaceHost`（按 2.6 迁移后为 `SurfaceHost`）中的常量，但应把它们与 C++ 规则视为同一契约：确认默认高度后，用一个明确的兼容性测试覆盖边界值，而不是继续复制一份隐式规则。

### 5.5 关闭默认情况下的 JNI 诊断环写入

[InvokeJni](../app/src/main/cpp/guest_jni/jni_env.cc#L646-L700) 每次调用都会写入调用环，但 ring 的读取仅发生在 verbose 路径。可以把写入收口到已有的诊断开关之后，避免生产热路径付出字符串格式化与动态分配的成本：

```cpp
if (dexvm::runtime::VerboseDiagnosticsEnabled()) {
  RecordJniCall(e, target, receiver);
}
```

这不会改变 JNI 调用结果；开启 verbose 时仍可得到后续调用的 ring。若要连每线程 `std::string` 槽位的内存也移除，可进一步把 ring 的存储放到 `DEXVM_CALL_DIAGNOSTICS` 条件中或改为首次诊断时惰性分配。该改动属于诊断行为调整，应在确认没有脚本依赖默认关闭时的历史 ring 后实施。

## 6. 重构总结

### 6.1 建议优先执行的内容

| 优先级 | 内容 | 预期收益 | 主要风险 |
| --- | --- | --- | --- |
| 立即、低风险 | 删除三个空实现文件和空 `dexvm_binder` 目标；删除旧 UI bridge/render 测试与退役入口；删除无效 import/include、重复 `setProcessId`；修正设备测试的缺失 suite | 减少假目标、假依赖和误导性测试入口 | 低；不改变生产行为 |
| 立即、低风险 | 修正文档/协议版本/不存在的路径引用；让 `architecture_boundaries.sh` 检查真实存在的模块 | 恢复仓库事实一致性，避免后续错误判断 | 低 |
| 短期、中风险 | 统一 SDK/JDK/API level 解析；补齐构建开关默认值；抽取窗口钳制函数；将诊断 ring 写入按开关门控 | 消除机器相关构建和部分重复逻辑，减少热路径诊断开销 | 中；需要主机和 JNI 回归 |
| 中期、中高风险 | 从 `runtime_contract.cpp` 下沉会话启动；拆分 `AppTaskManager`；拆注册/资源/输入等大文件；修正 CMake 实际依赖 | 明确会话职责、降低 JNI 耦合、让职责可单测 | 中高；启动顺序、返回文本和异常路径必须逐一验证 |
| 长期、高风险 | 拆除 `core`/`framework`/`bridge`/`session` 环；拆分 `GuestVmState` 和 GC 根所有权；淘汰旧 native/JNI/宿主类借用路径 | 架构真正可分层，支持多会话和未来扩展 | 高；涉及 GC、线程、JNI、窗口和 UI，必须专项测试及设备回归 |
| 命名迁移 | 文档、应用显示名及 Gradle 根项目名改为 `nestVM`；所有 `guest` 文件名/目录名移除；文件名迁移不改源逻辑 | 完成项目更名和文件命名约定 | 低；但 Java 类名、include、CMake 列表和文档链接必须同步 |

### 6.2 删除与代码量变化

- 可立即确定的删除项以空目标文件和约 1.5k 行旧 UI bridge/render 测试代码为主。旧测试不在生产二进制中，因此它们不会按行数直接减少 `libdexvm.so`。
- 生产二进制可确认减少的部分包括空 `dexvm_binder` 目标、空 source 文件和少量死代码；主要收益是构建/链接面更清晰。
- 若确认反射借用永久关闭、旧单会话入口没有外部自动化调用、旧 carrier facade 不再保留，生产代码还能删除较大一段休眠路径；这部分当前只能标为“需进一步验证”，不应把其行数计入已确认收益。
- 拆分大文件和下沉启动逻辑本身通常不会显著减少总行数，甚至可能因接口和小函数略微增加；应以其可维护性、可测试性和可独立构建性作为收益，而不是以行数下降为目标。
- 项目更名和去 `guest` 文件名以机械迁移为主，不改变运行逻辑；其中会因 Java 文件名约束同步改类名，并需更新引用与构建清单，不预计显著减少代码量。
- Java 源码包路径目标为 `com.nestvm.host`，其迁移需与 JNI 类查找和静态符号同步完成；`applicationId` 和 native 库名不随品牌或文件名自动更改，仍按独立的兼容方案处理。

### 6.3 主要风险

1. **GC 与对象根**：拆分 `GuestVmState` 会改变栈/字段的可达性，必须保证每个含 `VObject*`/`ObjHeader*` 的字段有明确的根扫描或 Pin 责任；现有手工 Pin 点分布很广，这是最高风险项。
2. **多会话与 TLS**：把 core 中的直接 session 访问改为回调时，必须验证背景 AppProcess、suspend/resume、宿主 UI 线程、JNI attach 线程都绑定正确会话，不能退化为进程级单活跃假设。
3. **JNI 与异常语义**：会话启动迁移必须保持函数返回字符串、null 参数处理、JavaVM 设置、running 标志和清理顺序不变；JNI 层的异常检查不能被“优化”掉。
4. **Scene 协议**：将 VM-dependent 快照生成移到 framework 时，SCN1 属性号、revision、patch 和资源上限不能变化；C++/Java 协议版本需同步验证。
5. **删除 API 的兼容性**：`nativeRunApkSession`、host class source、CarrierThreadHandle 等虽然仓库内无调用，但可能是外部脚本、手动诊断或后续功能依赖。必须先确认库外调用面，再决定删除还是迁移。
6. **构建图修正**：补齐 CMake 直接依赖后，可能暴露当前编译单元之间的真实链接错误，需分目标逐步验证；不应以一次性重写 CMake 的方式修复。
7. **品牌与 ABI 混淆**：改项目名、改文件名、改 Java 包/`applicationId`/JNI 符号是不同风险级别。必须以独立提交和兼容性说明推进，否则可能导致安装身份变化、JNI 符号失效或已有自动化调用中断。

本次没有运行任何构建、单元测试、设备测试或性能测试，不能声称上述重构已经验证行为等价。实施前至少应覆盖项目现有的主机回归、C++ 模块单独链接、Scene 自测、JNI/线程/GC 测试、应用生命周期回归，以及多 App 切换和设备 Scene 验收。
