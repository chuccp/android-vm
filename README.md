**README 语言 / Languages:** [简体中文](README.md) · [English](README.en.md) · [日本語](README.ja.md) · [繁體中文](README.zh-TW.md)

**直执行方案 / Direct execution plan:** [简体中文](docs/direct-execution-plan.md) · [English](docs/direct-execution-plan.en.md) · [日本語](docs/direct-execution-plan.ja.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md)

# nestVM

NestVM 是一个运行在 Android 应用进程内的 Guest APK 运行时。它不把 Guest APK
交给宿主 ART 直接执行，而是自行提供 DEX 解释执行、对象与 GC、JNI、Guest
Native、Android Framework 语义和 UI 场景桥接。

项目的最终兼容目标是运行未经修改的 Android APK。不得依赖修改 APK、包名特判、
类名特判或提前注入应用专用补丁来获得运行能力；未覆盖的 API、syscall、Native
ABI 和 UI 行为统一作为兼容性缺口持续补齐。

```text
Guest APK
  -> DEX / Manifest / Resources 解析
  -> Application / Provider / Activity 生命周期
  -> DEX 执行与 Guest Native 执行
  -> SceneFrame / ScenePatch
  -> 宿主 Canvas 与平台 View 代理
  <- 触摸 / 键盘 / IME / 控件事件
```

当前仓库是可运行的 VM 宿主、Guest 基础运行时、目标测试 APK 和一组设备验收
工具的集合。实现边界与扩展方式见 [框架文档](docs/framework.md)。

## 当前能力

- APK 导入、替换、卸载和应用目录管理。
- Guest DEX 解析、类加载、解释执行、异常、对象模型、堆和 mark-sweep GC。
- Application、Provider 和 launcher Activity 生命周期。
- Guest ELF 加载、AArch64 执行器、JNIEnv/JavaVM、pthread、TLS、signal 与常用
  syscall。
- 一个 Guest Java 线程对应一个宿主 OS 线程，支持阻塞 native handoff、JNI attach 与 GC safepoint。
- Guest View 遍历、measure/layout/draw、Scene 全量帧和增量 patch。
- 点击、长按、文本、IME、滚动、抽屉、选择器、Surface 和平台控件回灌。
- TCP/UDP/DNS/TLS、NetworkInterface、Connectivity 和 Wi-Fi 状态投影。
- 宿主蓝牙 adapter 与 bonded device 快照，以及真实传感器事件桥。
- 字体、Skia path、Toast、通知、Popup 等宿主能力桥。
- 设备内 MCP HTTP 服务，用于安装、启动、输入、UI 查询、截图和日志读取。
- `arm64-v8a` 与 `x86_64` 构建目标。

当前能力由已建模 API、兼容性矩阵、fixture 和设备回归共同衡量。未通过项属于
待补齐的实现缺口，不作为项目范围外的 APK 被排除。

## 架构概览

```text
com.nestvm.host
  MainActivity / HostShell
  ApkCatalog
  SurfaceHost / SceneView
  Host platform bridges
  MCP control plane
          |
          | NativeBridge + JNI
          v
libnestvm.so
  AppProcessManager / SessionState
    |
    +-- DEX 运行时
    |     DexFile / ClassLinker / Interpreter
    |     Object Model / Heap / GC
    |     Guest OS thread / Looper
    |
    +-- Guest Native
    |     ELF / Address Space / A64 CPU
    |     JNIEnv / pthread / TLS / signal
    |     fd / vfs / io / event / net syscall
    |
    +-- Android Framework
          Lifecycle / View / Resources
          LayoutInflater / Canvas / Dialog
          ViewSnapshot -> Scene protocol
```

宿主通过 `SCN1` Scene 协议取得 Guest UI。首帧为全量场景，后续通常为增量
补丁；宿主在 revision 不匹配时重新请求全量 snapshot。

## 仓库结构

| 路径 | 内容 |
| --- | --- |
| `app/` | Android 宿主、MCP、UI、平台桥和 `libnestvm.so` 源码 |
| `runtime-lib/` | Guest Java/Android 基础 API，构建为 `android-base.apk` |
| `target-app/` | 带 AndroidX、三方库和 Native fixture 的目标测试 APK |
| `app/src/main/cpp/dex/` | DEX 文件、指令和 MUTF-8 |
| `app/src/main/cpp/core/` | 对象、类加载、解释器、内建类和 Framework 语义 |
| `app/src/main/cpp/nativevm/` | Guest ELF、A64 CPU、syscall、线程和 TLS |
| `app/src/main/cpp/vm_jni/` | Guest JNIEnv、JavaVM、handle 和反射 |
| `app/src/main/cpp/bridge/` | ViewSnapshot、输入桥与 Scene 编解码 |
| `app/src/main/cpp/runtime_session/` | App 进程、窗口、会话和展示状态 |
| `tools/` | 构建、边界检查、设备测试和诊断脚本 |
| `docs/framework.md` | 当前实现的详细框架说明 |
| `docs/ui-architecture.md` | UI 最终架构规范、组件边界和兼容性验收要求 |
| `docs/platform-capabilities.md` | 网络、蓝牙、传感器、GPS 和系统能力规范 |
| `docs/runtime-implementation.md` | Guest 运行时实施文档：去协程化、OS 线程与当前已知缺口 |
| `docs/direct-execution-plan.md` | Guest Native 直执行现状与迁移方案（简体中文；可切换 English / 日本語 / 繁體中文） |

顶层 `multi-app-a/`、`multi-app-b/` 当前没有加入根
`settings.gradle.kts`，不属于默认 Gradle 构建图。

## 环境要求

- Android Studio 或可用的 Android Gradle Plugin 9.3.0 工具链。
- Android SDK Platform 35（宿主模块）和 SDK Platform 37（`target-app`）。
- Android NDK 和 CMake 3.22.1。
- JDK 17 或更高版本，具体下限以当前 Android Gradle Plugin 要求为准。
- 运行设备最低为 Android 12（API 31）。
- PowerShell 或 Bash，用于运行对应平台的工具脚本。

项目使用 Gradle 9.6.0，并启用 Gradle 并行构建与缓存。SDK 路径由
`local.properties`、`ANDROID_SDK_ROOT` 或 `ANDROID_HOME` 提供。

## 构建

Windows PowerShell：

```powershell
.\gradlew.bat :runtime-lib:assembleDebug
.\gradlew.bat :app:assembleDebug
.\gradlew.bat :target-app:assembleDebug
```

Linux/macOS：

```bash
./gradlew :runtime-lib:assembleDebug
./gradlew :app:assembleDebug
./gradlew :target-app:assembleDebug
```

`runtime-lib` 会先生成 Guest 基础 APK，`app` 再把它复制为宿主 asset
`android-base.apk`。构建或安装 `:app` 时通常不需要单独安装 `runtime-lib`。

安装宿主：

```powershell
adb install -r .\app\build\outputs\apk\debug\app-debug.apk
```

默认应用 ID 为 `com.nestvm.host`，桌面名称是 `NestVM Host`。

## 运行 Guest APK

1. 启动 `NestVM Host`。
2. 点击桌面中的 `+`，通过系统文件选择器导入 APK。
3. 导入完成后点击应用图标。
4. 启动阶段显示 VM 进度日志；首帧就绪后切换到 Guest Scene。
5. 返回桌面会保留仍存活的 Guest 任务，再次点击可切回。

导入的 APK 存放在宿主应用目录 `files/apps/`。UI 导入最终也通过设备内 MCP 的
`/upload` 和 `install_app` 链路完成，避免绕过 VM 的应用目录管理。

## MCP 自动化

宿主启动后会拉起本地 MCP HTTP 服务，默认监听：

```text
http://0.0.0.0:18765/mcp
```

通过 USB 转发到工作站：

```powershell
adb forward tcp:18765 tcp:18765
Invoke-RestMethod http://127.0.0.1:18765/health
```

Linux/macOS 对应命令：

```bash
adb forward tcp:18765 tcp:18765
curl http://127.0.0.1:18765/health
```

常见 MCP 工具：

| 工具 | 用途 |
| --- | --- |
| `device_status` | VM、显示和当前会话状态 |
| `list_apps` / `app_info` | 应用目录与元数据 |
| `install_app` / `uninstall_app` | 安装与卸载 |
| `launch_app` / `stop_app` | 启动与停止 Guest 应用 |
| `input_tap` / `input_swipe` / `input_text` | 输入自动化 |
| `dump_ui` / `find_ui` / `tap_ui` / `accessibility_action` | UI 树查询、操作与无障碍 action 回灌 |
| `screenshot` / `read_logs` / `bug_report` | 截图、日志和诊断 |

示例客户端配置见 [`mcp.example.json`](mcp.example.json)：

```json
{
  "mcpServers": {
    "android-vm": {
      "url": "http://127.0.0.1:18765/mcp"
    }
  }
}
```

不要将 `18765` 端口直接暴露到不可信网络。MCP 服务具备安装 APK、发送输入、
读取截图和日志等设备控制能力。

## 测试

先确认相关 APK 已构建，再选择测试范围：

```powershell
# 列出可推送的 NativeVM 设备测试套件
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1 -ListSuites

# 运行默认设备套件
powershell -ExecutionPolicy Bypass -File .\tools\device_tests.ps1
```

常用脚本位于 `tools/`：

- `core_tests.sh`：解释器与核心 VM 冒烟。
- `gc_tests.sh`、`gc_auto_tests.sh`：GC 回归。
- `jni_full_tests.sh`、`jni_deep_tests.sh`：JNI ABI 与功能。
- `nativevm_tests.sh`：ELF、A64、线程、syscall 和 signal。
- `thread_wait_tests.sh`：OS 线程与等待原语回归。
- `lifecycle_tests.sh`、`scene_protocol_tests.sh`：生命周期与 Scene 协议。
- `render_tests.sh` 保留为兼容入口，转调 Scene host 验收。
- `scene_runtime_tests.sh`：SCN1 v12 Java 编解码、模型与 SceneStore 自测。
- `scene_runtime_tests.ps1`、`scene_accessibility_tests.ps1`、`scene_overscroll_test.ps1`、`scene_plugin_tests.ps1`、`scene_picker_tests.ps1`、`scene_performance_tests.ps1`、`scene_stability_tests.ps1`：Scene 设备端运行态、无障碍、滚动权威、插件定位、选择器输入、性能与会话稳定性验收（需要 PowerShell）。
- `choreographer_tests.ps1`：Guest Choreographer 帧回调、取消、延迟和 `View.postOnAnimation` 设备验收（需要 PowerShell）。
- `window_identity_tests.ps1`：Activity/Dialog 窗口身份、processId/windowId/contentKind 和窗口切换清理的设备验收（需要 PowerShell）。
- `scene_multiapp_tests.ps1`：多 App 切换后的 Scene 清空、Surface 插件输入与 AccessibilityNodeProvider action 回灌验收；会自动调用 `build_minimal_second_app.sh` 构建临时第二 App（需要 PowerShell、bash 与 Android SDK）。
- `mcp_http_tests.ps1`：MCP 安装、启动、UI 查询与截图链路。
- `architecture_boundaries.sh`：模块 include 边界检查，运行环境需要 `rg`。

部分脚本依赖本机 C++ 编译器、Android SDK/NDK、在线设备或
`app/src/main/cpp/tests/out/` 中的预生成 fixture。具体输入直接查看脚本头部。

## 当前边界

- 项目目标是直接运行未经修改的 APK；当前测试通过率表示阶段性覆盖，未通过项
  必须进入兼容性缺口清单并补齐。
- Guest App 不是独立 OS 进程；PID、UID、父子进程和 PGID 主要属于 VM 语义投影。
- 多个 Guest App 可以保留任务，但宿主当前只有一个前台显示槽；要增强真正的并行
  推进，还需要继续收紧进程绑定与共享状态。
- 宿主最低 API 为 31，目标 API 为 35；`target-app` 的 API 26 配置不代表宿主
  支持范围。
- 未建模 API、syscall 或 Native 语义应显式失败，不应静默回退到宿主 ART/JVM。
- Scene、JNI、输入和平台桥都有版本或长度约束，修改协议时需要同步 C++、Java
  和测试。

## 进一步阅读

- [当前框架说明](docs/framework.md)
- [Guest Native 运行时](docs/native-runtime.md)
- [Guest 运行时实施文档（去协程化与已知缺口）](docs/runtime-implementation.md)
- [Guest Native 直执行现状与迁移方案](docs/direct-execution-plan.md)（[English](docs/direct-execution-plan.en.md) · [日本語](docs/direct-execution-plan.ja.md) · [繁體中文](docs/direct-execution-plan.zh-TW.md)）
- [UI 架构规范（最终版）](docs/ui-architecture.md)
- [平台能力框架](docs/platform-capabilities.md)
- [Native 接口](app/src/main/java/com/nestvm/host/NativeBridge.java)
- [宿主入口](app/src/main/java/com/nestvm/host/ui/MainActivity.java)
- [VM 初始化与生命周期](app/src/main/cpp/contract/host_jni/runtime_contract.cpp)
- [多 App 与 SessionState](app/src/main/cpp/runtime_session/app_process_manager.h)
- [DEX 解释器](app/src/main/cpp/core/interpreter.cc)
- [Scene 协议](app/src/main/cpp/bridge/scene_protocol.h)
- [MCP 工具目录](app/src/main/java/com/nestvm/host/mcp/McpToolCatalog.java)
