# android-vm

`android-vm` 是一个运行在 Android 应用内的 Guest APK 运行时。

宿主应用 `com.dexvm.host` 负责 APK 导入、会话启动、MCP 自动化和真实 Android
控件物化；`libdexvm.so` 负责 Guest DEX、AArch64 ELF、JNI、Android Framework
语义、协程调度和 UI 树生成。

```text
APK
  -> MCP upload / install_app
  -> Guest Application / Provider / Activity
  -> DEX VM + Guest Native Machine
  -> ViewSnapshot / ViewPatch
  -> 宿主真实 View 树 + HWUI 出画
  <- 点击 / 文本 / 滚动 / 焦点 / 弹层输入回灌
```

本项目不把 Guest APK 交给宿主 ART 直接运行。DEX 解析、类链接、解释器、对象和
GC、JNIEnv/JavaVM、AArch64 指令执行、线程/TLS 与常用 syscall 均由项目自身实现。
ART 源码仅用于语义对照，不参与构建。

架构边界、一次性重构范围、验证记录和已知基线差异见
[`docs/architecture-refactor-baseline.md`](docs/architecture-refactor-baseline.md)。
运行时能力补齐范围、依赖顺序和验收矩阵见
[`docs/runtime-capability-completion.md`](docs/runtime-capability-completion.md)。
共享父进程的多 App task、Guest VM PID/UID 身份和状态隔离见
[`docs/multi-app-shared-process.md`](docs/multi-app-shared-process.md)。

## 当前状态

最近一次验证日期：2026-12-09。

| 能力 | 状态 |
| --- | --- |
| APK 上传、安装、替换、卸载 | 可用 |
| 普通 Guest APK 会话 | 可用 |
| 多 Guest App 任务切换 | 可用；共享 Android 父进程，Guest PID/PPID/UID 使用 VM 身份 |
| Application / Provider / Activity 生命周期 | 可用 |
| Guest 首帧、增量 ViewPatch | 可用 |
| 宿主真实 View 控件物化 | 可用 |
| 点击、文本、滚动、抽屉和弹层回灌 | 可用 |
| Guest DEX 解释执行 | 主链可用，Android/Java API 持续扩展 |
| Guest arm64 ELF | 主链可用，完整 ISA/Bionic 仍在扩展 |
| Guest x86_64 ELF | x86_64 宿主使用同 ABI Android native backend |
| MCP UI 自动化与截图 | 可用 |
| AArch64 JIT | ARM64 默认启用，覆盖当前 A64/NEON/故障回归 |

最近通过的主要验证：

- `:app:assembleDebug`
- `:target-app:assembleDebug`
- `:app:lintDebug`
- 核心 VM 测试
- dirty-reference 与 ASAN 回归
- Native ABI 审计和 Guest Native fixtures
- JNI full/deep/shell 测试
- UI Bridge 协议、首帧、真实控件、点击和 render 回归
- MuMu 上 A/B 两个 Guest App 同时运行、切回后计数保持和 Guest PID/PPID/UID 身份一致
- runtime class 覆盖与内建类清单一致性
- 非无头 API 36 arm64 模拟器上的导入 APK 完整回归

设备回归覆盖：

```text
install
  -> launch
  -> lifecycle
  -> firstFrame.present
  -> host View materialization
  -> replace
  -> relaunch
  -> input_swipe
  -> screenshot PNG
```

这不是“任意 APK 自动兼容”的承诺。当前完成度以已建模 API、fixture 和设备测试
为准，不针对包名、厂商、加固、加密或反调试产品添加特判。

## 核心架构

```text
com.dexvm.host
  MainActivity / Guest viewport / MCP
          |
          | JNI
          v
libdexvm.so
  AppProcessManager
    app A: Heap / ClassLinker / VMState / SessionState
    app B: Heap / ClassLinker / VMState / SessionState
          |
  runtime contract
    |
    +-- DEX VM
    |     ClassLinker
    |     Interpreter
    |     Object / Heap / GC
    |     Exception
    |     JNI
    |     GuestTask / Carrier
    |
    +-- Guest Native Machine
    |     AArch64 CPU
    |     Guest ELF loader
    |     Guest JNIEnv / JavaVM
    |     pthread / TLS / futex / signal
    |     syscall / FD / mmap
    |
    +-- Android Framework semantics
          Activity / Window / View
          Resources / LayoutInflater
          Binder / Content / Media

ViewSnapshot / ViewPatch
          |
          v
UiBridgeMaterializer
  real android.view.View tree
  input bridge back to Guest listeners
```

### 分层职责

- `dexvm_dex`：DEX 文件、字节码、opcode、校验和 MUTF-8。
- `dexvm_memory`：非移动 mark-sweep 堆和对象句柄。
- `dexvm_runtime`：类链接、解释器、异常、GC、内建类和 Java API。
- `dexvm_nativevm`：Guest 地址空间、ELF、AArch64 CPU、syscall、线程和 signal。
- `dexvm_apk_resources`：APK、DEX 字节、Manifest、ARSC/AXML 和资产读取。
- `dexvm_classpath`：loader registry、DexPathList 和 dex 归属。
- `dexvm_framework`：Activity、Window、View、资源和渲染语义。
- `dexvm_bridge`：Guest snapshot presenter、UI bridge 协议和宿主输入回灌。
- `dexvm_contract`：最终组合根，向宿主提供 JNI contract。

### VM 状态所有权

已迁移的 Service、Theme、DisplayMetrics fallback、View listener、系统服务单例、
IntentFilter、Fragment/Window/Inflater 和 draw 命令 side table 由
`app/src/main/cpp/vm/runtime_state.h` 中的 `GuestVmState` 持有。

`GuestVmState` 与当前 `VMState` 和 heap 同生命周期，避免旧会话的 `VObject*`
进入新会话。`framework_view.cc` 的展示态属性、ViewTreeObserver、焦点/动画
侧表以及消息循环的 Looper/Message 池均已迁入该状态对象。

多应用任务由 `runtime_session/app_process_manager.*` 在 VM 内管理。桌面返回
不会销毁当前 Guest app 的 VM；打开另一个 app 会创建独立 `AppProcess`，并可
从桌面应用网格切回。宿主始终只维护一个 `MainActivity` 和一个前台显示槽。
各 App 使用独立 Heap、ClassLoader、VMState、帧队列和输入队列。Guest 的
`Process.myPid()/myUid()`、`Os.getpid()/getppid()/getuid()`、native
`getpid()/getppid()/getuid()` 和 `/proc/self/status` 使用 VM 身份；A/B 的父 PID
都是 VM init `10000`，UID 分别分配。Android `ps`、宿主侧 `/proc/<PID>` 和宿主
`::getpid()` 看到的仍是同一个真实父进程。VM PID/UID 不暴露宿主身份，也不代表
独立 OS 进程或文件权限隔离。完整说明见
[`docs/multi-app-shared-process.md`](docs/multi-app-shared-process.md)。

## 仓库结构

| 路径 | 内容 |
| --- | --- |
| `app/` | 宿主 Android 应用、MCP、Java bridge、C++ VM 与 `libdexvm.so` |
| `app/src/main/cpp/dex/` | DEX 解析、校验和 opcode |
| `app/src/main/cpp/memory/` | Heap 和对象内存 |
| `app/src/main/cpp/core/` | VM、内建类、Android Framework 语义和 VM state |
| `app/src/main/cpp/coroutine/` | GuestTask、Fiber 和 Carrier |
| `app/src/main/cpp/guest_jni/` | Guest JNIEnv/JavaVM、handles 和 reflection |
| `app/src/main/cpp/native_binding/` | Guest JNI 与 native machine 适配 |
| `app/src/main/cpp/contract/` | Host JNI contract 和薄适配 |
| `app/src/main/cpp/diagnostics/` | 设备考卷与诊断入口 |
| `app/src/main/cpp/core/builtins_api/` | Java builtins 按域拆分的内部声明 |
| `app/src/main/cpp/core/framework_api/` | Android framework 按域拆分的内部声明 |
| `app/src/main/cpp/nativevm/` | ELF、Guest 地址空间、AArch64、Bionic 与 syscall |
| `app/src/main/cpp/classpath/` | loader registry 与 dex 归属 |
| `app/src/main/cpp/apk_resources/` | APK、Manifest、ARSC/AXML、zip 字节读取 |
| `app/src/main/cpp/binder/` | Guest Binder |
| `app/src/main/cpp/framework/` | 生命周期、measure/layout/draw/present |
| `app/src/main/cpp/bridge/` | UI、输入和宿主能力桥 |
| `app/src/main/java/com/dexvm/host/` | Activity、MCP、View 物化和平台 bridge |
| `runtime-libs/` | Guest boot classpath Java 源码，构建为 `runtime.dex` |
| `target-app/` | 独立语义与 UI 测试 APK |
| `tools/` | 主机侧和设备侧测试入口 |
| `reference/` | 本地 ART 对照源码快照，不参与构建 |

## 构建

环境要求：

- macOS
- Android Studio
- Android SDK 35
- Android SDK Platform Tools
- 可用的 Android NDK/CMake 配置
- Android Studio 自带 JDK，或兼容的 JDK

构建宿主和测试 APK：

```bash
JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home' \
./gradlew :app:assembleDebug :target-app:assembleDebug
```

产物：

```text
app/build/outputs/apk/debug/app-debug.apk
target-app/build/outputs/apk/debug/target-app-debug.apk
```

运行 Android Lint：

```bash
JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home' \
./gradlew :app:lintDebug
```

## 运行

启动本地非无头模拟器：

```bash
"$HOME/Library/Android/sdk/emulator/emulator" \
  -avd NestSpace_API_36_16G \
  -no-snapshot-save \
  -gpu auto
```

安装宿主：

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.dexvm.host/.MainActivity
```

Debug 宿主在设备内提供 MCP HTTP 服务，端口为 `18765`：

```bash
adb forward tcp:18765 tcp:18765
```

上传测试 APK：

```bash
curl -X POST \
  --data-binary @target-app/build/outputs/apk/debug/target-app-debug.apk \
  'http://127.0.0.1:18765/upload?filename=target-app-debug.apk'
```

上传响应中的 `upload_id` 可用于 `install_app`。主要 MCP 工具：

```text
device_status
list_apps
app_info
install_app
launch_app
stop_app
uninstall_app
pull_app
input_tap
input_swipe
input_text
input_key
dump_ui
find_ui
tap_ui
screenshot
read_logs
get_properties
wait_for_ui
bug_report
```

例如启动已安装应用并等待首帧：

```json
{
  "jsonrpc": "2.0",
  "id": 1,
  "method": "tools/call",
  "params": {
    "name": "launch_app",
    "arguments": {
      "package": "com.coke.target",
      "wait_for_ui": true,
      "timeout_ms": 60000
    }
  }
}
```

## 测试

主机侧核心测试：

```bash
JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home' \
./tools/core_tests.sh

JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home' \
./tools/hygiene_tests.sh

JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home' \
./tools/nativevm_tests.sh

./tools/app_process_manager_tests.sh
```

JNI 测试：

```bash
./tools/jni_full_tests.sh
./tools/jni_deep_tests.sh
./tools/jni_shell_tests.sh
```

UI、render 和 runtime class 覆盖：

```bash
UI_BRIDGE_DEVICE=emulator-5554 ./tools/ui_bridge_tests.sh
./tools/render_tests.sh
./tools/runtime_coverage_tests.sh
```

设备导入 APK 完整回归：

```bash
IMPORTED_APK_DEVICE=emulator-5554 ./tools/imported_apk_tests.sh
```

成功时最后输出：

```text
IMPORTED APK TEST PASS
```

常用日志标签：

```text
DexVmProgress
DexVmFindMiss
DexVmDefineFail
DexVmThrow
DexVmUiBridge
DexVmViewSemantics
DexVmFont
DexVmMcp
```

## 设计约束

1. Android/AOSP 可观察语义是唯一验收标准。
2. 能用 `runtime-libs` Java 源码表达的能力不放进 native。
3. VM 只负责必须由运行时管理的能力。
4. 宿主真实能力通过显式 bridge 暴露，不使用静默假实现。
5. View 一旦物化为宿主控件，measure/layout 由宿主 Android 负责。
6. `builtin_classes.def` 是内建类的单一事实源。
7. 内建类排除按精确类名匹配；嵌套类只有显式列入清单时才排除。
8. Guest `.so` 不通过宿主 `dlopen/dlsym` 执行。
9. Guest VM state 不跨 heap 生命周期复用。
10. 不针对特定包、厂商或加固产品添加业务特判。

## 已知边界

当前仍需继续补齐的主要能力：

- 完整 AArch64 ISA、浮点/原子/SIMD 边界和 AArch64 JIT
- 完整 Bionic/VFS 权限模型
- 完整 pthread、TLS、signal、JNI CheckJNI 与跨线程引用边界
- 完整 `DT_NEEDED` 依赖图、平台 NDK 库和 libc++
- Surface、TextureView、GL/SurfaceTexture bridge
- 完整 IME、系统栏控制器和无障碍事件流
- 完整 Service Runtime 状态机
- 大型第三方 APK 的完整指令、线程、异常和系统服务覆盖

这些边界的共同判断方式仍然是：先确认 Android 原生行为，再修复通用运行时语义。

## 文档约定

本文件是项目总览；专题设计见 `docs/` 下对应文档。实现细节以源码、测试脚本和
MCP tool schema 为准。
第三方 ART 参考快照和 OpenJDK 法律声明保留各自原始说明，不属于项目文档。
