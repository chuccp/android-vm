# Guest Runtime 实施手册

本手册是**行为规格**：Guest 运行时的执行语义严格对齐 Android/ART 原生行为，
分歧以 Android 原生为准。实现为**全自研** `libdexvm.so`（自写 DEX 解析、类
链接、解释器、JNI、GC），**不编译 ART 源码**；ART 源码快照仅作语义对照。
Guest 并发调度采用原生协程（GuestTask/Carrier）替代线程（第 14 章）。

项目目标不是处理加固、解密或对抗检测，而是让 Guest APK 按 Android/AOSP 语义
运行。自带动态加载、额外 native runtime 或完整性检查的 APK 只作为复杂兼容性
样本；其中出现的加载、JNI、文件、进程和系统服务行为仍按同一套 Android 语义
实现。测试失败一律归因语义偏差并修正语义本身，不做样本专用适配。

本手册按实现边界拆分为多个主题文档。章节编号沿用原始实施手册，正文内容
连续，各文档提供上一部分、下一部分和总索引跳转。

## 文档索引

| 文档 | 原章节 | 内容 |
| --- | --- | --- |
| [基础架构与交付边界](runtime/01-foundation.md) | 1～5 | 交付目标、ART 行为对照基线、目录结构、分层职责、MVContext |
| [Guest 内存与 GC](runtime/02-memory-gc.md) | 6 | 对象布局、分配器、对象标识、GC collector、roots、barrier、JNI native frame |
| [Bootstrap、Classpath、Session 与 ClassLinker](runtime/03-bootstrap-and-class-loading.md) | 7～13 | Runtime 启动、boot classpath、runtime-libs、APK Session、类加载、解释器、异常 |
| [原生协程运行时](runtime/04-coroutine-runtime.md) | 14 | GuestTask、Fiber、Carrier、调度器、IO、native pin、Guest main Looper |
| [JNI 核心接口](runtime/05-jni-core.md) | 15.1～15.15 | 调用模型、引用、对象、类、字段、方法、数组、字符串、Monitor、JavaVM |
| [JNI 回调](runtime/06-jni-callbacks.md) | 15.16 | callback 注册、GlobalRef、jmethodID 缓存、线程切换和异常传播 |
| [Guest Native Library](runtime/07-native-libraries.md) | 16 | ELF、加载、RegisterNatives、namespace、ABI、native thread、卸载 |
| [Guest Binder](runtime/08-binder.md) | 17 | Binder domain、Parcel、ServiceManager、AIDL、transaction、death、FD |
| [Guest Service Runtime 设计](service-runtime-design.md) | 补充 | started/bound service、startId、前台服务、进程域与验收矩阵 |
| [Guest Native Machine VM 主计划](guest-native-machine-vm-design.md) | 补充 | 决策、阶段门槛、执行闭环与完成标准 |
| [Guest Native Machine VM 技术规格](guest-native-machine-vm-reference.md) | 补充 | 自管 ELF、AArch64 CPU、JNI/syscall、自修改与合规验收 |
| [完整平台运行时实施文档](nativevm-full-runtime-implementation.md) | 补充 | 完整 Bionic、pthread/TLS、signal、JNI、JIT/SMC 与平台回归计划 |
| [Guest Native / Bionic 缺口清单](guest-native-bionic-gap-checklist.md) | 补充 | 当前 Native/Bionic 未实现、桩和部分实现项，以及实施优先级 |
| [当前实施状态](current-status.md) | 补充 | 2026-12-06 as-built、MCP 导入回归、测试入口、已知边界 |
| [Host、UI 与设备 Bridge](runtime/09-bridge.md) | 18 | Host、Surface/Input、媒体、音频、视频和传感器 Bridge |
| [Android Framework 与安装预热](runtime/10-framework-and-warmup.md) | 19～20 | Application、Activity、首帧、兼容矩阵、静态预热 |
| [标准启动主线](runtime/11-startup-pipeline.md) | 21 | S0～S7 启动阶段及完整启动检查范围 |
| [关键算法](runtime/12-key-algorithms.md) | 22 | FindClass、DefineClass、DoCall、Binder、Coroutine、首帧、JNI、GC、callback |
| [诊断、测试与实施验收](runtime/13-diagnostics-tests-and-delivery.md) | 23～26 | 诊断、语义对照测试、里程碑 M1-M5、实施顺序和完成标准 |
| [实施 API 清单](runtime/14-implementation-api-checklist.md) | 附录 | M1/M2 API 语义清单、动态加载 API 清单、既有实现差距情报 |

## 推荐阅读路径

首次阅读：

1. [基础架构与交付边界](runtime/01-foundation.md)
2. [Guest 内存与 GC](runtime/02-memory-gc.md)
3. [Bootstrap、Classpath、Session 与 ClassLinker](runtime/03-bootstrap-and-class-loading.md)
4. [原生协程运行时](runtime/04-coroutine-runtime.md)
5. [JNI 核心接口](runtime/05-jni-core.md)

实现启动链路：

1. [Bootstrap、Classpath、Session 与 ClassLinker](runtime/03-bootstrap-and-class-loading.md)
2. [原生协程运行时](runtime/04-coroutine-runtime.md)
3. [JNI 回调](runtime/06-jni-callbacks.md)
4. [Guest Native Library](runtime/07-native-libraries.md)
5. [Android Framework 与安装预热](runtime/10-framework-and-warmup.md)
6. [标准启动主线](runtime/11-startup-pipeline.md)

验收和排障：

1. [关键算法](runtime/12-key-algorithms.md)
2. [诊断、测试与实施验收](runtime/13-diagnostics-tests-and-delivery.md)
3. [实施 API 清单](runtime/14-implementation-api-checklist.md)

## 当前实现快照（as-built，2026-12-05）

本手册正文是行为规格。截至 2026-12-05，已落地的关键实现：

- 核心 VM / 普通 APK 启动主链 / 生命周期 / 首帧提交链路可用（证据见根
  `README.md` §0）；
- Guest Native VM：独立测试 APK 内 arm64 ELF 由自研 loader、地址空间、
  AArch64 CPU 和 Guest JNI runtime 执行；`JNI_OnLoad` 返回 1.6，
  Guest native/JNI fixture 22 项通过；
- x86_64 Android 构建从导入 APK 选择 `lib/x86_64`，由同 ABI native backend
  执行；JNI_OnLoad、RegisterNatives 和 native 导出调用已进入导入 APK 回归；
- 设备 Guest native 路径不使用宿主 `dlopen/dlsym`，失败不回退宿主执行；
- 解释器 native 派发由 `VMState` 持有，不注册进程级 Hook；
- UI Bridge 当前实现为 **ViewSnapshot/ViewPatch + 宿主真控件物化**
  （规格 18.3 的 P1 落地形态，见 [09 章 18.8](runtime/09-bridge.md)
  与 [10 章 19.7](runtime/10-framework-and-warmup.md)）；
- widget 兼容批次（Toolbar / DrawerLayout / AutoCompleteTextView /
  DatePicker / TimePicker / PopupMenu / PopupWindow / 交互回灌）清单见
  [14 章 §32](runtime/14-implementation-api-checklist.md)；
- APK 导入统一经设备内 MCP：上传、安装、列表、启动和删除均走 HTTP MCP 工具；
- 属性动画、帧动画、布局动画、XML interpolator/pathData、PathMotion、
  Path/PathMeasure、`Property<T,V>`、`ofObject`、非 View ObjectAnimator、
  AnimatorSet 编排和宿主 Skia Path 光栅化均已接线；
- 滚动、Insets 读取与回调、无障碍状态、`fitsSystemWindows` 和普通 APK
  常驻会话已经进入导入 APK 回归；
- 里程碑与设备验证记录见
  [13 章 26.1](runtime/13-diagnostics-tests-and-delivery.md)。
- 完整当前边界和测试矩阵见 [当前实施状态](current-status.md)。

## 权威基线

- 语义以 Android/ART 原生行为为准。ART 源码快照为对照参考：commit
  `b753cf97923c3695338d21466fa14c57b480a59a`，branch `26Q2-release`
  （本地 checkout，路径因环境而异；仓库内不含快照）。
- 实现为全自研：Guest 对象和类状态由自研 VM Core 管理，`libdexvm.so`
  持有生命周期；语义分歧以 Android 原生为准修正。
- runtime-libs 是 Guest boot classpath 的组成部分（既有兼容层，可复用为
  boot classpath，不作约束）。
- Guest 并发实体与 Guest Thread 一一对应，并由原生协程 Carrier 执行。
- Bridge 负责 MV 与宿主之间的 ABI、Binder、文件、UI、媒体和传感器交互。
- 启动完成以 launcher Activity 提交 Guest 首帧并进入 Interactive 为准。
