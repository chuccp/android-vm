# Android VM 架构重构基线、问题分析与目标设计

> 后记（2026-12-10）：Scene 单轨已接管产品渲染，旧 `legacy` 物化器包、
> 专用宿主控件和兼容解析器已删除。本文涉及这些文件的内容仅保留为历史基线，
> 不再代表当前实现。

> 状态：核心重构已实施并通过行为回归，但 §9.2 的终态文件/职责指标尚未全部
> 达到（2026-12-07）。文中的“当前”指审查基线；已实施内容见 §0、§13，
> 最终验证、已知基线差异和剩余架构项见 §14。
>
> 审查日期：2026-12-07
>
> 基线提交：`6d96ff7cb38858d809e01439399259213c432916`
>
> 审查范围：当前工作树中的 Host Java、生产 C++、构建配置、测试入口和协议边界。
>
> 最高约束：可观察业务行为、Guest 语义、JNI 契约、UI 线协议、持久化格式和测试契约保持不变。

## 0. 实施落地记录

本轮已落地以下结构与清理；文档中的完整终态验收仍以 §6.2、§9.2 为准：

- C++ 目录已拆出 `model/`、`classpath/`、`apk_resources/`、`guest_jni/`、
  `native_binding/`、`render_contract/`、`runtime_session/`、`contract/` 和
  `diagnostics/`；旧的 `jni/`、`session/` 路径已删除。
- `apk_resources` 已脱离 framework 依赖；ClassLoader 模型进入
  `classpath/loader_registry.*`，APK/Manifest/ARSC/AXML 字节解析进入
  `apk_resources/session.*`。
- `object_access` 与 `virtual_invoke` 已成为唯一的对象槽和虚调用基础实现；
  `DrawSink`、draw 命令 DTO、`RenderOutput` 和导出器端口进入
  `render_contract/`。
- Fragment、LayoutInflater/addContentView、Window callback/decor/content、
  View 展示态/焦点/动画/observer、Looper/MessageQueue/Message 池和 draw 命令
  侧表已迁入 `VMState::GuestVmState`；新会话不再依赖这些旧全局裸指针表。
- `RegisterFrameworkBuiltins` 已收敛为短编排函数，Application/Content/
  Resources、View、OS/Graphics 注册分别进入独立 domain registrar；注册顺序
  与内建清单断言保持不变。
- `NativeRuntime::HandleExternal` 已收敛为符号解析和短分派器；system/
  logging、memory/stdio、pthread、platform、time、file/thread/dl 和
  process/filesystem 分支进入显式 dispatch domain。
- 原 `core/builtins_internal.h` 与 `core/framework_builtins_internal.h`
  include-all 头已删除，声明按 string/thread/io/reflect、app/view/os/
  resources/net 等领域拆入 `builtins_api/`、`framework_api/`。
- `GuestSchedOps`、`GuestMainFn` 和调度接线声明已迁入
  `coroutine/scheduler_ops.h`；`coroutine/` 不再 include `core/`，反向依赖由
  边界脚本固定。
- View click listener/text watcher 和 Popup token 表已迁入 `GuestVmState`；
  GC 外部根 visitor 由 `GcAttach` 绑定当前 VMState，并在新会话引导时替换。
- Host Java 增加 `HostApplication` 作为 catalog 和 TLS/font/Skia worker 的
  进程级所有者；`GuestSessionGateway` 让 MCP 不再直接依赖具体
  `MainActivity`；`UiBridgeMaterializer.applyProps` 已拆成文本、图片、背景、
  控件、选择态、复合控件和通用布局七个 binder，顺序保持不变。
- 设备考卷已从 `runtime_contract.cpp` 的 `.inc` 拼接迁出为独立编译单元，
  通过 `diagnostics/device_exam/device_exam_api.h` 暴露 `RunDeviceExam`、
  `RunGuestSession` 和异常描述端口；contract 只负责 JNI 字符串/异常边界。
- 进度日志、单会话输入状态、Guest 逻辑窗口和 starting-window 状态分别由
  `diagnostics/progress_log.*`、`runtime_session/session_state.*`、
  `runtime_session/guest_window.*`、`runtime_session/presentation_state.*`
  显式拥有；JNI TU 和 diagnostics 共享公开状态端口，不再读取另一 TU 的静态
  变量或函数局部上下文。
- Host Java 增加 `GuestSurfaceHost`，集中持有 materializer、Guest 根 View、
  UI envelope/patch 应用、弹层锚点弱引用和视口缩放；`MainActivity` 不再直接
  管理这些绘制态字段。
- 桌面应用网格渲染与宿主视觉常量分别进入 `ApkGridAdapter`、`HostTheme`；
  `MainActivity` 只保留网格事件路由，不再同时维护 tile 构建和颜色/圆角细节。
- Host 运行页/桌面页结构进入 `HostShell`，APK scan/import/remove 流程进入
  `ApkCatalogController`；Activity 通过显式 delegate 接收 UI 动作。
- 设备诊断 intent、viewport/orientation、frame/progress pump 和 splash/log/
  guest presentation state 进一步拆到 `HostDiagnosticsController`、
  `GuestViewportController`、`GuestSessionPump`、`GuestPresentationController`。
- Guest session runner 的公开入口迁入 `runtime_session/guest_session.*`；
  diagnostics 只注册具体 runner 实现，contract 不再从 diagnostics 调 session loop。
- `UiBridgeMaterializer` 通过 `GuestInputPort`/`NativeGuestInput` 回灌；
  三个无调用 JNI 面、旧 viewId 点击队列、重复参数 helper、纯转发根替换方法
  和已确认的调试日志已删除。
- 新增 `tools/architecture_boundaries.sh` 检查关键 include 方向和旧路径残留。

验证记录见 §14。没有连接 Android 设备时，UI bridge 的真实设备截图段不能视为
通过；该环境限制不改变宿主协议、首帧、JNI、native 和构建回归的结论。

## 1. 结论摘要

当前工程的核心问题不是少数命名或格式问题，而是五个结构性失衡：

1. **职责失焦**：`RegisterFrameworkBuiltins` 单函数约 3,301 行，
   `NativeRuntime::HandleExternal` 约 403 行，
   `UiBridgeMaterializer.applyProps` 约 515 行，`MainActivity` 同时承担 UI、
   会话、桥启动、视口计算、轮询和 MCP 状态读取。
2. **模块边界不真实**：CMake 有多个静态库名，但 `core/` 同时包含 VM、Java
   builtins、Android framework、资源、宿主桥实现和 UI 输入派发；源码依赖仍
   通过两个 include-all 内部头和一个大而全公开头穿透。
3. **状态所有权不完整**：`GuestVmState` 只收纳了少量侧表。大量持有
   `VObject*` 的全局容器仍散落在 `framework_view.cc`、`framework_os.cc`、
   `framework_fragment.cc` 等文件，靠手工 reset 保证不跨会话悬挂。
4. **重复实现明确存在**：对象字段查找、槽读写、虚调用、pending exception
   诊断和 MCP 参数解析均有多份近似代码；修改一处容易出现语义漂移。
5. **生产契约与调试/测试代码耦合**：`runtime_contract.cpp` 当前编译单元实际
   约 4,990 行，其中包含 3,235 行设备考卷支持和 549 行测试入口；还有若干无
   调用方的 JNI 入口和针对具体 APK 类名的无条件日志分支。

重构按一个完整变更集一次性完成，不设置阶段交付、阶段提交或中间验收点。实施期间
可以为了保持可编辑性调整操作顺序，但最终必须同时完成模块边界、共享原语、状态
所有权、大文件拆分、宿主编排和死代码清理。不能把目录搬迁当成完成标准，也不能把
`runtime-libs`、`target-app` 中由反射/协议间接调用的兼容面当成普通未引用代码。

## 2. 审查基线

### 2.1 工作树说明

审查开始时工作树不是干净状态，已有用户修改、删除和未跟踪文件。本次分析以
当前工作树为准，不还原、不覆盖、不清理已有改动。

关键既有变化包括：

- Host Java、`core/`、`jni/runtime_contract.cpp`、`framework/render.cc` 等已有修改；
- `core/guest_vm_state.h` 为未跟踪新文件；
- `McpAppService.java`、`McpToolCatalog.java` 为未跟踪新文件；
- 审查开始时 `docs/` 下原有文件均由用户工作树删除；本轮新增本文档。

### 2.2 体量基线

| 范围 | 文件数 | 行数 | 说明 |
| --- | ---: | ---: | --- |
| 生产 C++ 实现 | 77 | 81,024 | 不含头文件和测试 |
| 生产 C++ 头文件 | 59 | 7,912 | 不含测试 |
| Host Java | 43 | 10,404 | `app/src/main/java/com/dexvm/host` |
| C++/Java 测试源码 | 116 | 28,855 | 行为回归资产 |
| `runtime-libs` Java | 2,002 | 295,567 | Guest boot classpath 兼容面 |
| `target-app` Java/Kotlin/C++ | 51 | 9,172 | 独立语义与 UI fixture |

### 2.3 高复杂度热点

| 文件 | 行数 | 当前职责 | 主要风险 |
| --- | ---: | --- | --- |
| `core/framework_builtins.cc` | 约 3,600 | 通用助手、framework 注册、Context/OS/GL 和窄 VM seam | View/ViewGroup/ViewParent、TextView/Widget/LinearLayout/RelativeLayout/ScrollView 主体已迁入 runtime-libs |
| `nativevm/native_runtime.cc` | 1,513 | SO 生命周期、调度编排、外部符号入口 | 外部 ABI 已按 system、memory/io、pthread、platform、time、io、process 拆分 |
| `nativevm/guest_thread.cc` | 590 | 线程创建、运行、TLS 与生命周期 | 属性、取消、同步原语已迁至独立 `thread_*.cc` |
| `core/interpreter.cc` | 3,945 | 解释器、方法解析、异常路径、大量 opcode 语义 | 取消与 trace 状态已迁至 `interpreter_diagnostics.cc` |
| `core/builtins_reflect.cc` | 3,680 | 反射、泛型、注解与成员镜像 | 动态代理迁至 `builtins_proxy.cc`，Class 元数据迁至 `builtins_class_metadata.cc` |
| `core/builtins_io.cc` | 2,111 | Java IO、网络、文件、pipe 与公共 socket 辅助 | PrintStream、Inflater、RAF、NetworkInterface 和 NIO 已独立 |
| `core/framework_view.cc` | 2,726 | View 宿主状态辅助与弹层 intrinsic | View/ViewGroup 公开语义已归 lib；点击/焦点回灌在 `framework_view_bridge.cc`，render 不再覆盖 guest 方法体 |
| `nativevm/a64_cpu*.cc` | 按模块拆分 | AArch64 state、解释执行、SIMD、memory、JIT 和 fault trampoline | 核心分发限制在 1,000 行内，JIT/FP/atomic 独立模块 |
| `framework/render.cc` | 3,514 | 测量、布局、遍历、Canvas、字面渲染、诊断 dump | 通过手写前置声明穿透 `core/` 内部符号 |
| `jni/runtime_contract.cpp` | 1,206 | JNI 注册、会话、宿主桥、TLS、字体、输入队列、测试编排 | 加上两个 `.inc` 后单编译单元约 4,990 行 |
| `UiBridgeMaterializer.java` | 2,513 | envelope 应用、树构建、属性绑定、控件交互、overlay、媒体、patch | 典型上帝类；`applyProps` 约 515 行 |
| `MainActivity.java` | 1,537 | 桌面/运行 UI、APK 导入、会话控制、轮询、缩放、桥启动、MCP 读取 | Activity 兼应用控制器；生命周期和重建风险高 |

### 2.4 只读验证结果

本轮已执行：

- `:app:compileDebugJavaWithJavac`：通过；
- `:app:lintDebug`：通过，`0 errors / 24 warnings`；
- 使用当前 NDK `compile_commands.json` 对 79 个生产编译单元（77 个 C++、
  2 个汇编）追加
  `-Wunused-function -Wunused-variable -Wunused-const-variable -fsyntax-only`：
  无 unused 类警告；仅有一个与本主题无关的 `opcodes.cc` C99 designator 警告；
- `git diff --check`：通过；
- 检索重复 include、JNI 调用方、全局侧表、协议常量和重复助手。

审查轮未执行完整设备回归；实施轮已在非无头 AVD 上完成 UI、APK、MCP、
native 与截图验证，最终结果见 §14。

## 3. 当前架构核心问题

### 3.1 大函数真实存在，不是风格评价

`core/framework_builtins.cc:1100-4400` 的 `RegisterFrameworkBuiltins` 同时完成：

- 会话状态手工复位；
- Context、Application、Provider、ContentResolver、Resources、Theme；
- View/ViewGroup 窄桥接、Widget 宿主 seam、Toolbar 点击回灌、Toast；
- Message、Looper、Handler、Process、SystemClock、Os；
- EGL/GLES 常量；
- Fragment 和 Network 注册分派；
- builtin 清单断言与 API stub 补装。

这不是“长注册表”，而是一个跨多个 Android 子系统的 3,300 行编排函数。

`nativevm/native_runtime.cc` 的 `HandleExternal` 负责构造分派上下文并依次进入以下 domain：

- libc 内存、字符串、格式化、stdio、目录与 stat；
- pthread、futex、TLS、signal 邻接语义；
- dlopen/dlsym/dlclose/dl_iterate_phdr；
- syscall、socket、inotify、属性读取；
- 虚拟文件路径与宿主路径投射；
- external fallback。

它把“外部符号查找”“ABI 参数读取”“具体 libc 语义”和“系统资源策略”放在
同一控制流中，任何组件的修复都可能让另外几组分支重新审阅。

### 3.2 `core/` 是混合容器

当前 `core/` 约 51,251 行，同时包含：

- VM 核心：`vm_types`、`class_linker`、`interpreter`、`exception`、`gc`；
- Java builtins：`builtins_*`；
- Android framework：`framework_*`；
- 宿主桥实现：Notification、Toast、Popup、TLS、Font、Skia；
- 资源、存储、网络、媒体、传感器；
- UI bridge 输入派发和 click/popup 侧表。

因此 target 名称无法表达真实依赖。例如：

```text
core/class_linker.h
  -> session/class_loader.h
  -> core/vm_types.h

session/session.cc
  -> core/framework_builtins.h
  -> session/session.h
```

这里不是严格的头文件无限递归，但已经形成 `core -> session` 与
`session -> core` 的双向概念依赖。`ClassLinker` 需要 loader 模型，
`session::Session` 又需要 framework builtin 类型；两者应共同依赖中立的模型/
契约，而不是互相认识实现层。目标拆分见 §4.2：loader 模型/注册表进入
`model/classpath`，APK/manifest/resource 字节解析进入 `apk_resources`。

另有明确反向依赖：

```text
core/framework_view.cc
  -> bridge/ui_bridge_input.h

bridge/ui_bridge_protocol.h
  -> core/vm_types.h
```

VM/framework 语义不应知道宿主 UI bridge；纯 UI 线协议也不应依赖 Guest VM 对象。

Guest JNI 与 native machine 也没有独立边界：

```text
jni/jni_env.h
  -> jni/native_manager.h
  -> nativevm/native_runtime.h
```

只想使用 JNIEnv 的 TU 会被迫看到 Guest CPU/ELF/native runtime。`NativeManager`
实际是 VM 与 native machine 的适配器，不是 JNI 函数表本身，目标应移到
`native_binding/`。

### 3.3 include-all 内部头让模块边界失效

- `core/builtins_internal.h`：758 行；
- `core/framework_builtins_internal.h`：664 行；
- 两者共出现 47 次 include，分布在 30 个生产文件中；
- `builtins_internal.h` 含约 646 个跨 TU 声明，
  `framework_builtins_internal.h` 含约 460 个。

这使任意 builtins TU 都能看到大多数内部实现。目录上的 Java builtins、
framework builtins、resource、view 和 bridge 被头文件重新粘成一个“全局符号池”。

### 3.4 `GuestVmState` 只完成了一小部分所有权收敛

`VMState` 已拥有 `GuestVmState`，方向正确，但目前只覆盖：

- local services；
- context themes；
- view overlays；
- touch delegate/listener；
- component callbacks；
- intent filters；
- notification/audio/telephony/sensor manager；
- display metrics fallback。

仍有大量持有 Guest 指针的全局表，例如：

- `framework_view.cc`：View TreeObserver、selected/activated/focus、background、
  text style、focus listener、animation、click registry、popup registry 等 33 张表；
- `framework_os.cc`：Looper、thread-to-Looper、Message pool；
- `framework_activity_window.cc`：window callbacks、decor/content 映射；
- `framework_fragment.cc`：FragmentManager、Fragment 列表、Transaction；
- `framework_inflate.cc`：added content views、LayoutInflater 缓存；
- `framework_content_storage.cc`：ContentResolver、PackageManager、ApplicationInfo；
- `bridge/ui_bridge_protocol.cc`：`g_guest_view_draws`；
- `framework/render.cc`：`g_view_min_sizes`。

这些状态目前依靠 `RegisterFrameworkBuiltins`、`RegisterRenderPipeline` 和
`GuestRuntimeReset` 中多组手工 clear 维持安全。新增一种状态而漏掉任一 reset，
就可能把旧 Heap 的对象指针带入新 VM。

目标不是把所有进程级基础设施都塞进 `VMState`，而是区分：

1. **Guest 堆所有权状态**：必须由 `VMState/GuestVmState` 拥有并随 Heap 销毁；
2. **宿主进程服务**：字体 worker、Skia worker、TLS bridge 等长生命周期服务，
   由明确的 host service 对象管理；
3. **纯缓存**：可由所属服务持有，不能保存跨会话 Guest 指针。

### 3.5 对象访问与虚调用重复

当前至少有四份同签名或近似 `CallVirtual`：

- `core/framework_builtins.cc:778`
- `framework/render.cc:136`
- `core/builtins_unsafe.cc:1170`
- `core/framework_fragment.cc:99`

另有：

- `framework/lifecycle_driver.cc` 的 `CallGuest`
- `core/builtins_classloader.cc:610` 的 `InvokeVirtualNamed`

这些实现都承担“构造 probe VMethod -> FindInterfaceImpl -> 拼 self 参数 ->
InvokeMethod -> 处理 out”的同一职责，只在空对象、找不到方法和异常清理上略有差异。
这些差异必须被显式建模，不能靠复制代码隐含保留。

字段查找也至少存在于：

- `core/framework_builtins.cc`
- `framework/render.cc`
- `framework/lifecycle_driver.cc`
- `core/builtins_reflect.cc`
- `bridge/ui_bridge_protocol.cc`
- `core/framework_net.cc`

`GetRefField/SetRefField/GetIField/SetIField/GetArrRef` 等槽访问也在多个 TU
重复定义。对象布局语义应只有一套实现。

### 3.6 JNI contract 与测试/诊断混杂

`jni/runtime_contract.cpp` 当前直接 include：

- `jni/contract/device_exam_support.inc`：3,235 行；
- `jni/contract/exam_entrypoints.inc`：549 行。

所以一个表面 1,206 行的 JNI 文件，实际编译单元接近 5,000 行，同时拥有：

- native method 注册；
- APK 生命周期与常驻会话；
- progress/crash/host snapshot；
- font/TLS/sensor/notification/toast/popup；
- 单槽 UI 输入队列；
- 设备考卷、native library 提取、JNI trace、crash replay。

`bridge/ui_bridge_jni.cc` 还手写声明 13 个 `DexVmSessionEnqueue*` C 符号，
绕过显式输入端口头文件，形成 bridge/JNI/session 三方隐式协议。

### 3.7 宿主 Java 的职责串联过长

`MainActivity` 当前是 Activity 加应用控制器，直接拥有：

- 桌面、运行页、日志卡片、guest 浮层；
- APK 导入和删除；
- guest 会话启动/恢复/退出；
- progress 和 session 两套轮询；
- 逻辑视口计算和缩放；
- sensor/notification/toast/popup/TLS/font/Skia 桥启动；
- MCP 状态读取接口；
- intent 诊断入口。

`McpVmAutomation` 又通过 `mcp*()` 方法直接读取 Activity 的运行态、View 根、
catalog 和 materializer。MCP 能力层因此依赖 Activity 的内部字段，而不是稳定
会话端口。

`UiBridgeMaterializer` 已完成 parser/models/factory/host layouts/media 的部分拆分，
但仍然集中：

- 全量与 patch；
- 82 个协议属性的绑定；
- TextView/Image/Background/Progress/CompoundButton/Rating/Drawer/Toolbar；
- DatePicker/TimePicker/Calendar/NumberPicker/WebView/Video；
- Adapter/Spinner/Pager/Radio/Grid；
- 点击、焦点、文本、Seek、Rating、Drawer 回灌；
- overlay/scrim/popup；
- 复杂布局 fallback 与 patch 几何。

`applyProps` 是从 1321 行到 1835 行的单方法，按类型分支不断追加，已经是典型
“所有 widget 共用一个变更面”。

### 3.8 CMake target 并未表达真实依赖

当前 `dexvm_runtime` 同时包含 VM、全部 builtins、Android framework、
host bridge 实现和部分宿主队列，并被最终 `dexvm` 与其它静态库一起链接。
静态链接会从最终可执行文件重新解析未定义符号，所以 target 名本身不能阻止：

- `core` include `bridge`；
- `core` include `session`；
- `framework` 手写声明 `core` 私有函数；
- `builtins` 反向依赖 framework 内部头。

目标边界必须由窄头文件、明确端口和 include 检查共同保证，而不是只看目录或
CMake target 名称。

### 3.9 调试残留和具体 APK 特判

存在大量无条件诊断日志，部分直接匹配具体类名或包名，例如：

- `interpreter.cc` 中的 `bindService`、`filedownloader`、`com/zhihu/...` 分支；
- `builtins_reflect.cc` 中的 `UDIDGuestInfo`、Jackson/Kotlin 注解日志；
- `framework_resources_theme.cc` 的四项空字符串诊断；
- `framework_content_storage.cc` 的 quiet miss 日志；
- `builtins_system.cc` 的 `MapperFeature.ordinal` 日志；
- `exception.cc` 的账号/cloudid/Jackson/OkHttp 类型日志。

README 明确声明不针对包名、厂商或加固产品添加特判。纯日志特判虽不应改变业务
返回值，但它仍会：

- 污染热点路径；
- 固化已结束的现场调查；
- 制造维护误解；
- 使代码看起来依赖特定 APK 内部混淆名。

不是所有 `TEMP` 代码都是纯日志，不能统一按“调试残留”删除：

- `core/builtins_classloader.cc:227` 的 `DumpDexBytes` 会把内存 DEX 写入
  Context data directory，并在 `:259/:276` 被实际调用；它有真实文件系统副作用；
- `core/tls_bridge.cc:425` 之后的 `x-app-za` 注入是为当前 Guest 行为服务的
  功能性兼容代码，不是只有日志；
- `core/framework_dialog.cc` 的 `DebugDialogProbe*` 虽属于设备诊断支撑，但
  当前仍由 device exam 实现调用。

这些内容必须分别处理：确认诊断工具不再依赖后删除，或移入显式诊断/兼容端口。
在该决定完成前，不能为了“清理 TEMP”改变默认磁盘写入或网络请求字节。

README 当前声明“不针对包名、厂商、加固或反加密产品添加特判”，但源码中至少
存在上述功能性特判。这不是本轮可以顺手改变的业务语义，应在文档和代码中如实
标记为兼容 seam；若未来要移除，必须作为独立业务变更，以设备回归证明不再需要。

`DexVmUiBridge`、`DexVmViewTree` 和 `DexVmSkia` 的部分日志被现有脚本断言，
也不能按“日志都无关紧要”粗暴删除；应保留协议要求，并把可选的深度 dump
移到显式诊断开关。

### 3.10 确定的无调用方 JNI 面

仓库内检索显示以下 Java native 方法没有调用方：

| JNI 方法 | 当前实现/注册 | 事实 |
| --- | --- | --- |
| `nativeRunFixture` | `runtime_contract.cpp:267`，注册于 `:1002` | 只有 Java 声明、C++ 实现和注册，无仓库调用方 |
| `nativeRunApkLifecycle` | `runtime_contract.cpp:644`，注册于 `:1004` | 仅有一个 wrapper；实际共享实现被 `nativeRunApkSession` 使用 |
| `nativeDispatchViewClick` | `bridge/ui_bridge_jni.cc:58` | 宿主已走 `nativeDispatchViewObjectClick`，无 Java 调用方 |

这不同于“有诊断脚本间接调用”的面。`nativeRunExam`、`nativeRunTlsSelfTest`、
`nativeVmVersion`、`nativeSetGuestTrace` 仍有真实调用，必须保留。

## 4. 目标架构

### 4.1 分层与依赖规则

```text
host Android UI / MCP
          |
          v
host session controller / MCP services
          |
          v
host-facing JNI contract
          |
          +---------------------+
          |                     |
          v                     v
runtime session          diagnostics
          |                     |
          +----------+----------+
                     |
                     v
              bridge presenter
                     |
                     v
            framework semantics
                     |
          +----------+-----------+
          |                      |
          v                      v
builtins (Java / Android)   framework render output
          |                      |
          +----------+-----------+
                     |
                     v
              core VM runtime
       /       /       |       \       \
    model    dex   memory  coroutine  classpath

peer/low-level modules:
  nativevm        Guest CPU / ELF / address space / syscalls
  native_binding  VM JNI <-> Guest native machine
  apk_resources   APK / DEX bytes / manifest / raw resources
  hostbridge      pure host request values and bounded mailboxes
  render_contract pure draw/frame DTO and RenderOutput interface
  bridge protocol pure UI DTO and codec; no VM or framework dependency
```

依赖箭头表示“调用方依赖被调用方”。上图中 `bridge presenter` 只依赖 VM、
builtins、`render_contract` 和纯 protocol；`framework` 不依赖 presenter/protocol，
而通过 `render_contract` 的 RenderOutput 输出快照与 draw 数据。

强制依赖规则：

1. `vm` 不知道 Android framework、宿主 Java、UI protocol 或测试 fixture。
2. `dex`、`memory`、`coroutine` 只提供各自底层能力，不反向依赖上层 semantics。
3. `model` 只定义 loader 纯数据结构；`classpath` 负责 loader 注册表和 dex
   归属/委派关系，不负责宿主编排。
4. `apk_resources` 只负责 APK/DEX bytes、manifest、ARSC/AXML、asset/zip 读取，
   不创建 Guest 对象。
5. Java builtins 与 Android builtins 只通过 VM API、classpath API、APK resource
   bytes 和 hostbridge API 工作。
6. framework 语义依赖 VM API、builtins API 和 `render_contract`，不直接 include
   bridge protocol/presenter。
7. UI protocol 只依赖纯 DTO、reader/writer，不依赖 `VObject` 或 framework。
8. hostbridge 只传纯值，不知道 Guest Heap。
9. `render_contract` 只定义纯 draw/view-frame DTO 和输出接口，不依赖 VM、
   framework 实现或 bridge。
10. `nativevm` 不知道 VM 的 `VObject/VClass/VMethod`；VM 与 Guest native machine
   的适配集中在 `native_binding`。
11. `runtime_session` 编排 VM、classpath、APK、builtins、framework 和 presenter，
    但不包含 host JNI 参数转换。
12. contract 是宿主 JNI 组合根，只做参数转换、生命周期调用和错误边界，不承载
    framework、资源解析或设备考卷实现。
13. diagnostics 只依赖 `runtime_session` 的公开接口，不能通过 `.inc` 读取
    contract 的私有静态状态。
14. 测试支撑可以依赖生产层，生产层不能依赖测试支撑。

禁止新增名为 `common/`、`util/`、`foundation/` 或 `misc/` 的兜底模块。确有共享
模型再进入 `model/`，确有跨模块接口再进入明确的 contract/port 文件。

### 4.2 C++ 模块职责矩阵

| 层 | 模块 | 核心职责 | 允许依赖 | 禁止依赖 |
| --- | --- | --- | --- | --- |
| L0 | `model/` | `ObjHeader/VObject/VArray/VString/Value`、class metadata、loader/resource 值模型、对象槽访问 | C++ 标准库；对 `dex::DexFile` 使用前置声明 | IO、VM 执行、Android、bridge、contract |
| L1 | `dex/` | DEX 解析、校验、opcode、MUTF-8 | C++ 标准库 | `model`、VM execution、builtins、framework |
| L1 | `memory/` | Heap、句柄、GC 基础内存 | C++ 标准库 | `model`、VM semantics、framework、UI |
| L1 | `coroutine/` | Fiber、GuestTask、Scheduler、纯 callback SchedulerOps | C++ 标准库、自身 callback contract | `model`、VM builtins、Android、bridge、contract |
| L1 | `classpath/` | `LoaderState`、loader registry、dex 归属/委派 | `model`、`dex` | `ClassLinker`、framework、APK runtime session |
| L1 | `hostbridge/` | 纯请求值、bounded mailbox、小端 codec | C++ 标准库 | `VObject`、VM execution、framework |
| L1 | `render_contract/` | framework 与 presenter 共用的纯 draw/view-frame DTO 和 RenderOutput 接口 | C++ 标准库 | `model`、VM、framework 实现、bridge |
| L1 | `bridge/protocol/` | UI envelope、node/patch DTO 与 codec | C++ 标准库、`render_contract` | `model`、VM、framework、host JNI |
| L2 | `vm/` | ClassLinker、解释器、runtime state、异常、GC、intern、VM object factory | L0/L1 modules | Android、APK session、builtins、framework、bridge、host JNI |
| L2 | `nativevm/` | Guest CPU/ELF/address space/thread/syscall/Bionic exterior | 自身 ABI 类型、C++ 标准库 | `model/`、`VObject/VClass/VMethod`、builtins、framework |
| L2 | `apk_resources/` | APK、DEX bytes、manifest、ARSC、AXML、asset/zip 读取 | `model` | `dex` parser、Guest 对象创建、framework、host JNI |
| L3 | `guest_jni/` | Guest 可见 JNIEnv/JavaVM、handles、reflection | `model`、`vm` | Host `NativeBridge`、Android UI、contract |
| L3 | `builtins/java/` | Java 类内建语义、反射、IO、String、Thread、Unsafe | `vm`、`coroutine`、`classpath`、`apk_resources`、`hostbridge` | Android View、bridge protocol、host JNI |
| L3 | `builtins/android/` | Android guest 类与 listener 语义、资源对象投影 | `vm`、`coroutine`、`classpath`、`apk_resources`、`hostbridge` | Host JNI、MCP、bridge presenter、framework 实现 |
| L4 | `native_binding/` | `NativeManager`、trampoline、Guest JNI 与 Guest native machine 适配 | `vm`、`guest_jni`、`nativevm` | Android UI、MCP、contract |
| L5 | `framework/` | 生命周期、measure/layout/traversal、Canvas/draw pipeline | `vm`、builtins API、hostbridge、`render_contract` | `bridge/`、`contract/`、Android host Java |
| L6 | `bridge/presenter/` | Guest 树 -> pure DTO、实现 render-output、frame publish DTO | `vm`、builtins API、`render_contract`、`bridge/protocol`、`apk_resources` | framework 实现、Host JNI、Java 网络/MCP |
| L7 | `runtime_session/` | 当前 APK、VM、heap、Guest runtime state、session lifecycle、输入端口、frame 拉取 | 所有下层公开 API | Host JNI 注册、MCP HTTP、Activity |
| L8 | `diagnostics/` | device exam、crash/progress、JNI trace、诊断副作用 | `runtime_session` 公开 API、VM 诊断 API | contract 私有静态状态、UI、MCP |
| L9 | `contract/` | Host JNI 注册、参数转换、RuntimeSession 与 host service 薄适配 | `runtime_session`、hostbridge、diagnostics | 业务 semantic 实现、Activity/UI 具体类型 |

表中“L0～L9”是依赖层，不是要求每个目录都单独生成动态库。只对真实需要强制隔离
的边界建立 static/interface target。

默认依赖方向是 framework -> builtins。若后续确实出现 builtins 回调 framework
的具体需求，再添加一个有唯一职责的命名 port；不预留通用 `view_pipeline` 接口。

builtins 对其它模块只暴露窄 `api.h`：

- 类注册入口放在 `builtins/contracts/registrar.h`；
- framework 只能 include 所需的 `builtins/android/*/api.h`；
- runtime_session 只能 include registrar 与明确的 api 头；
- domain 内部 helper 使用 `*_internal.h`，禁止跨 domain 或跨层 include；
- `RegisterFrameworkBuiltins` 的聚合实现仍是 builtins 内部细节，不能成为新的
  include-all 公共头。

最容易重叠的 Android/framework 边界按以下规则划分：

| 问题 | 归属模块 | 判定规则 |
| --- | --- | --- |
| `Activity.onCreate/onStart/...` 方法语义、对象字段、listener 回调 | `builtins/android/app` | 这是 Guest Java 可观察 API |
| Application/Provider/Activity 阶段顺序、失败即停、phase 记录 | `framework/lifecycle` | 这是跨对象编排 |
| `View.measure/layout/draw` 等方法的 guest 可调用入口 | `builtins/android/view` | 保留精确方法签名和可覆写语义 |
| `performTraversals`、全局 measure/layout/draw 顺序 | `framework/view` | 这是跨 View 管线 |
| Canvas、绘制命令和位图语义 | `framework/draw` | 这是绘制执行模型 |
| Host View 树快照、点击/文本/Seek 等 UI 回灌 | `bridge` + `runtime_session` | 这是 Host/Guest 边界的进程间状态 |
| ARSC/AXML/zip 字节解析 | `apk_resources` | 只输出纯值，不创建 Guest 对象 |
| Resources/Theme/Drawable Guest 对象和 Java API | `builtins/android/resources` | 通过 `apk_resources` 获取字节 |
| Notification/Toast/Popup/Sensor 请求值 | `hostbridge` | 只传纯值；Guest 类在 `builtins/android` |
| 活跃 APK、VM、Heap 的创建和销毁 | `runtime_session` | 这是进程级运行生命周期 |

### 4.3 推荐 C++ 目录

```text
app/src/main/cpp/
  model/
    object_model.h
    object_model.cc
    class_model.h
    object_access.h
    loader_model.h
    resource_types.h
  dex/
  memory/
  coroutine/
    scheduler_ops.h
  classpath/
    loader_registry.h
    loader_registry.cc
  vm/
    runtime_state.h
    runtime_state.cc
    diagnostics_api.h
    virtual_invoke.h
    virtual_invoke.cc
    class_linker.*
    interpreter.*
    exception.*
    gc.*
    intern_table.*
    lib_object_factory.*
  guest_jni/
    native_method_port.h
    env/
    handles/
    reflection/
  nativevm/
    cpu/
    address_space/
    elf/
    bionic/
      memory.cc
      string.cc
      stdio.cc
      pthread.cc
      dl.cc
      filesystem.cc
      stat.cc
      socket.cc
      system.cc
    guest_thread/
  native_binding/
    native_manager.*
    guest_jni_bridge.*
    trampoline.*
  apk_resources/
    apk/
      session_reader.*
      manifest.*
    resources/
      arsc.*
      axml.*
      zip.*
  builtins/
    contracts/
      registrar.h
    registry/
      framework_registrar.*
      java_registrar.*
    java/
      api.h
      string.cc
      reflect.cc
      io.cc
      unsafe.cc
      thread.cc
      system.cc
      classloader.cc
      reference.cc
      exceptions.cc
    android/
      app/
        api.h
        activity.cc
        application.cc
        provider.cc
        fragment.cc
      content/
        context.cc
        content_resolver.cc
        package_manager.cc
        storage.cc
      resources/
        api.h
        resources.cc
        theme.cc
        xml.cc
        drawable.cc
      view/
        api.h
        view.cc
        view_group.cc
        listeners.cc
        popup.cc
      widget/
        text.cc
        controls.cc
        adapter_views.cc
      os/
        looper.cc
        handler.cc
        process.cc
        system_clock.cc
        os_api.cc
      graphics/
        font.cc
        path.cc
      net/
      media/
      sensor/
      notification/
  framework/
    lifecycle/
    view/
      measure.cc
      layout.cc
      traversal.cc
    draw/
      canvas.cc
      text.cc
      bitmap.cc
  bridge/
    protocol/
      ui_model.h
      ui_codec.*
      binary_codec.*
    presenter/
      view_snapshot_builder.cc
      protocol_draw_sink.cc
  hostbridge/
    core/
      bounded_mailbox.h
      binary_codec.*
    notification/
    toast/
    popup/
    tls/
    sensor/
    font/
    skia/
  render_contract/
    draw_model.h
    render_output.h
  runtime_session/
    runtime_factory.*
    runtime_context.*
    runtime_session.*
    session_input_port.*
    frame_publisher.*
    progress_sink.h
  contract/
    host_jni/
      native_method_registry.*
      runtime_session_jni.*
      host_services_jni.*
      ui_input_jni.*
      diagnostics_jni.*
  diagnostics/
    device_exam/
    crash/
    progress/
  tests/
```

不需要让每个目录都变成独立动态库。目录表示职责，CMake target 只表达需要
强制隔离或独立链接的边界。

关键修正：

- 原 `foundation/virtual_invoke.h` 会错误地把执行依赖放入底层，现移到 `vm/`；
- 原 `foundation/guest_runtime_state.h` 属于 VM 生命周期，现为
  `vm/runtime_state.h`；
- 原 `session/loader` 与 `ClassLinker` 互相依赖，现拆为 `classpath/`；
- `scheduler.cc` 目前反向 include `core/builtins.h`；目标把 `GuestSchedOps` 移到
  `coroutine/scheduler_ops.h`，由 VM/builtins 实现并注入；
- 原 `session/apk/resources` 只做字节和格式解析，现为独立的
  `apk_resources/`；
- `native_manager` 和 Guest JNI/native-machine 适配从通用 Guest JNI 中拆为
  `native_binding/`；
- `JNIEnvExt` 不再按值持有 `NativeManager`；它只依赖
  `guest_jni/native_method_port.h`，实现由 `native_binding` 注入；
- `ui_bridge_jni.cc` 是宿主 JNI adapter，不属于 presenter，现移到
  `contract/host_jni/`；
- `DrawSink/RenderOutput` 的纯 DTO/接口位于 `render_contract`，framework 产生
  绘制数据、presenter 实现输出接口；framework 不再反向 include bridge。
- `hostbridge/tls`、`hostbridge/font`、`hostbridge/skia` 只承载纯请求/应答和
  host worker 通道；Guest intrinsic 适配分别留在 `builtins/java/net`、
  `builtins/android/graphics/font` 和 `builtins/android/graphics/path`。

命名空间应和模块一致，避免继续把所有实现都放进 `dexvm::runtime`：

- `model` -> `dexvm::model`
- `vm`、`classpath`、`guest_jni` -> `dexvm::vm`、`dexvm::classpath`、`dexvm::jni`
- `nativevm`、`native_binding` -> `dexvm::nativevm`、`dexvm::native_binding`
- `apk_resources` -> `dexvm::apk`、`dexvm::resources`
- `builtins` -> `dexvm::builtins::java`、`dexvm::builtins::android`
- `render_contract` -> `dexvm::render`
- `framework`、`bridge` -> 保留 `dexvm::framework`、`dexvm::bridge`
- `hostbridge` -> `dexvm::hostbridge`
- `runtime_session` -> `dexvm::session`
- `contract`、`diagnostics` -> `dexvm::contract`、`dexvm::diagnostics`

迁移时先提供窄转发头/别名减少一次性改名量，但稳定后必须删除旧路径，不能长期
保留两套 namespace 和两套 include。

### 4.4 推荐宿主 Java 目录

```text
app/src/main/java/com/dexvm/host/
  HostApplication.java
  MainActivity.java
  bootstrap/
    HostAppServices.java
  contract/
    NativeBridge.java
  shell/
    HostShell.java
    DesktopScreen.java
    RunningScreen.java
    ApkGridAdapter.java
  catalog/
    ApkCatalog.java
    ApkDescriptor.java
    ApkImporter.java
  session/
    GuestSessionCoordinator.java
    GuestSessionState.java
    GuestSurfaceHost.java
    PopupAnchorResolver.java
    GuestInputAdapter.java
    RuntimeAssetInstaller.java
    api/
      GuestSessionGateway.java
      GuestSessionStatus.java
      UiNodeSnapshot.java
  uibridge/
    UiBridgeMaterializer.java
    UiInputPort.java
    ViewTreeBuilder.java
    UiPatchApplier.java
    protocol/
      UiBridgeProtocol.java
      UiBridgeModels.java
      UiBridgeEnvelopeParser.java
    hostview/
      UiBridgeViewFactory.java
      UiBridgeHostLayouts.java
      HostListView.java
      HostGridView.java
      HostRecyclerView.java
      HostViewPager2.java
      HostSpinner.java
      HostStackView.java
      HostRadioGroup.java
      HostGridLayout.java
      HostGuestCanvasDrawable.java
      HostRoundedDrawable.java
    resource/
      ApkDrawableLoader.java
      UiBridgeMediaResolver.java
    binding/
      ViewPropertyBinder.java
      TextBinder.java
      ImageBinder.java
      ContainerBinder.java
      ControlBinder.java
      AdapterBinder.java
      MediaBinder.java
    interaction/
      ClickBackflow.java
      TextBackflow.java
      RangeBackflow.java
      DrawerBackflow.java
      PickerBackflow.java
    overlay/
      OverlayController.java
  mcp/
    api/
      McpEndpoint.java
    server/
      McpServerService.java
      McpHttpServer.java
      McpJsonRpcRouter.java
      McpToolRegistry.java
      McpToolCatalog.java
      McpAppService.java
      McpVmGateway.java
      McpArgs.java
    client/
      McpImportClient.java
  hostbridge/
    BridgePump.java
    BridgeBufferReader.java
    ToastBridge.java
    NotificationBridge.java
    PopupMenuBridge.java
    TlsBridge.java
    SensorBridge.java
    FontBridge.java
    SkiaPathBridge.java
    HostServiceSnapshot.java
  diagnostics/
    DiagnosticsRunner.java
```

`MainActivity` 最终只负责：

- Android Activity 生命周期；
- intent 路由；
- 绑定 `HostShell`；
- attach/detach `GuestSurfaceHost`，不创建或销毁 VM 会话状态；
- 把用户动作转给 app-scoped `GuestSessionCoordinator`。

宿主 Java 依赖规则：

| 模块 | 职责 | 允许依赖 | 禁止依赖 |
| --- | --- | --- | --- |
| `HostApplication` | 进程级组合根，创建并持有 catalog、session coordinator 及 MCP 所需依赖；Android 框架自行创建 Service | 所有 Java 模块的公开构造入口 | UI 控件树、Activity 实例 |
| `bootstrap/` | `HostAppServices` 只读接口，向 Activity/Service 暴露 catalog、coordinator 与只读 session gateway | `catalog`、`session` 公开类型 | 具体 HostApplication 实现、MCP server、UI |
| `contract/` | 唯一 Host JNI facade：native 方法声明与纯值入口 | Java primitive/byte[]/String | catalog、session、UI、MCP 业务 |
| `shell/` | Activity 内可见 UI：桌面、运行页、日志、应用网格 | `bootstrap`、catalog immutable DTO、session 展示状态、`mcp/client.McpImportClient` | `mcp/server` 业务、native static state、`UiBridgeMaterializer` 内部表 |
| `catalog/` | APK 文件目录、不可变 descriptor、导入/替换/删除存储 | Android Context、filesystem | Activity、MCP router、UI materializer |
| `session/` | app-scoped 会话协调、Activity surface attach/detach、frame/progress pump、输入 adapter、只读 session API | `uibridge`、`hostbridge`、`contract`、`catalog` | `McpHttpServer`、`MainActivity` 具体 UI 控件 |
| `uibridge/` | pure parsed node/patch -> Host View，widget binding、interaction port 调用 | Android View API、`UiInputPort`、resource loader | `session` 实现、MCP、Activity 字段 |
| `mcp/api/` | endpoint path/port 等共享纯常量与值模型 | Java 标准库 | server/client 实现 |
| `mcp/server/` | HTTP/JSON-RPC、工具 schema/registry、catalog 与 session gateway | `bootstrap.HostAppServices`、`catalog`、`session.api.GuestSessionGateway`、`session.api.*`、hostbridge diagnostics | `GuestSessionCoordinator` 内部、`UiBridgeMaterializer` 内部、`MainActivity` |
| `mcp/client/` | 本地 MCP APK 上传与 install 调用 | `catalog.ImportResult`、`mcp/api.McpEndpoint` | `mcp/server` 实现、session、UI 控件、Activity |
| `hostbridge/` | 宿主真服务消费：notification/toast/popup/TLS/sensor/font/Skia，以及 host service snapshot 输入 | Android platform APIs、`contract` 纯值通道 | `session`、`uibridge`、MCP |
| `diagnostics/` | 设备诊断、host snapshot、结果输出 | catalog、session 公开 gateway、hostbridge、`NativeBridge` 诊断入口 | UI 控件树、MCP router |

宿主依赖关系：

```text
HostApplication
  |-- creates ApkCatalog
  |-- creates GuestSessionCoordinator
  `-- starts McpServerService

MainActivity --> HostAppServices <-- McpServerService
                       |
                       +--> ApkCatalog
                       +--> GuestSessionCoordinator (Activity/surface)
                       `--> GuestSessionGateway <-- McpVmGateway

MainActivity --> GuestSurfaceHost --> GuestSessionCoordinator.attachSurface
GuestSessionCoordinator --implements--> GuestSessionGateway

GuestSessionCoordinator --> UiBridgeMaterializer --> UiInputPort
GuestSessionCoordinator --> GuestInputAdapter --implements--> UiInputPort

McpImportClient --> mcp/api.McpEndpoint --> McpHttpServer
                                               |
                                           McpAppService --> ApkCatalog
```

图中没有任何 MCP 实现指向 `MainActivity`；Activity 和 Service 只共享
`HostAppServices` 提供的 app-scoped 依赖。

Java package 提升为子包后，现有 package-private 访问会失效。目标规则是：

- 每个模块只把 facade、DTO、接口和值类型设为 `public`；
- binder、adapter、args、内部 registry 保持 package-private；
- 跨子包只允许访问明确公共 API，不能通过提升全部成员为 `public` 绕过模块边界；
- `HostAppServices`、`GuestSessionGateway`、`GuestSessionStatus`、`UiNodeSnapshot`、
  `UiInputPort`、`McpEndpoint` 是少量跨模块公共类型；
- `MainActivity` 不能访问 `uibridge`、`mcp/server`、`hostbridge` 的内部类型。

生命周期规则：

1. `GuestSessionCoordinator` 归 Application/进程组合根所有，不能归 Activity 所有；
2. `GuestSurfaceHost` 才绑定 Activity 的 View 树，Activity 重建时只替换 surface；
3. `McpVmGateway` 通过 main-thread executor 调用 coordinator，不持有
   `WeakReference<MainActivity>`；其编译依赖是 `GuestSessionGateway`，不是具体
   coordinator；
4. `PopupAnchorResolver` 作为 coordinator 中可替换的 session 级端口，不能在静态字段
   永久保留旧 materializer；
5. `UiBridgeMaterializer` 通过 `UiInputPort` 回灌，不直接调用散落的
   `NativeBridge.nativeDispatch*`；
6. `GuestInputAdapter` 实现 `UiInputPort`，由 coordinator 注入 materializer。
7. HostApplication 启动 `McpServerService` 并注入 app-scoped 依赖；
   `McpImportClient` 只通过 `mcp/api` 访问已启动的 server，不直接依赖或启动它。
8. MainActivity 与 McpServerService 通过 `HostAppServices` 读取同一套依赖，不直接
   cast 到具体 HostApplication 类。
9. TLS、字体、Skia、Notification、Toast、Sensor、PopupMenu 等进程级 host worker
   的所有权归 HostApplication，Activity 不启动后台线程；触发时点保持现状：
   TLS/font/Skia 在 app 初始化，notification/toast/sensor/popup 在 session 入口；
10. Popup resolver、UI 输入目标和 surface 等 session 绑定能力由
    GuestSessionCoordinator 在 session 创建/销毁时管理；
11. Activity 重建只替换 GuestSurfaceHost，不重启任何 host worker 或 VM。

frame poll 和 progress poll 先作为 `GuestSessionCoordinator` 的私有方法保留，
不为了拆分而创建两个只有十余行生命周期的类；只有轮询职责继续增长时才拆出。

### 4.5 VM 与状态所有权

目标原则：

1. `vm/runtime_state.h` 中的 `GuestVmState` 成为所有 Guest Heap 指针侧表的唯一所有者；
2. `VMState` 析构时清空 `GuestVmState`，不再依赖多个手工 reset 函数；
3. 需要 `VMState&` 的 API 显式接收 state，禁止通过无状态全局函数访问 Guest 对象；
4. 跨线程 host worker 不能直接持有 Guest 对象，只持有纯值请求/应答；
5. 测试可以观察或注入 state，但不能依赖进程级隐式单例。

建议领域：

```text
GuestVmState
  services/
    local_services
    content_resolver
    package_manager
    application_info
  resources/
    context_resources
    resources_by_apk
    provider_registry
    drawable_resources
    app_theme
  view/
    view_properties
    focus
    listeners
    overlays
    popups
    animations
    view_tree_observers
  window/
    callbacks
    decor_by_window
    content_by_window
  activity/
    fragment_managers
    fragments
    transactions
    added_content_views
    layout_inflaters
  messaging/
    loopers
    thread_looper
    message_pool
  sessions/
    intent_filters
    component_callbacks
```

这是所有权分组，不要求全部做成复杂类。可以使用小 struct 内聚字段，但禁止继续
新增顶层 `g_*` Guest 指针表。

状态所有权矩阵：

| 状态 | 唯一所有者 | 生命周期 |
| --- | --- | --- |
| Heap、InternTable、ClassLinker、`VMState/GuestVmState` | C++ `RuntimeContext` | 一次 Guest RuntimeSession |
| VM trace 配置、当前方法 profiler、run budget | C++ `RuntimeContext` | 一次 Guest RuntimeSession |
| `LoaderRegistry`、dex 归属和 DexCache | ClassLinker/RuntimeContext | 与 Heap 同步 |
| APK/manifest/ARSC/AXML 已解析对象 | RuntimeContext 或 APK resource cache | 不得持有 Guest 指针 |
| Guest View -> draw-command registry | `GuestVmState` | 与 Guest Heap 同生命周期 |
| `ViewTreeMirror`、revision、baseline snapshot | 每 session 的 presenter 实例 | 由 RuntimeSession 创建和销毁 |
| first-frame、last/full envelope、输入单槽 | C++ RuntimeSession | session 创建到销毁 |
| 运行进度日志、最近错误快照 | C++ RuntimeSession | session 创建到销毁，供 JNI/MCP 只读 |
| host service mailbox 和 in-flight host request | 对应 hostbridge service | 进程级纯值；不持有 Guest 指针，当前容量/顺序/残留行为冻结 |
| Host View 树、materializer、surface、popup anchor | Java `GuestSessionCoordinator`/`GuestSurfaceHost` | Activity surface attach/detach，coordinator 不归 Activity |
| device exam/crash/progress 临时数据 | diagnostics 运行上下文 | 单次诊断调用 |

同一状态不得同时在全局变量和 RuntimeContext 各存一份；迁移期间也必须只有一个
读取源，避免短暂的双写状态。

### 4.6 对象访问与虚调用统一

建议建立两个最小基础设施，不再增加新的调用封装层：

```text
model/object_access.h
  FindInstanceField
  FindStaticField
  ReadRef/WriteRef
  ReadInt/WriteInt
  ReadFloat/WriteFloat
  ReadLong/WriteLong
  ArrayReadRef/ArrayWriteRef

vm/virtual_invoke.h
  InvokeVirtualByName(...)
```

必须把现有差异参数化，而不是改变语义：

- null receiver 是否抛 NPE；
- missing method 是返回成功、返回失败还是抛 `NoSuchMethodError`；
- 是否吞掉已产生的异常；
- 是否需要返回值；
- 查找接口实现还是普通签名。

验收标准是每个旧调用点映射到一个显式 policy，而非条件分支继续复制。

### 4.7 Framework builtins 注册拆分

`RegisterFrameworkBuiltins` 最终只保留顺序编排和清单断言：

```text
RegisterFrameworkBuiltins(linker)
  ResetFrameworkDomainState(...)
  BuildCoreRoots(...)
  RegisterApplicationDomain(...)
  RegisterContentDomain(...)
  RegisterResourcesDomain(...)
  RegisterViewDomain(...)
  RegisterWidgetDomain(...)
  RegisterOsDomain(...)
  RegisterMediaDomain(...)
  RegisterGraphicsDomain(...)
  RegisterNetworkDomain(...)
  RegisterFragmentDomain(...)
  FinalizeBuiltinClasses(...)
```

每个 domain 页面负责该类族的字段、方法、常量、依赖类。各 domain 通过
窄 `FrameworkRegistrar` 值对象登记，不能再次共享 include-all 头。

`builtins/android` 负责基础类/方法注册，`framework` 负责 render/traversal 注册，
两者的调用顺序由 `runtime_session` 固定编排。builtins registrar 不得直接调用
framework registrar，避免编译期反向依赖。

### 4.8 Native VM 外部符号分派拆分

`HandleExternal` 保留为短分派器：

```text
HandleExternal(token, cpu, error)
  Resolve symbol/logical name
  DispatchLibcMemory(...)
  DispatchLibcString(...)
  DispatchLibcStdio(...)
  DispatchPthread(...)
  DispatchDynamicLoader(...)
  DispatchFilesystem(...)
  DispatchSocket(...)
  DispatchSystem(...)
  external_fallback
```

每个子域只接受 `GuestExternalCall` 之类的调用上下文，避免再次把 `A64Cpu`、
宿主路径映射、文件句柄表和 fallback 逻辑全塞回一个大函数。

分派表按最终实现需要决定是否引入；无论是否引入，都必须测量对启动和高频 native
调用的性能影响，不能把“架构整洁”变成未经测量的回归。

### 4.9 UI bridge 边界

拆成三个明确层：

1. **pure protocol**：envelope、node、prop、draw、patch 的 DTO 和 codec；
2. **guest presenter**：从 Guest View 树构建纯 DTO；
3. **host materializer**：Java 把纯 DTO 物化为 Host View。

目标是：

- C++ protocol 不再 include `core/vm_types.h`；
- framework 只通过 `render_contract/render_output.h` 输出，presenter 实现该接口并
  负责 protocol DTO/codec；
- framework 不再 include bridge input/protocol 头；
- contract 通过 `runtime_session::SessionInputPort` 入队，不直接认识 presenter；
- Java materializer 不再依赖 Activity 内部字段，只依赖 `Context`、APK 路径和
  `UiInputPort`。

`ViewTreeMirror`、revision 和上一棵 UI 树属于每 session 的 presenter 实例；
first-frame conditions、last/full envelope 和输入单槽状态属于 `runtime_session`。
这些状态都不能继续作为 bridge TU 的全局变量。protocol codec 必须无状态；
presenter 缓存生命周期由 RuntimeSession 管理。

### 4.10 RuntimeSession 接口

`runtime_session` 是 contract 与 diagnostics 之间唯一允许的状态边界：

```text
RuntimeContext
  owns VMState / Heap / InternTable / ClassLinker
  owns APK session / loader registry / native binding

RuntimeSession
  owns RuntimeContext
  Start(RuntimeLaunchRequest)
  RequestStop()
  PollPresentationEvents(max_events)
  EnqueueInput(SessionInputEvent)
  SnapshotStatus()
  ProgressSnapshot()
  FirstFullViewEnvelope()

RuntimeFactory
  Create(RuntimeLaunchRequest) -> RuntimeSession
```

约束：

- `RuntimeLaunchRequest` 只包含路径、窗口尺寸、trace 配置等纯值；
- `SessionInputEvent` 是显式 variant/value，不使用十多个并列 pending 字段；
- `PollPresentationEvents` 返回纯 bytes/value，不返回 `VObject*`；
- status snapshot 是 typed value，contract/MCP 的 JSON 只是其序列化结果；
- 运行进度日志由 RuntimeSession 写入和截断，contract 只读取，不再持有静态
  `g_progress_log`；
- diagnostics 通过 `RuntimeFactory` 创建自己的诊断运行上下文，或使用
  RuntimeSession 的明确诊断入口，不能 include contract 的 `.inc`；
- diagnostics 写入 progress 时必须使用 RuntimeSession 注入的 narrow sink，不能直接
  改写 contract 静态日志；
- `RuntimeContext` 唯一拥有 VM、Heap、ClassLinker、APK Session、loader 和
  native binding；`RuntimeSession` 负责其生命周期和事件门面；
- `RuntimeSession` 不负责 JNI 参数解码、HTTP 或 Android Activity。

### 4.11 Host MCP 边界

`McpHttpServer` 只处理 HTTP 编解码和请求分发；工具执行进入：

- `mcp/api.McpEndpoint`：唯一 server 地址/path 常量；
- `McpAppService`：安装/替换/卸载/pull；
- `McpVmGateway`：状态、截图、UI dump、输入、等待；
- `McpToolRegistry`：工具注册和执行映射；
- `McpToolCatalog`：schema；
- `McpJsonRpcRouter`：JSON-RPC method 路由；
- `McpArgs`：一次性的严格参数读取。
- `McpImportClient`：只调用本地 MCP endpoint 的 UI 导入客户端。

`McpVmAutomation` 中重复的 device/session JSON 组装，以及
`McpHttpServer.deviceInfo()` 的 fallback 形状，应抽为一个 typed status snapshot
再统一序列化，避免协议字段漂移。

MCP 层只能依赖 `GuestSessionCoordinator` 的公开 gateway 和 `ApkCatalog`；不得继续
通过 `McpVmController` 的 `WeakReference<MainActivity>` 或 Activity 的 `mcp*()`
方法读取内部字段。需要 UI 根、materializer 或截图时，由 coordinator 在主线程执行
并返回纯结果对象。

### 4.12 CMake target 收敛

建议目标依赖：

```text
dexvm_model              STATIC: object/class/value/loader/resource model
dexvm_vm                 model + dex + memory + coroutine + classpath + VM + guest_jni
dexvm_nativevm            Guest CPU / ELF / address space / syscall
dexvm_native_binding      VM JNI <-> Guest native machine
dexvm_apk_resources       APK / manifest / ARSC / AXML / zip
dexvm_hostbridge          pure host values + bounded mailbox + codec
dexvm_builtins            Java/Android builtins + registrar
dexvm_render_contract     pure render DTO + RenderOutput interface
dexvm_framework           lifecycle + traversal + draw
dexvm_bridge_protocol     pure UI protocol codec
dexvm_bridge_presenter    Guest snapshot/draw -> protocol
dexvm_runtime_session     active APK + VM + heap + lifecycle + input/frame channels
dexvm_diagnostics         device exam / crash / progress
dexvm_contract            host JNI registration + thin adapters
dexvm                     final shared library
```

推荐依赖方向：

```text
dexvm_vm               -> model, dex, memory, coroutine, classpath
dexvm_native_binding   -> dexvm_vm, dexvm_nativevm
dexvm_apk_resources    -> model
dexvm_builtins         -> dexvm_vm, dexvm_apk_resources, dexvm_hostbridge
dexvm_render_contract  -> standard library only
dexvm_framework        -> dexvm_vm, dexvm_builtins, dexvm_hostbridge, dexvm_render_contract
dexvm_bridge_protocol  -> dexvm_render_contract
dexvm_bridge_presenter -> dexvm_vm, dexvm_builtins, dexvm_bridge_protocol, dexvm_apk_resources, dexvm_render_contract
dexvm_runtime_session  -> dexvm_vm, dexvm_native_binding, dexvm_apk_resources, dexvm_builtins, dexvm_framework, dexvm_bridge_presenter
dexvm_diagnostics      -> dexvm_runtime_session, dexvm_vm
dexvm_contract         -> dexvm_runtime_session, dexvm_diagnostics, dexvm_hostbridge
dexvm                  -> contract and all private implementation targets
```

`dexvm_vm` 内部继续按 model/dex/memory/coroutine/classpath/vm/guest_jni 目录约束，
不要求为每个小目录创建 static library。`bridge_protocol` 必须没有 VM/framework
依赖；`framework` 必须没有 bridge 依赖；`runtime_session` 必须没有 host JNI 依赖。

最终仍只暴露一个 `libdexvm.so`。静态实现库是否合并可以按构建性能决定；
依赖方向必须通过头文件和测试检查，而不是依赖链接器兜底。

### 4.13 模块边界验收

边界不是搬完目录就完成，必须用自动检查固定：

| 规则 | 检查 |
| --- | --- |
| model 不依赖实现 | `model/**` 不得 include `vm/`、`builtins/`、`framework/`、`bridge/`、`contract/` |
| protocol 纯净化 | `bridge/protocol/**` 只能依赖标准库和 `render_contract`，不得 include model/VM/framework/JNI |
| framework 不依赖 bridge | `framework/**` 不得 include `bridge/`；只依赖 `render_contract` |
| builtins 不依赖 framework 实现 | `builtins/**` 不得 include `framework/**`；确有回调时再引入具名 port |
| builtins 公共面受限 | 跨模块只能 include `builtins/**/api.h` 或 `builtins/contracts/registrar.h`，不得 include domain internal 头 |
| Guest JNI 不依赖 native machine | `guest_jni/**` 不得 include `native_binding/**` 或 `nativevm/**` |
| nativevm 不依赖 Guest VM | `nativevm/**` 不得 include `model/`、`vm/`、`builtins/` |
| runtime session 不依赖 host JNI | `runtime_session/**` 不得 include `contract/**` 或 `guest_jni/**` |
| diagnostics 不读 contract 私有状态 | `diagnostics/**` 只能通过 `runtime_session` 公开 API 和 VM 公开诊断 API 工作 |
| 禁止跨模块源码拼接 | 生产模块不得通过 `.inc` 读取另一层的私有静态状态或函数局部变量 |
| 公共头自包含 | 每个公开 header 可单独编译；不得依赖调用方预先 include 其它头 |
| target 无环 | CMake target 依赖图必须 DAG；静态链接成功不能作为依赖合法的证明 |
| Java 可见性 | 跨子包引用只能命中模块 facade/DTO/接口；内部类型保持 package-private |

建议使用一个仓库内边界检查脚本，在 `assembleDebug` 之外独立运行。一次性变更
最终必须得到空白名单；实施过程中允许临时白名单，但不得作为最终交付。

## 5. 准备删除、合并或替换的内容

### 5.1 可直接删除

| 内容 | 位置 | 删除理由 |
| --- | --- | --- |
| `nativeRunFixture` Java 声明、C++ 实现、注册项 | `NativeBridge.java:79`、`runtime_contract.cpp:267/1002` | 全仓库无调用方 |
| `nativeRunApkLifecycle` Java 声明、wrapper、注册项 | `NativeBridge.java:82`、`runtime_contract.cpp:644/1004` | 全仓库无调用方；保留 session 使用的共享实现，并清理仅该 wrapper 可达的 `keep_alive=false` 分支 |
| 旧 viewId 点击 JNI 面和 session 入队状态 | `NativeBridge.java:130`、`ui_bridge_jni.cc:58`、`runtime_contract.cpp:1049` | Host 已使用 objectId 路径；删除该 JNI 后，`DexVmSessionEnqueueClick` 和单一 `pending_click` 入队链失去调用方；测试仍使用的 `InjectGuestClick` 保留 |
| `MainActivity.replaceGuestRoot`、`attachGuestRootScaled` | `MainActivity.java:1203/1213` | 两个纯转发方法，最终都只调用 `addScaledSurface` |
| `UiBridgeMaterializer.Result.patch/nodeCount/drawCommands` 对外字段 | `UiBridgeMaterializer.java:185` | 外部只读取 `root`；统计值可在 `apply` 内作为局部变量传给诊断 |
| 无效注册局部量 `pctor` | `framework_builtins.cc` 注册入口 | 只有声明和空 `(void)`，不参与任何注册；`prot/pub_final` 仍有真实调用，必须保留 |
| Controller 中已结束调查的无条件日志特判 | `interpreter.cc`、`builtins_reflect.cc`、`builtins_system.cc`、`exception.cc` 等 | 不改变数值语义；相关 `DexVmAnno/DexVmNet/DexVmService/DexVmQuery` 标签无测试依赖 |
| 已证明无测试依赖的 TEMP 注释和纯日志块 | 多个生产文件 | 删除调查叙述和临时日志；保留带业务行为的条件、值和兼容路径 |

“纯日志特判”删除前仍需逐个确认：

- 不包含会改变 pending exception 的逻辑；
- 不调用可能产生副作用的 guest API；
- 不承担 counter/reset 语义；
- 日志标签未被 `tools/`、`target-app/` 或设备脚本断言。

### 5.2 提取后删除的重复实现

| 重复模式 | 当前分布 | 目标 |
| --- | --- | --- |
| `CallVirtual` 近似实现 | framework builtins、render、unsafe、fragment、lifecycle、classloader | 一个 `InvokeVirtualByName`，显式 policy 表达差异 |
| `FindInstanceField` | 6 个生产位置 | 一个对象访问 API |
| Ref/Int/Float/Array 槽读写 | framework builtins、render、lifecycle、protocol、unsafe、net | 一套布局安全的 `ObjectAccess` |
| pending exception 诊断 | 三个 looper pump 函数 | 一个消费 pending exception 并格式化诊断的方法 |
| MCP `stringArg` | `McpHttpServer`、`McpAppService` | `McpArgs.stringArg` |
| device/session status JSON 默认形状 | `McpVmAutomation`、`McpHttpServer.deviceInfo` | 一个 status snapshot 和唯一序列化入口 |
| `McpVmController` 的 Activity weak-reference 中转 | `McpVmController`、`McpVmAutomation` | app-scoped `GuestSessionCoordinator` + main-thread gateway |
| Materializer 根替换路径 | `applySessionEnvelope`、`attachBridgeIfAvailable` | 一个 `presentMaterializedRoot` 流程 |
| `DexVmSessionEnqueue*` 手写 extern 声明 | `ui_bridge_jni.cc` | 显式 `SessionInputPort` 头 |

### 5.3 必须先拆分、不能直接删除

| 内容 | 处理方式 |
| --- | --- |
| `device_exam_support.inc` | 合并为独立 `diagnostics/device_exam/device_exam.cc`，不再是 contract 的 TU 拼接 |
| `exam_entrypoints.inc` | 由 `device_exam_api.h` 暴露显式 `RunDeviceExam`，contract 只转换 JNI 参数与返回值 |
| `RegisterFrameworkBuiltins` 的注册内容 | 按 domain 拆分，逐类保序，不删除 API |
| `HandleExternal` 分支 | 按 libc/pthread/dl/filesystem/socket/system 拆分 |
| `ExecuteFrame` opcode switch | 按 opcode family 拆 helper，保留统一 dispatch 和优化等级 |
| `UiBridgeMaterializer.applyProps` | 按 TextView/Image/Container/Control/Adapter/Media 拆 binder |
| `GuestVmState` 之外的全局 Guest 表 | 先迁 state，调用方全部完成后删除 reset 和旧全局 |
| `api_stubs.inc` | 属于兼容 fallback，未经精确签名替代不得删除 |
| `builtins_classloader.cc` 的 `DumpDexBytes` | 有真实落盘副作用；先核对诊断工具依赖，再删除或迁入显式诊断端口 |
| `tls_bridge.cc` 的 `x-app-za` 注入 | 当前功能性兼容 seam；行为冻结期间保留，未来移除需独立业务变更 |
| `DebugDialogProbe*` | device exam 仍使用；随 diagnostics 隔离，不能按普通 dead code 删除 |

### 5.4 明确不删除

| 内容 | 原因 |
| --- | --- |
| `runtime-libs` 中暂未命中的 API | Guest boot classpath 公开兼容面 |
| `target-app` 反射/协议调用面 | 静态引用检索不可靠 |
| `api_stubs.inc` | 保障第三方类初始化与精确签名 fallback |
| `DEXVM_CALL_DIAGNOSTICS` 可选构建 | 仍是已经提供的诊断能力；应隔离，不应在默认行为不变前删除 |
| `DexVmUiBridge` / `DexVmViewTree` 被测试断言的日志 | `tools/ui_bridge_tests.sh`、`tools/imported_apk_tests.sh` 等依赖 |
| `TlsBridge` 当前 1024 诊断预览上限 | 它限制日志中的请求/响应预览字节数；改回旧值会改变当前诊断输出，不是 TLS 超时 |
| `tls_bridge.cc` 的 `x-app-za` 功能特判 | 会改变 Guest 网络请求头；行为冻结期间不得按调试代码删除 |
| `builtins_classloader.cc` 的 DEX 落盘 | 会改变文件系统副作用；删除前必须确认没有离线诊断流程依赖 |
| `debug.dexvm.viewtree` 开关 | 设备脚本使用 |
| `nativeRunExam`、`nativeRunTlsSelfTest` | 当前诊断入口仍有调用 |
| `builtin_classes.def` 两次 include | 两次使用不同宏展开目的，不是普通重复 include |

## 6. 一次性重构执行方案

本次重构只交付一个完整结果，不设置阶段提交、阶段验收或逐阶段合并。行为基准
快照是正式修改前的只读检查，不是独立交付物；代码、目录、CMake、测试和文档在
同一个变更集中完成。

### 6.1 执行前基准快照

工作：

- 记录当前 commit、工作树 diff 和构建产物 hash；
- 运行 `assembleDebug`、`assembleRelease`、`lintDebug`；
- 运行 core、DEX、GC、JNI、nativevm、render、UI bridge、APK、MCP 设备测试；
- 保存首帧、点击、文本、Drawer、Spinner、Pager、Video、Popup、Screenshot 基线；
- 保存 `nativeRunExam`、TLS 自检和 UI bridge 日志断言基线；
- 记录 `x-app-za` 功能 seam 和 `DumpDexBytes` 落盘副作用的现状。

快照要求：

- 所有现有测试通过，或明确记录环境侧既有失败；
- lint 不增加错误/警告；
- 所有 JNI/UI/Bridge 线协议有可比对证据；
- 快照期间未修改源码。

### 6.2 一次性实施清单

以下工作是同一个变更集的完整内容，不拆成独立阶段或中途交付：

1. **模块骨架与构建边界**
   - 按 §4.3 建立 `model`、`classpath`、`guest_jni`、`native_binding`、
     `apk_resources`、`runtime_session`、`contract` 和 `diagnostics` 边界；
   - 一次性更新 source list、CMake target、namespace 和 include 路径；
   - Java 子包迁移同步收紧 public/package-private 可见性；
   - 删除 `core/` 混合容器中的对应职责，不保留旧目录与新目录双实现；
   - 同时接通 §4.13 的边界检查脚本，最终禁止反向 include。

2. **VM 基础能力**
   - 实现唯一的 `model/object_access` 和 `vm/virtual_invoke`；
   - 删除 framework builtins、render、unsafe、fragment、lifecycle、classloader 的
     重复兜底实现；
   - 把解释器拆成可读的 opcode family helper，但只保留一个执行循环；
   - 将 `GuestSchedOps` 移到 `coroutine/scheduler_ops`，消除 coroutine 对 builtins
     的反向依赖；
   - 保留 null/missing method/pending exception 的既有 policy 差异。

3. **状态所有权**
   - 把 View/Window/Activity/Looper/Resource/Session 的 Guest 侧表全部迁入
     `vm/runtime_state.h` 的 `GuestVmState`；
   - 删除手工 `g_*` 表、分散 reset 和跨会话指针；
   - protocol/frame/input/first-frame 状态由 `runtime_session` 持有；
   - host worker 只持有纯请求/应答，不持有 `VObject*`。

4. **Framework、Builtins 与 Native**
   - 把两个 include-all internal header 拆成 domain 窄头；
   - 将 `RegisterFrameworkBuiltins` 拆为 domain registrar；
   - 将 `HandleExternal` 拆为 libc/pthread/dl/filesystem/socket/system 子域；
   - 将 `NativeManager`、trampoline 和 Guest JNI/native-machine 适配迁入
     `native_binding`；
   - framework 通过 `render_contract/render_output.h` 输出，presenter 实现该接口；
   - APK/manifest/ARSC/AXML 只留在 `apk_resources`，Guest Java API 构建在
     `builtins/android/resources`。

5. **RuntimeSession、JNI 与诊断**
   - 用显式 `RuntimeSession` 替换 contract 的私有静态状态和 `.inc` 共享；
   - 宿主 JNI 只做注册、参数转换和错误边界；
   - diagnostics 通过 RuntimeSession/RuntimeFactory 工作；
   - UI 输入改为 typed `SessionInputEvent`，保留现有单槽覆盖语义；
   - 所有仍然存在的 JNI 名称、签名、返回文本保持一致；
   - 删除三个无调用 JNI 面及旧 viewId 点击入队链。

6. **Host UI、Session 与 MCP**
   - 增加 `HostApplication` 组合根和 app-scoped `GuestSessionCoordinator`；
   - 将 TLS/font/Skia/notification/toast/sensor/popup worker 生命周期收回
     HostApplication，保持现有触发时点；
   - Activity 只绑定 `GuestSurfaceHost`，MCP 只使用 `McpVmGateway`；
   - 删除 `McpVmController` 的 Activity weak-reference 中转；
   - materializer 一次拆成 property/text/image/container/control/adapter/media/
     interaction/overlay；
   - materializer 只通过 `UiInputPort` 回灌；
   - HTTP、JSON-RPC、tool registry、app service、VM gateway 和 MCP 参数读取一次分离；
   - 统一 device/session status snapshot；
   - 退出时统一清理媒体、listener、overlay、drawable、window 和 view map。

7. **冗余、死代码与文档**
   - 删除无调用 JNI、纯转发、无效局部量、重复 helper 和调试残留；
   - 功能性兼容 seam 和诊断副作用按 §5.3/§5.4 处理，不按普通日志误删；
   - 更新 README、架构文档、模块说明和测试入口；
   - 删除旧 include 路径、旧 namespace、旧目录和已失效注释。

### 6.3 一次性验收

只有在整个变更集完成后统一验收，不拆成阶段结论：

- 所有 Build、Static、Module boundary、VM、GC、JNI、native、framework、UI、APK、
  MCP、diagnostics 和 hygiene 检查全部通过；
- 所有现有测试通过，或与执行前基线的既有失败完全一致；
- JNI Java 声明、native registry 和 C++ 实现三方集合一致；
- UI magic/version/82 属性/8 类型、frame/input 语义和日志断言不变；
- 单个 C++ 源文件/函数和 Host Java 类的职责边界达到 §9.2；
- 旧模块、旧 namespace、旧 include 和旧双路径实现全部删除；
- 最终只产生唯一 `libdexvm.so` 公共入口；
- `git diff --check` 通过，工作树仅包含本次重构和用户既有改动。

## 7. 不可改变的行为契约

重构期间以下内容按冻结处理：

1. DEX opcode、类链接、类初始化、异常传播和 GC 根语义；
2. JNIEnv/JavaVM 调用、引用、异常和 native library 加载语义；
3. guest Thread、Carrier、Futex、signal 和 TLS 可观察行为；
4. builtin 类清单、注册顺序和 `api_stubs.inc` 精确签名 fallback；
5. APK manifest、Provider 顺序、Activity 生命周期和首帧 phase 顺序；
6. UI envelope magic `UIBR`、version 1、小端字段布局；
7. Java/C++ 两边 82 个属性 ID，包括保留空号 63；
8. 8 种 `PropValue` 类型编号；
9. full snapshot/patch 应用顺序和节点顺序；
10. Host 到 Guest 的输入回灌、回声抑制和单槽覆盖语义；
11. frame poll 200 ms、progress poll 400 ms；
12. three host bridge 的队列容量 128/128/64、满队列丢最旧、200 ms take 语义；
13. starting window 的生效阶段；
14. 逻辑视口比例和缩放；
15. `DexVmUiBridge`、`DexVmViewTree`、`DexVmProgress` 等被脚本依赖的日志；
16. MCP tools、JSON-RPC 字段和错误语义；
17. target-app intent/logcat 完成标记；
18. runtime-libs 已知兼容输入和不可编译基线。

## 8. 验证矩阵

| 层 | 必须验证 |
| --- | --- |
| Build | `:app:assembleDebug`、`:app:assembleRelease`、`:target-app:assembleDebug` |
| Static | `lintDebug`、unused 检查、duplicate include、include 方向检查、JNI 三方集合检查 |
| Module boundary | §4.13 的 include 禁止规则、CMake DAG、公共头自包含、禁止跨模块 `.inc` |
| DEX/VM | core、interpreter、classloader、generics、exceptions、API matrix |
| Memory/GC | gc、gc_auto、dirty-reference、ASAN |
| Coroutine/Thread | thread_wait、concurrency matrix、looper、handler |
| JNI | jni_smoke、jni_full、jni_deep、jni_shell、unsafe legacy |
| Native VM | nativevm、A64 decode/extended、ELF、TLS/IFUNC/SMC、pthread/futex/signal |
| Framework | resource、shared prefs、context file、lifecycle、provider info、URI |
| Render/UI | render、UI bridge、first frame、click、text、seek、rating、drawer、pager、video |
| APK | install、launch、lifecycle、firstFrame、replace、relaunch、swipe、screenshot |
| MCP | tools/list、install/launch/stop/uninstall/pull、dump/find/tap、wait、bug report |
| Diagnostics | `nativeRunExam`、TLS self-test、crash/progress 输出 |
| Diagnostic side effects | `x-app-za` 请求头、内存 DEX 落盘路径与文件内容 |
| Hygiene | `git diff --check`、无新增 source-specific debug 分支 |

## 9. 预计精简与收益

### 9.1 删除量预期

一次性重构的安全删除与去重预计减少约 **850～1,900 行**。主要来源包括：

- 三个无调用 JNI 面；
- 纯转发方法；
- 无测试依赖的调查日志；
- 无效局部变量和过期注释；
- Result 包装缩减；
- 重复 object access/virtual invoke；
- 重复 side table reset；
- MCP/status/materializer 根替换重复路径。

该净减少量约占当前生产 C++ + Host Java 的 **0.85%～1.9%**。

文件拆分和显式端口会增加声明、接口和测试，不能用“总行数必须单调下降”作为
唯一指标。真正的结构性收益是：

- 最大函数从数千行降到可独立审查的职责单元；
- Guest 指针状态只有一个生命周期所有者；
- 模块依赖可由头文件检查；
- 重复语义只有一份；
- 宿主 UI、MCP 和 JNI contract 可独立测试；
- 调试能力仍在，但不再污染默认主路径。

### 9.2 目标规模

| 指标 | 当前 | 目标方向 |
| --- | ---: | --- |
| 最大 C++ 单函数 | 约 3,301 行 | 主要注册编排不超过 100～200 行 |
| 最大 C++ 单文件 | 4,499 行 | 以职责为准，通常不超过 1,200 行 |
| 最大 Host Java 类 | 2,513 行 | facade 约 300～500 行，具体 binder 独立 |
| `runtime_contract.cpp` 有效 TU | 约 4,990 行 | 注册、session、diagnostics、input 各自独立 |
| include-all internal header | 2 个，共 1,422 行 | 按 domain 窄头替代 |
| Guest 全局指针表 | 分散数十张 | 统一 `GuestVmState` 所有权 |
| 生产净行数 | 99,340（C++ + Host Java） | 先减少约 0.85%～1.9%，不以过度压缩兼容面为目标 |

## 10. 风险与控制

| 风险 | 控制 |
| --- | --- |
| 删除看似未用、实际由 JNI/反射/脚本调用的入口 | 同时检索 Java、C++、CMake、tools、target-app；核对 JNI 注册表；最终设备回归 |
| 合并虚调用 helper 后异常语义变化 | 每个旧实现建立 policy 表和行为测试，禁止模糊“统一” |
| 状态迁入 VMState 后遗漏 GC pin | 每个迁移域同时迁移 pin/unpin 和对象生命周期测试 |
| 拆大文件只是移动代码，仍共享 include-all 头 | 整个变更集完成时必须删除 include-all 头，禁止复制内部头 |
| 拆 opcode/native dispatch 造成性能回退 | 保留统一 dispatch；记录启动和热点 benchmark；必要时把热路径内联 |
| UI binder 拆分改变应用顺序 | 按当前 `applyProps` 顺序定义 binder 序列，逐项回归 |
| 删除调试日志破坏设备脚本 | 对 `DexVmUiBridge`、`DexVmViewTree`、`DexVmSkia` 等先做脚本依赖清单 |
| 把功能性特判误当调试日志删除 | 单独标记 `x-app-za` 等 seam；以行为测试证明后才能移除 |
| 重构改变诊断副作用 | 对 DEX 落盘、crash dump 等记录文件路径、数量和内容 |
| 现有工作树已有改动被覆盖 | 最终 diff 必须逐文件核对；保留用户已有改动 |
| 大规模目录迁移难以定位 | 在变更集中保留机械移动映射，逻辑修改与纯移动分离审阅 |

## 11. 审查轮交付边界（历史记录）

审查轮只新增本设计文档，不修改任何生产源码、测试、构建脚本或已有用户改动。
实施轮的落地内容已记录在 §0 和 §13–§14。

正式实施时一次性完成全部目标，不再拆成“先清理、后重构”的多轮交付。完整范围包括：

1. 记录一次行为基准快照；
2. 完成 C++ 模块、namespace、CMake target 和 include 边界；
3. 完成 object access、virtual invoke、GuestVmState 和跨会话状态收敛；
4. 完成 builtins/framework/native/runtime session/JNI diagnostics 拆分；
5. 完成 HostApplication、GuestSessionCoordinator、UI binder、MCP 拆分；
6. 删除无调用 JNI、重复 helper、纯转发、死代码和调试残留；
7. 一次性执行全量回归、性能检查和边界检查。

最终只提交一个可构建、可测试、行为兼容的完整重构结果。

## 12. 文档复核记录

复核日期：2026-12-07。

已重新核对：

- 生产 C++、Host Java、测试、`runtime-libs`、`target-app` 的文件数和行数；
- 热点文件和关键函数边界；
- 82 个协议属性、保留空号 63、8 种属性类型；
- 三套宿主桥的 `128/128/64` 容量和 `200 ms` take 超时；
- `200 ms` frame poll、`400 ms` progress poll；
- 13 个 `DexVmSessionEnqueue*` 声明；
- 三个无调用 JNI 面在 Java、C++、测试、工具和 fixture 中的引用链；
- `framework_view.cc` 的 33 张全局 Guest 状态表；
- 现有 Java 编译、Lint、C++ syntax/unused 检查结果。

本次复核发现并修正：

- 将协议属性数量从错误的 81 修正为 82；
- 将 `TlsBridge` 的 1024 修正为“诊断日志预览上限”，此前不能描述为 TLS 超时；
- 修正目标依赖图，明确 pure UI protocol 是独立叶子，framework 通过
  `render_contract.RenderOutput` 输出；
- 将 `framework_view.cc` 的全局表数量明确为 33 张；
- 补充 `DumpDexBytes`、`x-app-za` 和 `DebugDialogProbe*` 等非纯日志/功能性诊断代码，
  明确其不能在保持行为的本次重构中直接删除。
- 将原 `foundation` 混合模块拆为 `model` 和 `vm`，避免底层模块反向依赖
  解释器；
- 识别并移除 `coroutine -> core/builtins`、`guest_jni -> nativevm`、
  `framework -> bridge` 三条反向依赖；
- 将原 `session` 拆为 `classpath`、`apk_resources` 和 `runtime_session`，
  消除 loader 与 ClassLinker 的概念循环；
- 在 `runtime_session` 内再分 `RuntimeContext` 与 `RuntimeSession`，隔离 VM 所有权
  和会话编排；
- 将原 `jni` 明确拆为 Guest `guest_jni`、`native_binding` 和 Host `contract`；
- 将 `ui_bridge_jni.cc` 从 presenter 移到 host JNI contract；
- 增加 app-scoped `GuestSessionCoordinator` 规则，移除 MCP 直接依赖 Activity 的设计。
- 将 `HostServiceSnapshot` 归入 hostbridge，将 runtime.dex 安装器归入 session；
- 将 MCP 拆为 `api`/`server`/`client`，避免 UI client 与 HTTP server 实现互相依赖；
- 明确模块层级为 L0～L9；跨层依赖单调向下，同层保留 `classpath -> dex` 这一单向依赖。
- 增加 `HostAppServices` 作为 Activity/Service 的共同只读依赖入口；
- 补充 Java 子包迁移后的 public/package-private 边界规则。
- 新增 `render_contract`，解除 presenter 对 framework 实现的接口依赖；
- 增加 `RuntimeContext`，把 VM 所有权从 RuntimeSession 编排职责中分离；
- 明确 progress log、trace/profiler、ViewTreeMirror 和 frame/input 状态的唯一所有者；
- 增加 `GuestSessionGateway` 和 session API DTO，禁止 MCP 直接读取 coordinator/materializer；
- 明确进程级 host worker 仍归 HostApplication，但保持现有触发时点。

复核结论：

- 文档中的关键计数与当前源码一致；
- C++ 模块依赖已形成可检查的 DAG，不再把执行依赖放入底层模块；
- Java 模块已区分 app-scoped session、Activity-bound surface 和 MCP gateway；
- 删除清单已区分“无调用方”“纯日志”“功能性特判”“诊断副作用”四类风险；
- 执行方案已改为一次性交付，不再保留阶段提交或阶段验收；
- 本节保留审查轮结论；实施结果见 §0 与 §13–§14。

## 13. 实施后的模块入口

当前实际实现对应的主要入口如下：

| 模块 | 入口 |
| --- | --- |
| 模型与对象槽 | `model/object_access.h`、`model/resource_types.h` |
| VM 运行时 | `vm/runtime_state.h`、`vm/virtual_invoke.h` |
| 协程调度契约 | `coroutine/scheduler_ops.h` |
| classpath | `classpath/loader_registry.h` |
| APK 与资源字节 | `apk_resources/session.h` |
| Guest JNI | `guest_jni/jni_env.h`、`guest_jni/reflection.h` |
| Native 适配 | `native_binding/native_manager.h` |
| Render 契约 | `render_contract/render_output.h`、`render_contract/draw_model.h` |
| Runtime session | `runtime_session/runtime_context.h`、`guest_session.h`、`session_state.h`、`guest_window.h`、`presentation_state.h` |
| Host JNI contract | `contract/host_jni/runtime_contract.cpp` |
| 设备诊断 | `diagnostics/device_exam/device_exam_api.h`、`device_exam.cc`、`diagnostics/progress_log.h` |
| Host 组合根 | `app/src/main/java/com/dexvm/host/HostApplication.java` |
| Host 会话端口 | `GuestSessionGateway.java`、`GuestInputPort.java` |
| Host 绘制面 | `GuestSurfaceHost.java` |
| Host 视图骨架 | `HostShell.java` |
| Host 桌面网格 | `ApkGridAdapter.java`、`HostTheme.java` |
| APK 目录工作流 | `ApkCatalogController.java` |
| Viewport/session pump | `GuestViewportController.java`、`GuestSessionPump.java` |
| Guest 展示状态 | `GuestPresentationController.java` |
| Host 诊断入口 | `HostDiagnosticsController.java` |
| Builtins 内部域 | `core/builtins_api/` |
| Framework 内部域 | `core/framework_api/` |

`core/` 仍承载尚未按 domain 物理拆分的 Java builtins 与 framework 语义实现；
它们是后续独立变更的边界，不应再被新代码当作通用 `common/` 容器使用。

## 14. 本次验证记录

构建与静态检查：

- `:app:assembleDebug`、`:app:assembleRelease`、`:target-app:assembleDebug`：
  通过。
- `:app:lintDebug`：通过，`0 errors / 24 warnings`；无新增错误。
- `:app:externalNativeBuildDebug`：通过（arm64-v8a、x86_64）。
- `tools/architecture_boundaries.sh`：通过，旧路径、include-all header、
  diagnostics→contract 反向依赖和跨模块 `.inc` 拼接均为零命中。
- `git diff --check`：通过。

VM、JNI 与 framework 回归：

- `tools/core_tests.sh`、`tools/runtime_coverage_tests.sh`：通过；注册清单
  为 `registered=209 manifest=209 core=76 framework=133`。
- `tools/nativevm_tests.sh`：通过，覆盖 A64/FP/SIMD、Guest ELF、pthread/TLS、
  futex、syscall、signal、dlopen/RELR/IFUNC 和模块卸载。
- `tools/jni_full_tests.sh`、`tools/jni_shell_tests.sh`：通过。
- `tools/jni_deep_tests.sh`：常规与 ASAN 均通过。
- `tools/handler_msg_tests.sh`、`tools/looper_tests.sh`：通过。
- `tools/resource_tests.sh`、`tools/provider_info_tests.sh`、
  `tools/context_file_tests.sh`：常规与 ASAN 均通过。
- `tools/hygiene_tests.sh`：常规与 ASAN 均通过。

真实设备回归：

- 使用非无头 AVD `NestSpace_API_36_Root`（`emulator-5554`）启动，未使用
  `-no-window`。
- `tools/ui_bridge_tests.sh`：全部通过；真实 View 树包含 `DexVM Gallery`，
  materializer revision/patch 日志存在，宿主点击产生 `objectId=900` 入队，
  截图已生成，render smoke 同步通过。
- `tools/imported_apk_tests.sh`：全部通过；MCP HTTP 上传/安装/替换/relaunch、
  首帧、真实 View 物化、native ABI ELF/JNI_OnLoad/RegisterNatives、Drawer、
  Component lab、文件/ParcelFileDescriptor、Guest socket/HTTP 恢复、
  `input_swipe` 完成等待和 screenshot PNG 均验证成功。

已确认的基线差异：

- `tools/lifecycle_tests.sh` 的 3 个失败在基线提交 `6d96ff7` 的隔离 worktree
  中逐项复现：target-app `setContentView(int)` 未设置 APK resource path、
  对应 phase/observer 断言失败，以及 TextView 默认 textSize 期望不一致。
  本次重构未修改这些业务语义。
- `tools/serviceloader_tests.sh` 的
  `lazy: hasNext does not instantiate` 同样在基线 `6d96ff7` 复现，属于
  `runtime-libs/java/util/ServiceLoader.java` 现有预取实现与测试期望差异。
- `tools/exam_tests.sh` 依赖外部 `/tmp/target-apks/zhihu.apk`；当前环境未提供
  该 APK，因此未执行知乎身份报告。为验证迁出的 `nativeRunExam` 设备入口，
  已用 target APK 临时名称在设备触发考卷：报告成功生成、14 个 phase 链完成，
  并按预期报告 `identity check: MISMATCH` / `RESULT: FAIL (identity)`；文件名
  随后已恢复。正常 APK 会话、native 和 MCP 链路另行全部通过。
- `dex/opcodes.cc` 的 C99 designator warning 为既有非目标告警。

### 14.1 仍未完全达到文档终态的部分

以下项目不改变当前构建与设备回归结果，但不能表述为“文档所有目标均已达成”：

- `MainActivity` 已降到 508 行；布局、APK 目录、viewport、presentation、
  session pump 和 MCP gateway 均已迁出，入口职责已达到 §4.4 的 facade 规模。
- Host Java 目前仍在单一包内，§4.4 的 `shell/`、`session/`、`mcp/` 等物理子包
  迁移未执行；当前边界主要依靠类型职责和 package-private 可见性约束。
- `diagnostics/device_exam/device_exam.cc` 仍约 3,800 行，是设备兼容/诊断算法
  聚合文件，尚未达到 §9.2 建议的单文件规模。
