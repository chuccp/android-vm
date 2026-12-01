# Android VM 架构重构与精简方案

> 状态：一次性重构已完成；构建、Lint 与设备考卷结果见 §11。
> 审查日期：2026-11-30；Guest Native VM 更新日期：2026-12-01
> 当前实施状态：[current-status.md](current-status.md)
> 范围：宿主 Android App、C++ DEX VM、Android framework 语义层、宿主桥、runtime-libs、target-app 与测试入口。  
> 最高约束：当前可观察功能行为、guest 语义、JNI/UI 协议和测试契约不得改变。

## 1. 结论摘要

当前工程不是“单个文件需要整理”，而是已经形成四类结构问题：

1. **多个核心文件承担了整层职责**：`framework_app.cc`、`runtime_contract.cpp`、
   `UiBridgeMaterializer.java`、`MainActivity.java` 都是高变更热点。
2. **模块边界与目录不一致**：`core/` 同时包含 VM、Java 内建类、Android
   framework 语义、资源系统、宿主桥队列和测试探针；桥协议又反向依赖 VM 类型。
3. **重复实现较多**：字段访问、虚调用、桥队列、二进制字符串编码、输入回灌
   外壳和调试日志存在成组重复。
4. **已确认的死代码与调试残留存在**：编译器能直接证明未使用的函数、变量和
   常量，另有只写不读的 Java 状态、未被宿主调用的 JNI 入口和重复导入。

推荐策略是“先保护行为基线，再删除可证明的死代码，再提取共享能力，最后拆分
热点文件”。不能先做大规模目录搬迁，否则会把语义问题、编译问题和机械移动
混在一起，难以证明行为未变。

预计结果：

- 应用自有代码净减少约 **2%～4.5%**；
- 上述 7 个热点文件降为多组单一职责文件；
- 模块依赖由“`core` 包办一切”收敛为 VM、framework、session、bridge、contract
  的单向依赖；
- `runtime-libs` 的 278,114 行 guest boot classpath 不参与无依据的“死代码”
  清理，只做边界冻结和兼容测试。

文件拆分本身不会显著减少总行数。这个工程的大部分体积是运行时语义，真正可
精简的是重复外壳、调试分支、未使用实现和错误分层；不应为了行数删掉兼容 API。

## 2. 审查基线与证据

### 2.1 重构前规模基线

| 范围 | 文件/行数 | 结论 |
| --- | ---: | --- |
| 应用生产 C++ | 73,074 行 | 主要体量，需按语义边界拆分 |
| 宿主 Java | 11 个文件，4,735 行 | 两个文件占 3,309 行 |
| runtime-libs Java | 1,805 个文件，278,114 行 | guest 兼容面，不是普通业务源码 |
| target-app Java/Kotlin | 5,900 行 | 设备语义与 UI 考卷，不能按未引用代码删除 |
| C++ 测试 | 18,242 行 | 行为回归资产 |
| builtin 清单 | 76 个 core + 119 个 framework | `builtin_classes.def` 注释仍写 124，已过期 |

### 2.2 重构前热点文件

| 文件 | 行数 | 当前承担职责 | 风险 |
| --- | ---: | --- | --- |
| `app/src/main/cpp/core/framework_app.cc` | 5,573 | Activity、Window、URI、Context、Provider、资源、Theme、XML、文件、偏好、PM | 组件边界失焦，变更影响面过大 |
| `app/src/main/cpp/jni/runtime_contract.cpp` | 5,364 | JNI 注册、VM 启动、会话、字体、桥邮箱、TLS、崩溃处理、两套考卷 | 生产契约与测试编排耦合 |
| `app/src/main/cpp/core/interpreter.cc` | 3,962 | 解释器主循环、调用派发及大量临时现场诊断 | 诊断分支污染核心路径 |
| `app/src/main/cpp/core/builtins_reflect.cc` | 3,904 | 反射、Generic、Annotation、Unsafe 辅助 | 高语义密度，暂以边界整理为主 |
| `app/src/main/cpp/core/framework_builtins.cc` | 3,651 | framework 注册、Activity/View 基础方法和 2,605 条 API 默认桩 | 注册表与补桩策略混在一个文件 |
| `app/src/main/java/com/dexvm/host/UiBridgeMaterializer.java` | 2,019 | 协议解析、View 工厂、属性应用、交互、自定义布局、视频、弹层、调试输出 | 典型上帝类 |
| `app/src/main/java/com/dexvm/host/MainActivity.java` | 1,290 | 桌面 UI、APK 导入、会话控制、轮询、缩放、桥启动、考卷入口 | Activity 承担应用编排器职责 |

### 2.3 已执行的只读检查

- 检查全部仓库文件、Git 状态和最近提交；
- 统计 C++/Java/target-app/test 规模；
- 检查 JNI Java 声明、C++ 注册表和桥 JNI 导出；
- 核对 42 个 `NativeBridge` native 声明：31 个由 `JNI_OnLoad` 注册，11 个
  UI bridge 入口由 JNI 命名符号直接导出，集合无遗漏、无 C++ 独有项；
- 核对 UI 协议：38 个属性、8 个值类型、magic/version/patch kind 的编号在
  C++ 与 Java 两端一致；
- 检索重复 `#include`、重复 helper、临时诊断标记和调试输出；
- 使用现有 Android NDK `compile_commands.json`，以 `-Wunused-function` 和
  `-Wunused-variable` 对所有生产 C++ 源码编译单元（`.cc/.cpp`）执行
  `-fsyntax-only`；汇编文件不适用该检查；
- 未运行设备测试，因为本轮未修改代码，且需要真实设备/模拟器作为行为基线。

### 2.4 JVM 编译与 Android Lint 基线

重构前使用 Android Studio 自带 JDK 执行 `:app:lintDebug`。JVM/Kotlin/Java
编译通过，但 Lint 基线为 **13 errors / 23 warnings**：

- 9 errors：Telephony/Bluetooth 调用的 `MissingPermission`；
- 3 errors：`DrawerLayout` 使用 `Gravity.START` 的 `WrongConstant`；
- 1 error：Manifest 硬编码 `android:debuggable="true"`；
- warnings 包括 locale、private API、target SDK、hardware ID、backup、icon、
  i18n、RTL 和 `minSdk=31` 下不可达的 API 检查。

本次只处理可不改变探测语义的权限标注、Manifest debug 模式、Drawer 常量、
SDK_INT 死分支与 locale 明确化。最终为 **0 errors / 18 warnings**；剩余 warning
均为兼容 fallback、SDK/Gradle 版本、硬件标识、backup/icon 和 i18n 等独立议题。

## 3. 当前核心架构问题

### 3.1 `core/` 成为混合容器

`core/` 同时放置：

- 对象模型、ClassLinker、解释器、异常、GC；
- Java 内建类与 Android framework 内建类；
- 资源、Theme、XML、网络、媒体、传感器；
- Toast/Notification/Popup/TLS 宿主队列；
- 窗口和弹层的 frame 级状态。

这使“VM core”无法被单独理解，也无法建立可靠的依赖方向。例如：

- `core/builtins_reflect.cc` 依赖 `core/framework_builtins_internal.h`；
- Java builtins 为调用 `NewLibObject` 反向依赖 framework 内部头；
- `framework/render.cc` 通过手写前置声明调用 `core/framework_view.cc` 和
  `core/framework_app.cc` 的内部函数；
- `core/framework_builtins.h` 为 `XmlResEvent` 直接包含
  `session/session.h`，让内建类依赖 APK session 实现。

更严重的是，`builtins_internal.h` 与 `framework_builtins_internal.h` 分别达到
743/615 行、共声明约 635/438 个跨 TU 符号，并分别在 27 个生产文件中出现 47 次
include。它们已经变成“所有内部实现都可被任何文件看见”的编译期总仓库，
使 Java builtins、Android builtins 和 bridge 之间缺少可检查的依赖边界。

### 3.2 存在头文件层依赖环

当前可见依赖包括：

```text
core/class_linker.h -> session/class_loader.h
session/class_loader.h -> core/vm_types.h
core/framework_builtins.h -> session/session.h
```

这类循环不只是一个 include 问题，说明共享数据结构和 loader/session 实现没有
拆开。后续应让 VM 与 session 同时依赖一个无实现的 `model/contract` 层，而不是
互相包含。

### 3.3 `runtime_contract.cpp` 不是薄 JNI 契约层

该文件实际包含至少六类职责：

1. `JNINativeMethod` 注册与 `JNI_OnLoad`；
2. VM/APK 生命周期和常驻会话；
3. 字体、TLS、传感器、通知、Toast、Popup 宿主通道；
4. crash handler、进度日志和诊断快照；
5. `nativeRunExam`；
6. `nativeRunTargetExam` 及测试探针表。

生产 `libdexvm.so` 直接包含 `tests/target_exam_table.h`，说明测试编排已经进入
生产链接单元。JNI 入口可以保留，但实现应移出薄契约文件，测试编排应作为独立
harness。

`bridge/ui_bridge_jni.cc` 还通过手写 `extern "C"` 直接调用
`DexVmSessionEnqueue*`，而这些符号定义在 `runtime_contract.cpp`。UI bridge、
JNI contract 和 session 因此形成隐式双向依赖，应改为显式 `SessionInputPort`。

Gradle 侧同样把考卷混入统一打包链：`:app` 的 `preBuild` 无条件依赖
`:target-app:assembleDebug`，并把 `target-app-debug.apk` 加入所有变体的 assets。
`runtime.dex` 是生产输入，target-app 考卷不是。目标应按 debug/exam 变体隔离
测试 APK，release 不携带；当前 debug 考卷入口行为保持不变。

### 3.4 UI 桥协议和 VM 表示耦合

`bridge/ui_bridge_protocol.h` 依赖 `core/vm_types.h`，协议实现又直接读取
ClassLinker、framework 和 session。结果是：

- 纯字节协议无法独立测试；
- Java 端必须手工镜像 38 个属性常量；
- 协议升级容易与 guest 对象模型变更互相牵连。

目标不是建立复杂框架，而是拆成两层：

1. **纯 codec/model**：只处理 envelope、节点、属性和 patch；
2. **VM presenter**：从 guest 对象生成 codec model。

### 3.5 `UiBridgeMaterializer` 是上帝类

单类同时管理：

- envelope/full/patch 解析；
- View 工厂；
- 40 余项属性映射；
- Toolbar、Drawer、DatePicker、TimePicker、VideoView 等专用逻辑；
- TextWatcher/SeekBar/Rating/长按回灌；
- 自定义 Frame/Linear layout；
- Dialog/Popup overlay；
- APK 视频抽取；
- host tree/size/layout 调试输出。

它的大部分状态是多个子域各自维护的“安装过/抑制回声/上次应用值”表。继续在
单类上加分支，会使任何一个 widget 的变更都可能影响其它 widget。

### 3.6 `MainActivity` 是 Activity 加应用控制器

它同时负责：

- 桌面/运行页/日志页 UI；
- APK 目录扫描、描述、导入和删除；
- guest 会话启动与退出；
- frame/progress 双轮询；
- scale surface 和窗口比例；
- 多个宿主桥的启动；
- 考卷 intent；
- host service snapshot；
- asset 复制。

Activity 重建、静态 popup resolver 和线程生命周期都因此变得敏感。

`MainActivity.sPopupMaterializer` 通过静态字段供常驻 Popup bridge 查找锚点，但
`UiBridgeMaterializer` 持有 configuration `Context` 和整棵宿主 View 树，且
Activity 没有 `onDestroy` 清理。即使字段本身不是 Activity 引用，也可能延长旧
物化树/Context 生命周期并把弹层锚点解析到过期树。目标应由 session controller
持有可替换的 `PopupAnchorResolver`，在 session 结束或 Activity 销毁时清空；
Popup bridge 使用稳定 resolver 代理，而不是永久捕获第一棵物化树。

同时，`running/sessionMode/sessionMaterializer/sessionPoll/progressPoll` 全是
Activity 实例字段，`onCreate` 不恢复这些状态，也没有 `onDestroy` 清理。配置变化
或 Activity 重建后，新实例会呈现未运行状态，而 native session、旧 Handler
callback 和旧物化树仍可能存活。目标必须把 guest session 状态移到不随 Activity
重建的 controller，由 Activity 只做 attach/detach。

`showDesktop()` 只切换可见性，不清空 `guestSlot`；`UiBridgeMaterializer` 也没有
`close/dispose`。退出后 VideoView、监听器、overlay、drawable 和 objectId/View
映射仍可能保留。session detach 必须明确执行停止媒体、移除监听、释放 overlay、
清空映射并从 `guestSlot` 摘除根视图。

### 3.7 三组宿主桥是复制式实现

Notification、Toast、Popup 的 C++ 邮箱均为“互斥锁 + condition_variable +
deque + 满队列丢最旧”；Java 端均重复“常驻线程 + 取包 + 异常后退避 + 解码”。
共同结构很接近，但不能视为完全相同：Notification 在系统服务缺失时直接退出，
Toast/Popup 通过主线程 Handler 分发，start 参数和关闭时序也不同。重构应共享
稳定的取包/退避骨架，保留各自服务初始化与 dispatch 生命周期。

### 3.8 调试代码侵入生产主路径

生产目录中有 53 处 `TEMP DIAG`、`TEMP BRIDGE` 或“事后移除”标记。部分是无用
helper，部分是仍可能影响当前行为的现场分支或常量。清理必须遵循：

- 在所有相关构建配置中均证明未引用：直接删；
- 仅日志：先确认测试不依赖日志文本，再删；
- 带业务值或条件判断：不能只按注释删除，必须逐条行为对照。

例如 `TlsBridge.java` 中的 160→1024 调试值可能已经改变当前超时行为，不能仅因
“TEMP DIAG”注释就恢复 160。

## 4. 冗余与死代码清单

### 4.1 本次已删除的确定项

| 内容 | 位置/数量 | 删除理由 |
| --- | --- | --- |
| 重复 include | `runtime_contract.cpp:47-48` 重复 `core/framework_builtins.h` | 无任何语义作用 |
| 未使用 Service | `MvWorkerService` 与 manifest 的 `:mvworker` 声明 | 只有空 `onBind()`，仓内无 start/bind；属于未实现的 worker 占位 |
| Java 只写状态 | `MainActivity.sessionFramesApplied` | 只重置和自增，从未读取 |
| Java 未用包名链 | `MainActivity.openGuestApp()` 的 `pkg` 与 `AppEntry.packageName` | `packageName` 只赋值给 `pkg`，而 `pkg` 从未读取 |
| 恒真控制流 | `openGuestApp()` 中设置 `sessionMode=true` 后的 `if (sessionMode)` | 条件恒真，可直接调用 `startSessionPoll()` |
| minSdk 下不可达判断 | `ApkDrawableLoader` 的 `SDK_INT < 30`；`NotificationBridge` 的 3 处 `SDK_INT >= 26` | minSdk=31，分支恒假/恒真；可删除分支但保留实际执行路径 |
| 未使用访问器 | `UiBridgeMaterializer.appliedRevision()`、`dirtyCount()`、`rootView()` | 全仓库无调用 |
| 无效修订状态 | `UiBridgeMaterializer.appliedRevision` 字段 | 只写不读；日志使用 `apply()` 内的局部 `revision` |
| 无读取结果字段 | `UiBridgeMaterializer.Result.revision`、`Result.dirtyCount` | 当前只在 `apply()` 内赋值，调用方只读取 `root` |
| 未使用协议常量/方法 | `UiBridgeMaterializer.NO_OBJECT`、`Prop.asLong()` | 全仓库无读取或调用 |
| 只写协议字段 | `Node.handleKind`、`PatchOp.handleKind` | 字节仍需消费，但字段没有被读取或校验；可解析后丢弃 |
| 仅预留的对象类型 | `HostObjectKind` 的 `kWindow/kContextService/kResource` | 当前只产生和消费 `kView`；保留 wire 字节，但删除未实现的枚举值 |
| 失效协议注释 | `HostHandle` 的 `session_generation` 描述、“零外部依赖”描述 | 结构无该字段，且协议头实际依赖 VM 类型 |
| 失效计数/目录注释 | `builtin_classes.def` 的 124/74/50/51 类说明；CMake 的“目录即模块” | 实际为 76/119 类，且 target 边界不应由目录自动决定 |
| 可局部化字段 | `MainActivity.bridgedView` | 只在当前 fallback 流程内读取，不构成跨流程状态 |
| 未使用变量 | `framework/render.cc` 的 `l`、`t`；`builtins_string.cc` 的 `r` | 编译器确认无运行时作用 |
| 未使用常量/变量 | `dex/dex_verify.cc` 8 个 map 常量；`framework_fragment.cc` 的 `kProt/kStatic`；`framework_net.cc` 的 `kAbstract`；`session.cc` 的 `type_id_offset` | 编译器确认无运行时作用 |
| 未使用 helper | `render.cc` 的 `ChildWidthSpec/ChildHeightSpec`、`framework_builtins.cc` 的 `GetFField`、`builtins_io.cc` 的 `GetObjField`、`framework_net.cc` 的 `NetEnumToString`、`native_manager.cc` 的 `Ext` | 当前 TU 无引用 |
| 未使用 classloader helper | `SLGetU64/SLSetU64/SLFail/FindPublicNoArgCtor` | 当前 TU 无引用 |
| 未使用 Atomic helper | `builtins_unsafe.cc` 中 `AtomicRefInit`、`AtomicRef*/AtomicBool*/AtomicLong*/AtomicArr*` 系列共 19 个静态函数 | 编译器确认没有任何注册或调用 |

`-Wunused-*` 报告只证明“当前生产编译单元内无引用”。删除时仍需同时检查测试、
构建宏和弱符号；上述项均位于匿名命名空间或为 Java 内部状态，风险低。

特别说明：`interpreter.cc` 的 `DiagStringOf/DiagPropName/DiagAnnotatedParam/
DiagMemberSig` 在默认构建中会被 `-Wunused-function` 报告，但
`DEXVM_CALL_DIAGNOSTICS=1` 构建仍会调用它们。它们不是无条件死代码。若保留
诊断构建，应放入对应宏或独立 diagnostics TU；若决定删除诊断能力，则必须同步
删除所有条件分支、JNI trace 配置、文档和测试入口，不能只删 helper。

### 4.2 高置信死入口，保留最终契约所需项

`nativeSessionIsRunning` 已用于 Activity 重建后的会话恢复，不再删除。其余入口
仍保留为诊断兼容面：

- `nativeVmVersion`
- `nativeRunFixture`
- `nativeRunApkLifecycle`

它们不属于 Android/JNI 标准 API，而是宿主内部诊断入口。本次保留以维持当前
诊断脚本契约；后续若移除，必须同步删除 Java 声明、C++ 实现、注册项和设备脚本。

### 4.3 提取后删除重复实现

| 重复模式 | 当前分布 | 目标 |
| --- | --- | --- |
| guest 字段/引用读写 | `framework_builtins.cc`、`render.cc`、`lifecycle_driver.cc` 等 | 统一 `VMObjectAccess` |
| 虚方法调用 probe | `framework_builtins.cc`、`framework_fragment.cc`、`builtins_unsafe.cc`、`render.cc` | 统一 `InvokeVirtualByName` |
| 桥队列 | Notification/Toast/Popup 三套 C++ 文件 | 一个有界、类型化 `RequestMailbox<T>` |
| 小端字段/字符串编码 | 三个 bridge `.cc` | 一个 `BinaryWriter` |
| Java UTF-8 字段读取 | Toast/Notification/Popup `readStr` | 一个 `BridgeBufferReader` |
| 常驻 bridge 线程 | 三个 Java bridge | 共享阻塞取包/退避骨架，保留各自服务初始化与 dispatch |
| 属性常量 | C++ header + Java 38 个常量 | 构建设置不变时先加一致性测试；后续可代码生成 |
| 进度、崩溃、宿主快照 | `runtime_contract.cpp` | 独立 diagnostics/contract 组件 |
| exam 编排 | `runtime_contract.cpp` 约 1,400 行 | 独立 exam harness |
| 内建类跨域符号 | 两个 600～750 行 include-all 内部头 | 按 Java/framework/resources/bridge 拆分窄接口 |

### 4.4 明确不按“未引用”删除

| 内容 | 原因 |
| --- | --- |
| `core/api_stubs.inc` 的 2,605 个默认桩 | 保障第三方类初始化，精确签名匹配；属于兼容行为 |
| `runtime-libs` 中暂未命中的 Android/Java API | guest boot classpath 的公开兼容面 |
| `target-app` fixture 方法 | 大量由反射、DEX、JNI 和显式考卷表调用，静态引用搜索不可靠 |
| `debuggable` 等 manifest 字段 | 表示解析后的可观察值，不是调试输出 |
| 有状态 Log | 可能被设备脚本用于断言；先核对 `tools/` 和 logcat 契约 |
| 带 TEMP 注释但当前生效的条件/常量 | 标签可清理，当前值不能未经行为验证修改 |
| `DEXVM_CALL_DIAGNOSTICS=1` 引用的 `Diag*` helper | 默认构建未使用，但可选诊断构建仍存活 |
| `AssetManager.addAssetPath` 私有 API fallback | `ResourcesProvider` 失败后的兼容路径；Lint 警告不等于死代码 |

## 5. 目标架构

### 5.1 分层原则

```text
host Android UI
    |
host bridge implementations
    |
contract / JNI facade
    |
session orchestration ---- exam harness
    |
Android framework semantics ---- resources
    |
builtins: Java intrinsic | Android semantic bridges
    |
VM interpreter / class linker / object model / GC / JNI / DEX / coroutine
```

依赖规则：

1. VM 不依赖 Android framework、宿主 Java 或 exam fixture；
2. framework 不依赖 host Java，只依赖 bridge contract 和 VM API；
3. bridge protocol 不依赖 VM 对象；
4. session 负责 APK/DEX 生命周期，不拥有 VM 内部语义；
5. contract 只做参数转换、错误边界和调用编排，不藏业务实现；
6. exam 可以依赖 VM 与 framework，但生产主链不依赖 exam；
7. runtime-libs 是独立兼容输入，禁止反向依赖宿主 App。

Java builtins 与 Android builtins 的跨族对象创建共同依赖 VM 的
`vm/lib_object_factory`；其它领域契约应按用途显式 include，不能通过其中一个族
的 include-all internal header 间接获得所有符号。

C++ 依赖主方向：

```text
hostbridge（纯值通道，不依赖 VM）
vm
session ──> vm
builtins ──> hostbridge + session + vm
framework ──> builtins + session + vm
bridge/ui ──> framework + builtins + session + vm
contract ──> session + bridge + builtins + framework + exam
```

纯宿主请求/应答值、邮箱和小端编码属于低层 hostbridge，不得依赖 guest 堆或
guest VM 对象。TLS guest intrinsic 适配留在 builtins 网络域，不在纯通道中。

### 5.2 推荐 C++ 目录

```text
app/src/main/cpp/
  model/
    vm_types.h
    object_access.h
    vm_call.h
  dex/
    dex_file.*
    dex_verify.*
    leb128.*
    mutf8.*
    opcodes.*
  memory/
    heap.*
    handle_table.*
  coroutine/
    guest_task.*
    scheduler.*
    fiber_switch.S
  vm/
    object_model.*
    class_linker.*
    interpreter.*
    exception.*
    gc.*
    intern_table.*
    lib_object_factory.*
  jni/
    env.*
    handle_table.*
    native_manager.*
    reflection.*
    shield.S
  builtins/
    registry.*
    contracts/
      java.h
      resources.h
      framework.h
    java/
      string.cc
      system.cc
      thread.cc
      unsafe.cc
      reflect.cc
      io.cc
      reference.cc
      classloader.cc
      exceptions.cc
    android/
      app.cc
      window.cc
      view.cc
      inflate.cc
      fragment.cc
      os.cc
      net.cc
      media.cc
      sensor.cc
      notification.cc
      collections.cc
      digest.cc
      font.cc
      dialog.cc
  framework/
    lifecycle_driver.*
    first_frame_pipeline.*
    canvas.*
    view_{measure,draw,traversal}.*
  resources/
    resource_table.*
    theme.*
    xml.*
    assets.*
  session/
    session.*
    class_loader.*
  bridge/
    protocol/
      ui_envelope.*
      ui_model.h
      binary_reader.*
      binary_writer.*
    ui/
      presenter.*
      jni.*
      input_queue.*
    host/
      bounded_mailbox.h
      toast.*
      notification.*
      popup.*
      tls.*
      sensor.*
      font.*
  contract/
    native_bridge_registry.cpp
    runtime_session.cpp
    diagnostics.cpp
    host_services.cpp
    ui_contract.cpp
  exam/
    runtime_exam.cpp
    target_exam.cpp
    target_exam_table.h
```

物理迁移可以一次性完成，但实现拆分必须按阶段验收。过渡期可以保留原 include
路径的极薄转发头，代码稳定后删除；不长期保留“历史兼容”双路径。

### 5.3 `framework_app.cc` 拆分

| 目标文件 | 内容 |
| --- | --- |
| `builtins/android/activity.cc` | Activity、ActivityThread、Instrumentation、生命周期调用 |
| `builtins/android/window.cc` | Window decor/callback/content、窗口侧表与重置 |
| `builtins/android/intent.cc` | IntentFilter、ComponentName、PendingActivityLaunch |
| `builtins/android/content.cc` | Context/ContextWrapper、Provider、ContentResolver、PM |
| `builtins/android/preferences.cc` | `VmPrefsRead/Write` 与存储路径 |
| `resources/resource_table.cc` | Resources 标识符、字符串、数组、颜色、尺寸、Drawable |
| `resources/theme.cc` | Theme、StyledAttributes、主题链 |
| `resources/xml_assets.cc` | XML parser、Assets、openRawResource |
| `builtins/android/uri.cc` | Uri/Builder、百分号编解码 |

Uri 本身接近 900 行，完全可以独立。Context 文件系统与 Resources 是不同资源
生命周期，不应继续共享一个 reset 状态域。

### 5.4 `runtime_contract.cpp` 拆分

| 目标文件 | 职责 |
| --- | --- |
| `contract/native_bridge_registry.cpp` | 只保留 `JNINativeMethod` 和 `JNI_OnLoad` |
| `contract/runtime_session.cpp` | APK 引导、session 启动/停止、frame poll |
| `contract/host_services.cpp` | sensor/TLS/notification/toast/popup 的 JNI 薄适配 |
| `contract/diagnostics.cpp` | progress log、crash handler、host snapshot |
| `bridge/ui/input_queue.*` | UI 输入事件的 session 输入端口，替代 `extern "C"` 直连；首版保持单槽覆盖语义 |
| `exam/runtime_exam.cpp` | `nativeRunExam` |
| `exam/target_exam.cpp` | `nativeRunTargetExam` |
| `exam/target_exam_table.h` | 从生产 `tests/` include 路径迁入显式 harness |

对外 JNI 名保持原样，Java 调用方无需改业务逻辑。

### 5.5 `UiBridgeMaterializer` 拆分

| 目标类 | 职责 |
| --- | --- |
| `UiEnvelopeParser` | envelope 校验、full/patch 解析、draw 段计数 |
| `UiBridgeModels` | `Prop/Node/PatchOp/Result` |
| `ViewTreeMaterializer` | 根树、增量 patch、overlay 生命周期 |
| `ViewFactory` | class name → host View |
| `CommonViewBinder` | bounds、visibility、padding、alpha、background、layout params |
| `TextWidgetBinder` | TextView/EditText/Button/Checked/Progress |
| `ContainerBinder` | Linear/Frame/Scroll/Toolbar/Drawer |
| `MediaViewBinder` | Image/Video 与 APK 资源解析 |
| `HostInteractionBinder` | click/text/seek/rating/long-click/drawer |
| `HostBridgeLayouts` | `HostFrameLayout/HostLinearLayout` |
| `BridgeDiagnostics` | 可整体关闭的树/尺寸样本输出 |

`UiBridgeMaterializer` 保留为稳定 facade，仅暴露当前 MainActivity 真正使用的
`apply`、`setApkPath`、`findViewByGuestId` 和 `Result.root`。

### 5.6 宿主 Java 目录

```text
app/src/main/java/com/dexvm/host/
  MainActivity.java
  NativeBridge.java
  catalog/
    ApkCatalog.java
    ApkImporter.java
    ApkDescriptor.java
  session/
    GuestSessionController.java
    GuestSurfaceHost.java
    SessionFramePump.java
    PopupAnchorResolver.java
  ui/
    HostShell.java
    RunningScreen.java
    ApkGridAdapter.java
  uibridge/
    UiBridgeMaterializer.java
    UiEnvelopeParser.java
    ViewTreeMaterializer.java
    ViewFactory.java
    binding/
    interaction/
    layout/
  hostbridge/
    BridgeBufferReader.java
    BridgePump.java
    ToastBridge.java
    NotificationBridge.java
    PopupMenuBridge.java
    TlsBridge.java
    SensorBridge.java
    FontBridge.java
  diagnostics/
    ExamLauncher.java
    ProgressLogPump.java
    HostServiceSnapshot.java
```

`MainActivity` 最终只处理：

- Activity 生命周期；
- intent 路由；
- 创建/绑定 HostShell；
- 把用户动作交给 controller。

不要把 View 工厂或 Thread 管理重新塞回 Activity。

### 5.7 CMake 模块

当前 `dexvm_runtime` 静态库包含 VM、全部 builtins、framework 和 bridge，模块名
掩盖了真实依赖。目标按依赖方向收敛为 9 个职责级 target：

```text
dexvm_vm          model/dex/memory/coroutine/VM/JNI
dexvm_hostbridge  纯请求值、邮箱、小端编码
dexvm_builtins    Java + Android builtins + resources
dexvm_framework
dexvm_session
dexvm_bridge      protocol/ui/host 子目录
dexvm_exam
dexvm_contract
dexvm
```

不必把每个库都做成独立动态库，也不必让目录数量等于 target 数量。只有依赖
方向确实不同的边界才拆成新静态库；其余边界用头文件、命名空间和 include
检查约束。header-only 边界使用 `INTERFACE` target；最终 `dexvm` 仍是对
Android 暴露的唯一 shared library。

## 6. 分阶段执行方案

以下阶段用于记录原执行顺序和验收门槛；本次代码已一次性完成到最终状态，实际结果
以 §11 为准。

### 阶段 0：行为基线与保护

改动：无业务代码改动。

1. 记录当前 commit、构建产物 hash 和运行环境；
2. 运行核心、render、UI bridge、APK lifecycle、target exam、runtime coverage
   和 hygiene 测试；
3. 保存 `lintDebug` 的 13 errors / 23 warnings 基线及具体规则；
4. 保存 target exam 全部轮次日志与关键 UI 截图；
5. 对临时诊断块逐项标记：纯日志、仍生效逻辑、已死 helper；
6. 检查设备脚本是否解析特定 logcat 文本。

通过条件：

- 所有既有功能测试基线通过，或逐项记录为既有环境限制；
- Lint 既有 errors/warnings 有可比对报告，重构不得增加；
- 已知失败与当前环境限制单独记录，不能混入重构回归；
- UI 点击、文本、Seek、Rating、Drawer、Toolbar、Picker、Popup、Video 行为均有
  基线结果。

### 阶段 1：零语义死代码清理

1. 删除重复 include；
2. 删除编译器确认未使用的函数、变量和常量；可选构建中仍有引用的项除外；
3. 删除 Java 只写状态和无调用访问器；
4. 将 `bridgedView` 局部化；
5. 删除确定无调用的四个 JNI 入口，或按最终确认迁入 exam harness；
6. 清理失效的行数/类数注释。

不在此阶段：

- 不恢复带 TEMP 标记的旧值；
- 不改队列容量；
- 不改日志格式；
- 不搬目录；
- 不合并仍有行为差异的 helper。

通过条件：增量编译无新增 warning，全部基线测试一致。

### 阶段 2：共享原语与重复消除

1. 提取 `object_access` 与 `InvokeVirtualByName`；
2. 提取 C++ `BinaryWriter` 和类型化 `BoundedMailbox<T>`；
3. 保留 128/128/64 三个邮箱容量的现有差异；
4. 提取 Java `BridgeBufferReader`；
5. 提取宿主 bridge 的阻塞取包/退避骨架，但保留各 bridge 的服务初始化、
   主线程分发、异常处理与退出条件；
6. 增加 UI 协议常量/线格式一致性测试；
7. 将 `NewLibObject` 移到 VM 共享对象工厂，消除 Java builtins → framework
   反向依赖。

通过条件：

- 桥顺序、满队列丢最旧、200 ms take 超时和异常重启行为不变；
- 所有 host bridge 行为测试一致；
- 旧重复实现删除，不保留两套路径。

### 阶段 3：contract 与 exam 解耦

1. 先抽 progress/crash/host-service 薄 JNI；
2. 再抽 session 和 frame poll；
3. 最后抽两套 exam；
4. `native_bridge_registry.cpp` 只保留注册表；
5. 以 session 输入端口替换 UI JNI 对 `DexVmSessionEnqueue*` 的直接 extern；
6. exam 源码与 fixture 表进入独立 `dexvm_exam` 依赖；在独立测试库/host 路由
   完成前，`dexvm` 聚合目标仍可链接该模块，以保持当前 JNI 入口可调用。

通过条件：

- 所有 JNI 签名和返回文本保持兼容；
- VM/session/bridge/contract 源码不再包含 target fixture 数据；
- target exam 由独立 harness 显式依赖，现有 JNI 调用行为保持可用；
- debug/exam 构建仍可打包 target-app APK，release assets 不包含考卷 APK；
- 生产主链可成功构建和启动。

### 阶段 4：UI bridge 拆分

按以下顺序拆，保证每一步都可单独回退：

1. models + parser；
2. common binder；
3. widget factory/binder；
4. interaction binder；
5. host layouts；
6. overlay/media；
7. diagnostics。

通过条件：

- full snapshot 与 patch 的 revision/节点顺序一致；
- View 类型、位置、尺寸和可见性一致；
- 交互回灌和回声抑制一致；
- 不需要改变 `MainActivity` 既有调用语义。

### 阶段 5：VM/framework 文件拆分

1. 先拆 `framework_app.cc` 中 URI、Resources/Theme、XML；
2. 再拆 Activity/Window/Content；
3. 拆 `framework_builtins.cc` 的注册表和 API stub 安装；
4. 拆 `render.cc` 的 Canvas、View pipeline 和 traversal；
5. 按 Java/framework/resources/bridge 子域拆两个 include-all internal header；
6. 建立 core/session/model 的正确依赖方向。

通过条件：

- builtin 注册清单和 `runtime.dex` 打包排除集完全不变；
- DEX 解释、类链接、JNI、生命周期与首帧阶段顺序不变；
- runtime-libs 不新增不可编译类。

### 阶段 6：宿主 App 拆分与 CMake 收敛

按 controller 边界拆 `MainActivity`，最后调整 CMake source groups 和文档。

通过条件：

- APK 导入、选择、启动、退出、日志/guest 切换行为一致；
- Activity 重建不会遗留静态 UI 引用；
- session 结束后 Popup 锚点不再解析到旧物化树；
- session detach 会释放 VideoView/监听器/overlay/映射并从 guestSlot 摘除根；
- session 线程、poll、TLS/font worker 的生命周期一致；
- release/debug native 构建均通过。

## 7. 必须保留的行为契约

重构时以下内容按“不可顺手修改”处理：

1. DEX opcode、异常、类初始化、类加载顺序；
2. builtin 类清单及 runtime-libs 打包排除集；
3. JNI 引用、调用、异常传播和 native library 加载语义；
4. VM 协程与 guest Thread 的可观察行为；
5. APK 生命周期和首帧 phase 名称/顺序；
6. UI envelope magic/version/字段编号/小端格式；
7. full snapshot 与 patch 的应用顺序；
8. host→guest 回灌与 guest→host 回声抑制；
9. 会话内每类 UI 输入当前是 last-write-wins 单槽，不是 FIFO；
10. session frame 队列超过 256 条时整体清空再接收新帧；
11. 宿主 frame poll 200 ms、progress poll 400 ms；
12. starting window 只在首帧前且当前会话尚未出画时应用；
13. guest 宽度 540，逻辑高度按内容区比例计算并限制在 960～1,400；
14. 三个 bridge 邮箱容量、阻塞超时和满队列策略；
15. target-app intent 契约、logcat 完成标记和设备脚本；
16. runtime-libs 的已知不可编译基线；
17. `api_stubs.inc` 的精确签名 fallback 行为。

## 8. 验证矩阵

| 层 | 验证 |
| --- | --- |
| DEX/VM | `core_tests`、`interpreter`、classloader、generics、exceptions |
| 内存/并发 | `gc_tests`、`gc_auto_tests`、`thread_wait_tests`、`concurrency_matrix_tests` |
| JNI/native | `jni_tests`、`jni_full_tests`、`jni_deep_tests`、`security_unsafe_tests` |
| Android framework | resource、shared_prefs、context_file、lifecycle、handler、looper |
| UI bridge | `ui_bridge_tests`、`render_tests`、真实点击/文本/Seek/Rating/Drawer |
| 第三方语义 | `third_party_conformance_tests`、target exam 全轮 |
| 启动主链 | `apk_run_tests`，检查 phase 顺序与首帧 |
| 清单一致性 | `runtime_coverage_tests`、`builtin_manifest_smoke` |
| Android Lint | `:app:lintDebug`，错误/警告数量与规则集合不得增加 |
| 代码卫生 | `hygiene_tests`，并增加 unused-symbol 的编译检查 |

每次结构提交只应覆盖一个主要边界。若测试失败，要先区分：

- 机械移动造成的 include/link 错误；
- 提取 helper 造成的语义偏差；
- 原有环境侧不稳定性；
- 测试本身依赖实现细节。

## 9. 预计精简效果

以下是重构前估算，实际净行数受文件拆分和新增边界类影响，以 §11.4 为准。

### 9.1 删除量

已识别的直接删除/合并面约为 1,500～2,500 行；计入拆分后消除的重复外壳，
预计最终净减少约 1,700～3,500 行。主要来源是：

- 未使用 Atomic/classloader/render helper；
- 临时诊断 dump 和死 helper；
- 未调用 JNI 与 Java 状态；
- 三套 bridge 队列/编码重复；
- contract 重复编排外壳。

这不包括 runtime-libs、target-app 和测试资产。

### 9.2 最终行数估算

| 指标 | 当前 | 目标估计 |
| --- | ---: | ---: |
| 应用生产 C++ | 73,074 | 70,000～71,500 |
| 宿主 Java | 4,735 | 4,300～4,550 |
| 最大 C++ 文件 | 5,573 行 | 建议不超过 1,200 行 |
| 最大宿主 Java 文件 | 2,019 行 | 建议不超过 500 行 |
| 净减少 | - | 约 2%～4.5% |

“最大文件”是设计目标，不是硬性按行数切分。以职责边界为准；一个 1,500 行但
完全同职责的注册表可以保留，一个 800 行混合多域的文件仍应拆分。

### 9.3 架构收益

- VM 核心脱离 Android framework、宿主 UI 和 exam fixture；
- JNI 契约层变为可审阅的入口表；
- UI 协议可脱离 VM 单测；
- UI 物化按 widget 子域隔离；
- 宿主 Activity 不再管理线程、导入、协议和桥实现；
- 共享原语只有一份，修改不再要求多点复制；
- 测试考卷不再默认进入生产主链；
- release 包不再携带 target-app 考卷 APK；
- 文件定位由“去 `core` 大文件里搜”变为按职责直接定位。

## 10. 实施建议

下一步应先执行**阶段 0 和阶段 1**，并只提交可证明无行为变化的删除。确认基线
一致后，再进入共享原语提取和结构拆分。

按照用户当前要求，本轮不修改任何源码；后续每完成一个主要阶段，应同时提供：

1. 改动文件与职责变化；
2. 删除项及证据；
3. 行为等价说明；
4. 测试结果；
5. 当前累计 LOC 变化；
6. 完整改动后文件，而不是片段式伪代码。

## 11. 本次最终实施结果

### 11.1 已落地架构调整

- `UiBridgeMaterializer` 从 2,019 行降至 1,407 行；协议常量、模型、envelope
  解析、View 工厂、宿主布局、媒体解析和诊断输出已拆出独立类。
- `MainActivity` 从 1,290 行降至 1,087 行；APK 目录/导入、asset 安装、宿主服务
  快照、诊断入口和桥线程骨架已拆分。
- `runtime_contract.cpp` 从 5,363 行降至 1,098 行；device exam 支撑和两套 exam
  入口进入 `jni/contract/*.inc` implementation fragment，共享同一 TU 的会话状态。
- `framework_app.cc` 已删除并拆为 5 个独立编译单元：activity/window、intent/identity、
  uri、content/storage、resources/theme，最大单文件约 2,145 行。
- `NewLibObject` 从 framework 实现迁到 VM 共享对象工厂；Java builtins 不再包含
  framework include-all 内部头来实例化 lib 对象。
- Notification/Toast/Popup 共用类型化 `BoundedMailbox` 与小端编码；Java 端共用
  `BridgePump` 和 `BridgeBufferReader`，同时保留不同服务/分发生命周期。
- CMake 新增低层 `dexvm_hostbridge` target；内部类计数、协议依赖和构建目录注释
  已校正。
- debug 变体包含 target-app APK；release assets 仅包含 runtime.dex，不再构建或
  打包考卷 APK。
- Activity 重建可通过 `nativeSessionIsRunning` 重拉快照并继续 session poll；
  物化器新增 `close()`，退出时释放 VideoView、监听器、overlay、drawable 和映射。
- 删除 `MvWorkerService` 空占位、未用 Java 状态、19 个未注册 Atomic helper、
  死常量/变量/helper、重复 include 和不可达 SDK_INT 分支。
- target-app 新增 Component lab：横向芯片、双列权重卡片、进度推进、展开/折叠详情和
  三阶段流程条；HorizontalScrollView inflate 已映射到真实 guest 类并由宿主原生滚动容器承接。
- Component lab 继续扩展 RecyclerView（LinearLayoutManager、Adapter/ViewHolder、稳定 ID、
  行点击）和 ViewPager2 + FragmentStateAdapter 三页 Fragment；宿主使用真实
  RecyclerView/ViewPager2 容器，当前页经 `kPropPagerItem` 同步。
- ViewPager2 初始化补齐内部 `RecyclerViewImpl` 的 ViewGroup 不变量，避免
  “ViewPager2 does not support direct child views” 中断 Fragment 页创建。
- RadioGroup 使用宿主原生互斥组，checked id 与 `mChecked` 双向同步；ListView、
  GridView 使用真实 AdapterView，行点击携带 position/id 回灌 guest
  `OnItemClickListener`，Grid 列数经 `kPropGridColumns` 同步。
- Spinner 投影 guest adapter 的条目标签和选中位置，宿主使用真实下拉选择器；
  选择项回灌 guest `Spinner.setSelection`/`OnItemSelectedListener`。自定义宿主
  容器统一实现 `GuestChildContainer` 的 add/remove/clear 生命周期，保证全量与
  patch 更新不会残留旧行或重复页面。
- Lint 错误从 13 降到 0；剩余 18 个 warning 均为依赖版本、本地化、权限/标识和
  元数据等独立议题。

### 11.2 验证结果

| 项目 | 结果 |
| --- | --- |
| `:app:compileDebugJavaWithJavac` | PASS |
| `:app:externalNativeBuildDebug` | PASS，强制 unused 检查无报告 |
| `:app:assembleDebug` | PASS |
| `:app:assembleRelease` | PASS |
| `:app:lintDebug` | PASS，0 errors / 18 warnings |
| `tools/core_tests.sh` | ALL PASS |
| `tools/hygiene_tests.sh` | regular + ASAN ALL PASS |
| `tools/render_tests.sh` | ALL PASS |
| `tools/runtime_coverage_tests.sh` | PASS，显式/清单均为 195 |
| `ui_bridge_smoke` | ALL PASS |
| `tools/ui_bridge_tests.sh` | host + emulator + click + render ALL PASS |
| `tools/target_exam_tests.sh` 设备 R1～R8 | 8/8 ALL GREEN |
| `tools/nativevm_tests.sh` | ALL PASS |
| JNI full/deep/shell | ALL PASS |
| Component lab 设备交互 | 对芯片、进度和详情按钮真实点击；20%→40%、Show→Hide details 均生效 |
| debug APK assets | runtime.dex + target-app-debug.apk |
| release APK assets | runtime*.dex，无 target-app APK |

### 11.3 既有基线修正

- `render_smoke` 的 4 个失败已修正：LinearLayout 测试显式设置 AOSP VERTICAL
  方向；phase 期望补入实际存在的 `activity.onPostCreate`。现在 ALL PASS。
- `builtin_manifest_smoke` 在比对前排除 ClassLinker 自动生成的 primitive/array
  class；显式和清单均为 195（core 76 + framework 119），现在 PASS。
- 以上修正只调整错误的测试前提，没有回退生产运行语义。
- target-app 作为 API 37 语义夹具，其独立 Android Lint 仍有大量 `NewApi`、
  `MissingTranslation` 和布局一致性告警；这些来自测试 APK 的跨版本考面，
  不属于 Host/VM 重构回归。

### 11.4 体量

- 应用生产 C++：73,074 → 72,729 行（包含新增窄接口与拆分编译单元）。
- 宿主 Java：4,735 → 5,114 行。
- 净变化接近持平：删除与提取相抵，主要收益是职责隔离、生命周期安全和可读性，
  而不是人为压缩运行时语义代码。

### 11.5 Guest Native VM 后续边界调整

- 新增 `nativevm/`：Guest VA、AArch64 ELF、CPU、Guest JNI native runtime。
- `System.loadLibrary` 设备路径改为 Guest ELF loader + Guest CPU，不再从
  device contract 调用宿主 `dlopen(RTLD_GLOBAL)`。
- `JNI_OnLoad`、`RegisterNatives` 和 native 方法入口绑定 Guest PC。
- 删除 `core/native_hooks.cc` 和进程级 native callback 注册；派发器归
  `VMState` 所有。
- UI bridge、TLS/字体/通知/弹层/传感器等 capability bridge 保留为显式 ABI。
- 当前承诺边界、测试矩阵和未完成项见 [当前实施状态](current-status.md)。
