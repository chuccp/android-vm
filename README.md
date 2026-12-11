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
`runtime-lib` 与 native 的职责边界及剩余拆分项见
[`docs/lib-boundary-audit.md`](docs/lib-boundary-audit.md)。
VM DEX 与宿主能力的锁定分层、facade、handle、HostView 和验收门禁见
[`docs/vm-host-seam-architecture.md`](docs/vm-host-seam-architecture.md)。
Go 风格 GMP 多 Carrier 协程、work stealing、Safepoint 和 fiber 栈策略的
最终方案见
[`docs/multi-carrier-coroutine-implementation.md`](docs/multi-carrier-coroutine-implementation.md)。

快速导航：[当前状态](#当前状态) · [构建](#构建) · [运行](#运行) ·
[MCP 自动化](#mcp-自动化) · [测试](#测试) · [故障排查](#故障排查) ·
[已知边界](#已知边界)

## 当前状态

最近一次验证日期：2026-12-11。

| 能力 | 状态 |
| --- | --- |
| APK 上传、安装、替换、卸载 | 可用 |
| 普通 Guest APK 会话 | 可用 |
| 多 Guest App 任务切换 | 可用；共享 Android 父进程，Guest PID/PPID/UID 使用 VM 身份 |
| Java Thread 家族 | `Thread`/`ThreadGroup`/UEH/ThreadLocal/LockSupport/ThreadLocalRandom 由 runtime-lib 持有；native 只保留 GuestTask、monitor、park/wake seam |
| Application / Provider / Activity 生命周期 | 可用 |
| Guest 首帧、增量 ViewPatch | 可用 |
| 宿主真实 View 控件物化 | 可用 |
| 点击、文本、滚动、抽屉和弹层回灌 | 可用 |
| Guest DEX 解释执行 | 主链可用，Android/Java API 持续扩展 |
| Guest arm64 ELF | 主链可用，完整 ISA/Bionic 仍在扩展 |
| Guest x86_64 ELF | x86_64 宿主使用同 ABI Android native backend |
| Guest native syscall / Bionic | FD、mmap、文件、事件、socket、clock/affinity 和进程身份主链可用 |
| Guest VFS / procfs/devfs | data/external/tmp root confinement、dirfd 和 Guest 视图投影可用 |
| Guest signal / 进程组 | thread/process signal、pending/mask/ucontext、fork/wait/kill 和 PGID 投影可用 |
| Manifest 权限快照 | requested/custom signature 权限、Guest PID/UID 检查和进程释放撤销可用 |
| MCP UI 自动化与截图 | 可用 |
| AArch64 JIT | ARM64 默认启用，覆盖当前 A64/NEON/故障回归 |

最近通过的主要验证：

- `:app:assembleDebug`
- `:target-app:assembleDebug`
- `:app:lintDebug`
- 核心 VM 测试
- dirty-reference 与 ASAN 回归
- Native ABI 审计和 Guest Native fixtures
- `./tools/nativevm_tests.sh` 完整通过
- syscall 模块拆分与 `./tools/architecture_boundaries.sh`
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
  HostApplication / NativeBridge
  ui/          MainActivity / shell / viewport / presentation
  runtime/     app task / session gateway / frame pump / generic surface
  scene/       Scene decoder / generic scene host / accessibility / media
  catalog/     APK catalog / import controller / bundled assets
  platform/    font / TLS / Skia / notification / popup / sensor / window bridge
  mcp/         HTTP JSON-RPC service and automation gateway
  diagnostics/ device exam and TLS self-test
  legacy/      retained old materializer golden reference only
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
    |     syscall/{dispatch,fd,vfs,io,event,net}
    |     Guest FD / mmap / procfs projection
    |
    +-- Android Framework semantics
          Activity / Window / View
          Resources / LayoutInflater
          Binder / Content / Media

SceneFrame / ScenePatch
          |
          v
scene.GuestSceneView
  generic Canvas rendering
  few platform proxy Views (Surface / Texture / WebView / editor)
  input and accessibility bridge back to Guest listeners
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
`getpid()/getppid()/getuid()/fork()/waitpid()/kill()/tgkill()`、
`getpgrp()/getpgid()/setpgid()` 以及 `/proc/self/{status,stat,fd}` 使用 VM 身份；
逻辑子 PID/PGID 只在创建它的 AppProcess 内映射，group signal/wait 不会落到
宿主机或其他 Guest App。A/B 的父 PID 都是 VM init `10000`，UID 分别分配。
Android `ps`、宿主侧 `/proc/<PID>` 和宿主 `::getpid()` 看到的仍是同一个真实
父进程。VM PID/UID/PGID 不暴露宿主身份，也不代表独立 OS 进程或文件权限隔离。
完整说明见
[`docs/multi-app-shared-process.md`](docs/multi-app-shared-process.md)。

### Guest Native 与 Bionic 现状

`guest_syscall.*` 已按职责拆分，避免继续维护单个超大分发文件：

| 模块 | 当前职责 |
| --- | --- |
| `syscall_dispatch.*` | AArch64 syscall 分发、clock/affinity、进程身份和基础系统调用 |
| `syscall_fd.*` | Guest FD 表、dup/fcntl、刷盘、fallocate、advice 和事件对象 |
| `syscall_vfs.*` | 路径解析、root confinement、stat/statfs、dirfd、link/chmod/chown |
| `syscall_io.*` | read/write、向量 I/O、mmap、sendfile/copy_file_range、openat2 |
| `syscall_event.*` | poll/ppoll、pselect、epoll、eventfd、timerfd 和 signalfd |
| `syscall_net.*` | socket、scatter-gather、mmsg 和 SCM_RIGHTS Guest FD 转换 |

AArch64 执行器也按职责拆分，`a64_cpu.cc` 只保留核心 `Step/Call` 分发：

| 模块 | 当前职责 |
| --- | --- |
| `a64_cpu.cc` | 核心调用循环、decoded block 和标量/访存主分发 |
| `a64_cpu_state.cc` | context、寄存器、条件码、stack 和 cancellation |
| `a64_cpu_fp.cc` | scalar FP、SIMD/NEON 和 atomic/exclusive 解释执行 |
| `a64_cpu_vector.cc` | pairwise/compare/narrow/long-multiply 等 SIMD helper |
| `a64_cpu_jit.cc` | 指令可编译性、native block codegen 和 fault trampoline |
| `a64_cpu_memory.cc` | Guest memory fault 和结构化解码访存 |
| `a64_cpu_internal.h` | 无状态编码、FP、SIMD 和 CRC helper |

当前 AArch64 扩展包括 FCSEL、RCP/SQRT estimate 与 reciprocal-step、SIMD
FMA/FMS、FP pairwise/reduction、带 FPSR/trap 提交边界的 vector FP
arithmetic、half normal/subnormal 分类、scalar fused FMA flags/trap、
scalar/vector min-max NaN payload/trap、FCMP/FCMPE 与 vector FP compare
invalid/trap、byte/halfword/pair CAS，以及更广的整数/FP NEON 原生 JIT
白名单。JIT 在 Guest FPCR 开启异常 trap 时会让对应 vector FP 指令退回共享
解释器，避免宿主 native trap 与半写目标寄存器语义分裂。

当前已覆盖的代表性语义：

- Guest VFS 先合成 Guest 绝对路径，再做词法规范化和宿主 `realpath` 检查；
  package data、external 和 `/tmp` 必须留在配置 root 内。
- `stat/statx/fstat/fstatfs` 和 UID/GID syscall 使用同一 Guest 身份投影，
  不泄漏宿主 app UID/GID。
- `/proc/self` 投影 status/stat/fd/task/maps/smaps/statm/limits/mounts/
  mountinfo/attr/current/cgroup，不读取宿主私有 data path。
- 文件 I/O 覆盖 `readv/writev/preadv/pwritev`、`copy_file_range`、
  `sendfile`、`fallocate`、`posix_fallocate/fadvise`、`fsync/fdatasync` 和时间戳。
- dirfd 入口覆盖 `openat/fstatat/faccessat2/readlinkat/mkdirat/mknodat/
  unlinkat/renameat2/linkat/symlinkat/fchmodat2/fchownat`。
- 事件入口覆盖 poll/ppoll、epoll/epoll_pwait2、eventfd、timerfd、signalfd
  以及虚拟 fd readiness。
- `close_range` 可批量关闭 Guest FD 或设置 `CLOEXEC`；不会越过 Guest FD 表。
- `openat2` 校验 Guest `open_how`、O_TMPFILE 和 resolve flags；`mknodat`
  只允许普通文件和 FIFO，CHR/BLK/SOCK 返回 `EPERM`。

仍会显式返回边界的场景包括：`ppoll/epoll_pwait2` 的非空 sigmask、
`close_range(CLOSE_RANGE_UNSHARE)`、`openat2(RESOLVE_NO_SYMLINKS)` 和
未建模 syscall。Darwin 上的 `fallocate` 提供逻辑预分配，不承诺 APFS 物理块预留。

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
| `app/src/main/cpp/nativevm/` | ELF、Guest 地址空间、按域拆分的 AArch64/Bionic/syscall |
| `app/src/main/cpp/classpath/` | loader registry 与 dex 归属 |
| `app/src/main/cpp/apk_resources/` | APK、Manifest、ARSC/AXML、zip 字节读取 |
| `app/src/main/cpp/binder/` | Guest Binder |
| `app/src/main/cpp/framework/` | 生命周期、measure/layout/draw/present |
| `app/src/main/cpp/bridge/` | UI、输入和宿主能力桥 |
| `app/src/main/cpp/runtime_session/` | App task、会话、窗口、呈现状态和输入/frame 所有权 |
| `app/src/main/cpp/hostbridge/` | 通知、Toast、Popup、Sensor 和 UI host 桥接实现 |
| `app/src/main/cpp/model/` | VM、对象和会话共享的轻量数据模型 |
| `app/src/main/cpp/render_contract/` | draw command、RenderOutput 和渲染端口 |
| `app/src/main/cpp/vm/` | 当前 VM state 和会话所有者 |
| `app/src/main/java/com/dexvm/host/` | Activity、MCP、View 物化和平台 bridge |
| `runtime-lib/` | Guest 基础类 APK，安装为 `android-base.apk` |
| `target-app/` | 独立语义与 UI 测试 APK |
| `tools/` | 主机侧和设备侧测试入口 |
| `reference/` | 本地 ART 对照源码快照，不参与构建 |

## 构建

版本基线：

- Host `:app`：`compileSdk/targetSdk 35`，`minSdk 31`
- 测试 APK `:target-app`：`compileSdk/targetSdk 37`，`minSdk 26`
- ABI：`arm64-v8a`、`x86_64`
- JDK 17 或更新版本；当前验证使用 Android Studio JBR 25
- CMake 3.22.1
- Android NDK 与 Platform Tools；`nativevm` 测试同时使用 NDK host linker 构建
  fixture
- macOS；主机侧 C++ 测试脚本使用 `xcrun clang++`

环境要求：

- macOS
- Android Studio
- Android SDK Platform 35 和 37
- Android SDK Platform Tools
- 可用的 Android NDK/CMake 配置
- JDK 17 或更新版本

先创建本地 SDK 配置。`local.properties` 已被 Git 忽略，不应提交：

```properties
sdk.dir=/absolute/path/to/Android/sdk
```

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

`:runtime-lib:assembleDebug` 生成 `android-base.apk` 并自动放入宿主 assets。
`:app` 不再生成或依赖 `runtime.dex`；目标 APK 未定义的类通过宿主反射窄桥按需
加载。首次构建会下载 Gradle、AGP 和依赖。

运行 Android Lint：

```bash
JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home' \
./gradlew :app:lintDebug
```

## 运行

下面的命令以本地 AVD `NestSpace_API_36_16G` 为例；也可以连接任意满足
`minSdk 31` 且 ABI 受支持的设备。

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
adb shell am start -n com.dexvm.host/.ui.MainActivity
```

安装后先确认 MCP 服务可用。MCP 随宿主进程启动，若 Activity 刚启动后请求失败，
等待一到两秒再重试：

```bash
adb forward tcp:18765 tcp:18765
curl -fsS http://127.0.0.1:18765/health
```

健康响应形如：

```json
{"ok":true,"server":"android-vm","bind_address":"0.0.0.0","port":18765,"mcp":"/mcp"}
```

在宿主桌面点击 `+` 可从系统文件选择器导入 APK。该路径同样会把文件交给设备内
MCP 的 `/upload` 和 `install_app` 完成安装，不会绕过 APK catalog。

## MCP 自动化

Debug 宿主在设备内提供 MCP HTTP 服务，端口为 `18765`：

```bash
adb forward tcp:18765 tcp:18765
```

MCP endpoint 为 `http://127.0.0.1:18765/mcp`。支持 MCP 的客户端可直接使用
[`mcp.example.json`](mcp.example.json)：

```json
{
  "mcpServers": {
    "android-vm": {
      "url": "http://127.0.0.1:18765/mcp"
    }
  }
}
```

APK 导入分两步：先上传临时文件，再调用 `install_app`。上传结果中的
`upload_id` 是一次性的安装令牌；当前上限为 512 MiB，未安装的上传会在一小时后
清理。

上传测试 APK：

```bash
curl -X POST \
  --data-binary @target-app/build/outputs/apk/debug/target-app-debug.apk \
  'http://127.0.0.1:18765/upload?filename=target-app-debug.apk'
```

把响应中的 `upload_id` 填入安装请求：

```json
{
  "jsonrpc": "2.0",
  "id": 1,
  "method": "tools/call",
  "params": {
    "name": "install_app",
    "arguments": {
      "upload_id": "<upload_id>",
      "replace": true,
      "launch": false
    }
  }
}
```

直接使用 HTTP 时可发送该 JSON：

```bash
curl -fsS -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @request.json \
  http://127.0.0.1:18765/mcp
```

也可以将 APK 字节作为 `apk_base64` 直接传给 `install_app`。常规 MCP 客户端会
自动完成 `initialize`、`tools/list` 和工具调用；自建 HTTP 客户端若依赖标准
握手，应先发送 `initialize` 并保留响应中的 `Mcp-Session-Id`。

主要 MCP 工具：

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

例如启动已安装应用并等待首个可物化 UI：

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

`tools/call` 的业务失败通过 `result.isError: true` 返回；JSON-RPC 协议错误则通过
顶层 `error` 返回。安装成功只代表 APK 进入 catalog，是否完成 Guest 生命周期
和首帧应以 `launch_app` 或 `wait_for_ui` 的结果为准。

## 测试

主机侧测试覆盖 DEX、VM、JNI、native machine、UI bridge 协议和架构边界，不依赖
Android 设备。设备测试默认使用 `emulator-5554`；脚本会安装宿主，部分端到端
脚本还会执行 `pm clear com.dexvm.host`，从而清空已导入 APK、设置和会话数据。
在保存有本地 catalog 的设备上运行前应先确认这一点。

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

`nativevm_tests.sh` 会构建 Guest arm64 fixtures，并执行 AArch64/JIT、ELF、
thread/TLS/futex/signal、syscall FD/VFS、libc facade 和模块依赖图回归。成功时
最后输出：

```text
NATIVEVM BASELINE + P0/P1/P2 CORE TESTS ALL PASS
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
./tools/architecture_boundaries.sh
```

设备导入 APK 完整回归：

```bash
IMPORTED_APK_DEVICE=emulator-5554 ./tools/imported_apk_tests.sh
```

成功时最后输出：

```text
IMPORTED APK TEST PASS
```

能力完成度探针默认允许记录已知 `GAP`，但任何意外 `FAIL` 都会使测试失败：

```bash
COMPLETION_DEVICE=emulator-5554 ./tools/runtime_completion_tests.sh
```

发布前若要求所有 `GAP` 都已关闭，可设置 `REQUIRE_COMPLETE=1`；在当前已知边界
仍存在时，这个严格门槛预计会失败。报告写入
`build/reports/runtime-completion/latest.log`。

脚本使用的常用环境变量：

| 变量 | 作用 |
| --- | --- |
| `ADB` | 指定 `adb` 可执行文件 |
| `UI_BRIDGE_DEVICE` | `ui_bridge_tests.sh` 的目标设备 serial |
| `IMPORTED_APK_DEVICE` | 导入 APK 回归的目标设备 serial |
| `COMPLETION_DEVICE` | 能力完成度探针的目标设备 serial |
| `IMPORTED_APK` | 导入回归使用的 APK 路径 |
| `ANDROID_SDK_ROOT` | `nativevm_tests.sh` 查找 NDK 的 SDK 根目录 |
| `CXX` | `app_process_manager_tests.sh` 使用的 host C++ 编译器 |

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
2. 能用 `runtime-lib` Java 源码表达的能力不放进 native。
3. VM 只负责必须由运行时管理的能力。
4. 宿主真实能力通过显式 bridge 暴露，不使用静默假实现。
5. View 一旦物化为宿主控件，measure/layout 由宿主 Android 负责。
6. `builtin_classes.def` 是内建类的单一事实源。
7. 内建类排除按精确类名匹配；嵌套类只有显式列入清单时才排除。
8. Guest `.so` 不通过宿主 `dlopen/dlsym` 执行。
9. Guest VM state 不跨 heap 生命周期复用。
10. 不针对特定包、厂商或加固产品添加业务特判。

## 已知边界

“完整”在这里表示对应能力已经覆盖正常使用路径、错误路径、线程和生命周期边界，
而不是仅让 API 可以链接或让单个样例运行成功。当前仍需继续补齐以下通用能力：

- 完整 AArch64 ISA、浮点/原子/SIMD 边界和 AArch64 JIT
- 完整 Bionic syscall 家族和未建模 flags；当前覆盖范围见上面的
  [Guest Native 与 Bionic 现状](#guest-native-与-bionic-现状)
- 真实 SELinux domain 强制、完整 mount namespace、完整 procfs/devfs
- 跨 APK 证书链和 Android 运行时权限授予状态机
- 完整 pthread、TLS、signal、JNI CheckJNI 与跨线程引用边界
- 完整 `DT_NEEDED` 依赖图、平台 NDK 库和 libc++
- Surface、TextureView、GL/SurfaceTexture bridge
- 完整 IME、系统栏控制器和无障碍事件流
- 完整 Service Runtime 状态机
- 大型第三方 APK 的完整指令、线程、异常和系统服务覆盖

AArch64 JIT 默认启用表示当前已建模指令走 native fast path；未覆盖指令仍回到
解释器或有显式边界，因此不等于完整 AArch64 JIT 或完整 ISA 已闭环。
当前单精度/双精度 vector `FADD/FSUB/FMUL/FABD/FMAX/FMIN/FMAXNM/FMINNM/FMLA/FMLS`、
`FCMEQ/FCMGE/FCMGT`、FP pairwise 和 reduction 在未启用 FP trap 时原生执行，
解释器与 JIT 都会累计 invalid/inexact 等 FPSR 位；trap 模式保留目标寄存器和
共享 fault 路径。

多 App 任务共享同一个 Android 父进程。Guest PID/UID 是 VM 投影，不是 Linux PID
namespace、独立 UID、SELinux 域或文件权限边界；Guest `/proc` 也只投影已支持的
入口，不是完整 procfs。单 App 的 native fatal fault 仍可能影响同进程内的其他
Guest task。

Guest VFS 与 syscall 的完整当前矩阵、负向测试和剩余项记录在
[`docs/runtime-capability-completion.md`](docs/runtime-capability-completion.md)。
简单规则是：已实现入口必须经过 Guest FD/路径/身份策略；尚未建模的入口或 flags
必须返回确定 errno，不能落到宿主特权路径。

这些边界的共同判断方式仍然是：先确认 Android 原生行为，再修复通用运行时语义。
## 故障排查

`NO-JAVA`、找不到 Java runtime，或 Gradle 使用错误 JDK：

```bash
export JAVA_HOME='/Applications/Android Studio.app/Contents/jbr/Contents/Home'
"$JAVA_HOME/bin/java" -version
```

`sdk.dir is missing from local.properties` 或缺少 Android platform：

```properties
# local.properties
sdk.dir=/absolute/path/to/Android/sdk
```

确认 SDK Manager 已安装 Platform 35、Platform 37 和至少一个 NDK。构建 native
stage 同时需要 CMake 3.22.1。

`MCP server not ready`、`curl: connection refused` 或上传失败：

```bash
adb devices
adb forward tcp:18765 tcp:18765
adb shell am start -n com.dexvm.host/.ui.MainActivity
curl -i http://127.0.0.1:18765/health
adb logcat -s DexVmMcp DexVmHostApp DexVmExam
```

设备测试提示 serial 不匹配时，查看 `adb devices` 并设置对应环境变量，例如
`UI_BRIDGE_DEVICE=192.168.1.20:5555`。不要依赖脚本默认的
`emulator-5554`。

已安装应用存在但启动后没有首帧时，先读取 VM 进度和 UI bridge 日志，再判断是
APK 能力缺口、宿主物化问题还是环境问题：

```bash
adb logcat -s DexVmProgress DexVmOpen DexVmUiBridge DexVmViewSemantics
```

设备诊断和完整回归会留下运行 data；需要干净测试时使用 `pm clear` 或卸载重装，
并在执行前确认不会丢失需要保留的本地 APK。

## 文档约定

本文件是项目总览；专题设计见 `docs/` 下对应文档。实现细节以源码、测试脚本和
MCP tool schema 为准。

| 文档 | 内容 |
| --- | --- |
| [`docs/architecture-refactor-baseline.md`](docs/architecture-refactor-baseline.md) | 架构职责、重构基线、验证记录和已知架构差异 |
| [`docs/runtime-capability-completion.md`](docs/runtime-capability-completion.md) | AArch64、Bionic、JNI、UI、Service 和大型 APK 能力矩阵 |
| [`docs/apk-launch-optimization-and-capability-gaps.md`](docs/apk-launch-optimization-and-capability-gaps.md) | APK 启动性能、兼容能力缺口和 AOSP 对照结论 |
| [`docs/apk-launch-optimization-implementation.md`](docs/apk-launch-optimization-implementation.md) | 启动优化代码变更集、实施顺序、测试和性能门槛 |
| [`docs/multi-app-shared-process.md`](docs/multi-app-shared-process.md) | 多 App task、共享父进程和 Guest PID/UID 映射 |
| [`docs/lib-boundary-audit.md`](docs/lib-boundary-audit.md) | `runtime-lib` 与 native 的边界及剩余拆分项 |

第三方 ART 参考快照和 OpenJDK 法律声明保留各自原始说明，不属于项目文档。
