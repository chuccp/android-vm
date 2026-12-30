**README 语言 / Languages:** [简体中文](README.md) · [English](README.en.md) · [日本語](README.ja.md) · [繁體中文](README.zh-TW.md)

# NestVM

**在 Android 应用里运行 Android 应用。**

NestVM 是一个运行在普通 Android 应用进程内的 Guest APK 运行时。Guest APK
不需要修改，也不交给宿主 ART 执行；NestVM 自己提供 DEX 解析与执行、对象与
GC、JNI、Guest Native、Android Framework 语义和 UI 场景桥接。

它不是跨架构模拟器：在 ARM64 宿主上，Guest Java 由 VM 执行，符合条件的
Guest Native 代码可以直接在手机 CPU 上运行，其余部分由 A64 JIT 兜底。

## 特性

- **运行未修改的 APK**：通过应用内导入，不依赖修改 APK、包名特判、类名特判
  或事先注入的专用补丁。
- **独立运行时**：DEX 解析、类加载、解释执行、Java JIT、异常、对象模型、
  对象堆和 mark-sweep GC 都由 NestVM 提供。
- **Guest Native 支持**：加载 ELF，提供 AArch64 执行、JNIEnv/JavaVM、
  pthread、TLS、signal 和常用 syscall；普通模块可直执行，加固或运行期
  生成代码的模块回退 A64 JIT。
- **Android Framework 语义**：Application、Provider、Activity 生命周期，
  View 树、资源、Canvas、字体、对话框等。
- **完整 UI 回路**：Guest View 的 measure/layout/draw 通过 Scene 协议输出，
  支持首帧全量和后续增量补丁；点击、长按、文本、IME、滚动、Surface 和
  平台控件事件回到 Guest。
- **系统能力桥接**：TCP/UDP/DNS/TLS、NetworkInterface、Connectivity、
  Wi-Fi 状态、蓝牙、传感器、通知、Toast、Popup 等。
- **多任务**：多个 Guest App 可以保留会话并切换，宿主只有一个前台显示槽。
- **自动化控制面**：内置设备内 MCP HTTP 服务，可用于安装、启动、输入、
  UI 查询、截图和日志读取。

## 工作原理

```text
Guest APK
  -> Manifest / Resources / DEX / Native ELF 解析
  -> NestVM 运行时
       DEX 解释执行 + Java JIT
       对象模型 / GC / 线程 / JNI
       Guest Native：直执行或 A64 JIT
  -> Android Framework 语义
  -> SceneFrame / ScenePatch
  -> 宿主 Canvas 与平台 View 代理
  <- 触摸 / 键盘 / IME / 控件事件
```

- Guest Java 和 Guest Native 都运行在宿主应用进程内；宿主 ART 不执行
  Guest APK 的代码。
- Guest Native 根据模块能力选择执行方式：符合直执行条件的模块直接以 ARM64
  机器码运行，涉及加固、自修改或运行期生成代码的模块保留在 A64 JIT 路径。
- Guest UI 不直接操作宿主界面；Guest 生成 Scene 场景，宿主负责显示和输入
  回灌。网络、蓝牙、传感器等能力由宿主平台桥提供。
- 兼容性通过通用 API 覆盖和回归测试持续补齐，不针对具体应用做特殊分支。

## 当前边界

- 项目仍在持续开发中。当前测试通过率代表阶段性覆盖，未覆盖的 API、syscall、
  Native ABI 和 UI 行为都属于兼容性缺口，后续继续补齐。
- Guest App 不是独立的 OS 进程；Guest PID、UID、父子进程和 PGID 主要属于
  VM 语义投影。本项目不是用于隔离不可信应用的安全沙箱。
- 多个 Guest App 可以保留任务，但当前宿主只有一个前台显示槽。
- 目标宿主是 Android 12（API 31）及以上的 ARM64 设备。

## 快速开始

构建需要 Android SDK/NDK 和 JDK 17 或更高版本。

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
```

`runtime-lib` 生成 Guest 基础 APK，`app` 构建时会把它打包为宿主资源
`android-base.apk`。

安装宿主：

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

使用流程：启动 `NestVM Host`，点击 `+` 选择 APK，导入后点击应用图标启动。
Guest 启动期间显示 VM 进度日志，首帧就绪后进入 Guest UI。

## 仓库结构

| 路径 | 内容 |
| --- | --- |
| `app/` | Android 宿主、MCP、UI、平台桥和 `libnestvm.so` |
| `runtime-lib/` | Guest Java/Android 基础 API，构建为 `android-base.apk` |
| `target-app/` | 带 AndroidX、三方库和 Native fixture 的测试 APK |
| `tools/` | 构建、边界检查、设备测试和诊断脚本 |
| `mcp.example.json` | MCP 客户端配置示例 |

自动化调用配置见 [`mcp.example.json`](mcp.example.json)。不要把 MCP 服务端口
暴露到不可信网络；它具备安装 APK、输入、截图和读取日志等设备控制能力。
