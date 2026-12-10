# Android VM 运行时能力补齐文档

> 编制日期：2026-12-07
>
> 文档状态：本轮实施已完成设备验收基线
>
> 复核状态：已按当前源码与设备探针复核
>
> 验收结果：原生 GPR/整数 NEON 数据流、PC-relative 寻址和直接控制流已通过
> 设备/宿主差分探针；counter/system 全矩阵、完整异常状态与完整 ISA 覆盖仍为明确的
> `a64.jit` GAP。
>
> 适用范围：Guest AArch64 native machine、Bionic/VFS、线程/JNI、ELF 动态加载、
> Surface/GL、UI 输入与无障碍、Guest Service Runtime、大型第三方 APK 兼容性

## 1. 目标和完成定义

本文件补齐以下能力，而不是只增加可供类链接调用的空方法：

1. 完整 AArch64 用户态 ISA、浮点/原子/SIMD 边界和 AArch64 JIT；
2. 完整 Bionic/VFS 权限模型；
3. 完整 pthread、TLS、signal、JNI CheckJNI 和跨线程引用边界；
4. 完整 isolated class-loader namespace、平台 NDK 库和 libc++；
5. 真实 Surface、TextureView、GL/SurfaceTexture bridge；
6. 完整 IME、系统栏控制器和无障碍事件流；
7. 完整 Service Runtime 状态机；
8. 大型第三方 APK 的指令、线程、异常和系统服务覆盖。

这里的“完整”按以下口径定义：

- AArch64：以 Android arm64-v8a NDK 当前目标为基线，覆盖 ARMv8.0-A EL0 用户态
  指令和实际启用的可选扩展（NEON/FP、原子、CRC、按 APK/设备矩阵纳入的后续
  扩展）；`AT_HWCAP/AT_HWCAP2` 只能声明已经完整实现的特性。privileged/EL1+
  指令不在 Guest 执行范围内。
- Bionic/VFS：Guest 观察到稳定、可解释的 Android/Linux 文件和进程视图；不允许
  Guest 路径无条件穿透宿主文件系统。
- JNI：合法调用行为与 Android ART 一致；非法调用在 CheckJNI 模式下有稳定诊断。
  CheckJNI 不得改变合法调用的业务结果。
- ELF：从入口 `.so` 递归解析并加载依赖图，完成符号作用域、重定位、初始化顺序、
  卸载顺序和版本化符号解析。
- UI：不是“仅能物化一个 View 节点”，而是 Surface/GL/IME/Insets/无障碍的完整
  双向生命周期。
- Service：至少具备同进程 Guest AMS 等价状态机，不把 `stopSelf`、前台状态、
  bind 计数和销毁清理实现为空操作。
- 大型 APK：以受控兼容矩阵为准，不允许针对包名、厂商、加固名或类名增加特判。

本次补齐只在完整变更集全部通过验收后交付。可以按依赖关系安排内部开发顺序，
但不设置“只完成某一类能力”的对外阶段版本。

## 2. 当前基线

### 2.1 已验证基础

当前工作树已经具备以下可运行基础：

- AArch64 解释执行、Guest ELF 映射、重定位、JNI、pthread、TLS、futex、signal；
- AArch64 解码块缓存、显式 on/off 和等价性探针（仅缓存解码结果，不是 JIT）；
  缓存保存原始 A64 指令字并通过同一 `Step()` decoder 执行，不存在块缓存
  自维护的指令白名单；
- `DT_NEEDED` 递归加载、RELA/RELR、Android packed RELA、IFUNC、TLSDESC、TLS segment；
- packaged `libc++_shared.so`、STL allocator、C++ exception、CheckJNI 非法引用诊断；
- 真实宿主 EGL pbuffer/context、GLES shader/readPixels；
- 非移动 VM、ClassLinker、解释器、异常和 GC；
- Provider/Activity 生命周期、首帧、真实宿主 View 物化、输入回灌；
- 同进程 Guest Service STARTED/BOUND、bind/unbind/rebind、stop、stopSelf、
  foreground 和一次性 destroy 状态机；
- CPU SurfaceTexture/TextureView 的 CPU Bitmap 后端；
- WindowInsets/IME 请求到宿主窗口的双向请求通道；
- MCP、宿主 UI、ASAN、hygiene 和设备测试基础设施。

最近验证基线：

- `tools/nativevm_tests.sh`：通过；
- `tools/jni_full_tests.sh`、`tools/jni_deep_tests.sh`、
  `tools/jni_shell_tests.sh`：通过；
- `tools/thread_wait_tests.sh`、`tools/looper_tests.sh`：通过；
- `tools/third_party_conformance_tests.sh`：仅覆盖 Jackson/Gson/commons-lang3/
  okio 的裁剪集合；
- `tools/imported_apk_tests.sh`：target-app 的 UI/native/MCP 主链通过；
- Native manifest：由 `tools/generate_native_manifests.py` 生成；fixture 14 个
  模块、224 个 unique undefined symbols，当前 fixture 内 unresolved=0；
- 最新静态需求扫描：`android.*` 引用类 1253 个，已覆盖 274、缺口 979，
  类覆盖率 21.9%；引用成员 11522 个，缺口 9478，成员名覆盖率 17.7%。

这些结果证明主链可用，不代表任意大型 APK 已达到完整兼容。

### 2.2 外部商业 APK 复核

最近一次 arm64-v8a 商业 APK 设备复核使用通用 Android/ELF/A64/JNI 路径，
没有增加包名、厂商、加固产品或业务类名特判。观察结果：

- Manifest、Application、36 个 Provider 的 create/attachInfo/onCreate 已完成；
- `libDexHelper.so`、`libbangcle_crypto_tool.so`、`libdexjni.so`、
  `libtquic_jni.so`、`libpangleflipped.so` 均完成 Guest native 加载和 native 注册；
- `WebView.setDataDirectorySuffix/destroy` 与 `android.os.SystemProperties` 的原
  `NoSuchMethodError`/类缺失已消失；
- `android.util.LruCache` 的缺失已由通用实现补齐，原 `super not found` 消失；
- 未观察到未知 A64 指令、SIGILL、SIGSEGV 或 unresolved native symbol；
- 当前主要阻断是加固 native 初始化耗时约 107 秒，且其 registry 初始化返回 null，
  使业务 config 初始化进入错误状态；120 秒窗口内未记录到
  `application.onCreate ok` 或 `activity.create`。
- JNI 诊断已确认 `JniLib.cV` 成功执行 `SetObjectField`：
  `ZHObjectAllRegistry.registry` 被设为有效 `ConcurrentHashMap`；随后
  `JniLib.cL` 的原生返回值仍为字面量 `0`。受控 JIT 实验将其执行时间从约
  10 秒降到约 2.7 秒，但返回值不变，因此该阻断不是字段写入错误或执行超时。
- 默认 JIT 受控实验能执行到 native fault fixture，但 Guest 运行期间的通用
  CrashGuard 会替换进程级同步信号 action；当前没有不侵入第三方 native 的安全
  链式方案。当前 AArch64 JIT 默认开启，仍保留 `SetA64JitEnabled(false)` 全量
  回退开关；显式 JIT 差分和 fault 套件继续作为设备门禁。

该证据要求下一轮优化落在通用 native/JNI 调用桥、A64 热点执行和加固 common
initialization 所需的标准 JNI/reflection 行为上，不能通过业务名称分支绕过。

JNI 调用诊断默认关闭，需要时使用：

```text
./gradlew :app:assembleDebug -PdexvmCallDiagnostics=true
```

该构建会启用有界环形记录，输出加固 native 的 Get/SetField、
FindClass/GetMethodID、调用返回和失败路径；正式构建不受影响。

### 2.3 能力现状矩阵

| 能力 | 当前实现 | 当前缺口 | 结论 |
| --- | --- | --- | --- |
| AArch64 标量指令 | `nativevm/a64_cpu.cc` + decode smoke | 未证明覆盖全部用户态编码；部分未知编码显式失败 | 部分完成 |
| FP/SIMD/加密 | 已覆盖 selected scalar/vector/NEON、FCSEL、FRECPE/FRSQRTE、FRECPS/FRSQRTS、scalar/SIMD FMA/FMS 的 FPSR/trap、vector FP add/sub/mul/abd 的 lane 精度分类、half normal/subnormal/overflow/inexact、scalar/vector min-max NaN payload 与 signaling-NaN invalid、FCMP/FCMPE 与 FCMEQ/FCMGE/FCMGT 的 NaN/invalid/trap、FP pairwise/reduction、整数 compare/pairwise、ABS/NEG/CLZ/RBIT/byte reverse、saturating narrow/shift-narrow、widening multiply-long、SQDMULH/SQRDMULH，以及 AES/PMULL/SHA-1/SHA-256/SHA-512/SHA-3 指令 | 其余 arithmetic NaN payload、DN/FZ、全舍入模式、SM3/SM4/SVE 和剩余 lane shape 未闭环 | 部分完成 |
| Memory ordering/atomics | exclusive、CASB/CASH/CAS/CASAL、CASP pair CAS、LDADD、SWP 等有测试 | 完整 acquire/release 序列、跨线程压力和 fault 边界未闭环 | 部分完成 |
| 完整 AArch64 JIT | 原生 JIT 已覆盖 GPR、扩展整数 NEON compare/lane/reduce/narrow/multiply 白名单、无 flag 副作用的 FMOV/FCSEL/FABS/FNEG/vector ABS/NEG、未启用异常 trap 时的单/双精度 vector FADD/FSUB/FMUL/FABD/FMAX/FMIN/FMAXNM/FMINNM/FMLA/FMLS、FCMEQ/FCMGE/FCMGT、FP pairwise/reduction、访存、`ADR/ADRP`、literal load、直接控制流、NZCV/TPIDR 子集、SVC/BRK/native/counter/exclusive-atomic 边界，以及包含 FPSIMD 的宿主 fault→Guest `si_addr/PC/ucontext` 恢复；`TPIDR_EL0` 只更新 guest context，不写宿主 TLS | Guest FPCR 开启异常 trap 的 vector FP 动态退回共享解释器，带 flag/舍入语义的 scalar FP 仍走 boundary；未实现 ISA families、完整异常 frames/safepoint 未闭环 | 未完成 |
| AArch64 原生 JIT 基线 | `VmJit` 生成并执行宿主 AArch64 基本块，带 W^X code page、指令计数、epoch 失效、跨解释器 NZCV 位域转换和显式 runtime/fault 边界 | scalar-FP 原生 codegen 与完整 ISA/frames 尚未完成 | 部分完成 |
| Bionic syscall | `syscall_dispatch/fd/vfs/io/event/net.cc` 分域覆盖 FD、mmap、socket、stat、openat2、mknodat、向量 I/O、`fstatfs/statfs`、`copy_file_range/sendfile`、`fallocate`、I/O advice、刷盘、时间戳、`ppoll/epoll_pwait2`、`close_range`、`faccessat2`、clock/affinity、inotify、`linkat/symlinkat/fchmodat/fchownat`、`renameat/renameat2`、ashmem；VFS 统一做 Guest 路径规范化、data/external/tmp root confinement、dirfd、symlink 和 no-follow 检查，`stat/statx/fstat` 与 `getuid/getgid/getresuid/getresgid/getauxval` 投影 Guest uid/gid；libc 文件入口复用同一策略，`fchmod/isatty/fdopendir/sendfile` 映射 Guest FD，`task/maps/smaps/statm/limits/mounts/mountinfo/attr/current/cgroup` 只投影 Guest 视图；Manifest `uses-permission`/`<permission>` 驱动 Context 权限快照、自定义 protectionLevel、已知平台 signature 拒绝和进程释放撤销 | 完整 protection flags/跨版本策略、真实 SELinux 强制、完整 mount namespace 和其余 procfs/devfs 入口仍不完整 | 部分完成 |
| pthread/TLS | `guest_thread.*`、`guest_futex.*`、TLS/DTV、JNI attach/detach 测试；运行时销毁会取消并等待所有活动 carrier，分离线程也不能越过 signal/syscall seam 析构；会话停止会同时关闭调度器并传递到解释器、JIT 和 Guest AArch64 carrier | 长时间阻塞宿主 I/O 的强制回收、完整 TSAN soak 和更多取消点仍需扩展 | 已验证主链、销毁与启动期取消边界 |
| signal | `guest_signal.*`，覆盖 mask/pending/ucontext/timer；pending 聚合计数让空闲指令边界跳过全局锁 | 进程定向/线程定向完整语义、SA_RESTART 等边界未闭环 | 部分完成 |
| JNI CheckJNI | local/global/weak handle generation 校验和非法引用负向路径已有测试；Guest Native JavaVM 按 GuestThread 记录 Attach/Detach 状态 | Guest Native 各线程仍复用主要 Guest JNIEnv 实例，host-side JNI bridge 也未建立完整独立 Env；尚无独立 CheckJNI 开关矩阵 | 部分完成 |
| ELF 依赖 | `DT_NEEDED` 统一递归加载、循环依赖延迟 patch、`DT_SONAME` 去重、有序 namespace roots、canonical 路径/越界检查、handle 依赖闭包 dlsym、RTLD_GLOBAL/LOCAL、卸载引用检查 | isolated class-loader namespace 和 APK 动态 registry 仍需扩展 | 已验证依赖图 |
| 平台 NDK 库 | libc/libm/libdl/liblog、jnigraphics BitmapInfo/lock/unlock，以及真实 EGL/GLES 面；`SystemProperties` 转发宿主平台属性 API | libandroid 和 jnigraphics 其余高级符号仍需扩展 | 部分完成 |
| Android 集合工具 | `android.util.LruCache` 提供 get 刷新顺序、容量淘汰、sizeOf/entryRemoved 钩子、resize、snapshot 和 evictAll | 更大容量的并发压力仍需继续覆盖 | 已验证行为 |
| 媒体元数据 | `PlaybackState`、`MediaMetadata`、`MediaDescription`、`Rating`，以及同进程 `MediaSession`/`MediaController`、transport callback、状态订阅和 `VolumeProvider` | `MediaBrowser` 跨服务连接、队列订阅和跨进程 token 仍需扩展 | 已验证同进程状态机 |
| 通知消息模型 | `RemoteInput` 结果/来源、`Person`、`Notification.Action.Builder`、`MessagingStyle/Message` 和 action 数组投影 | 宿主通知桥仍需消费 action/messaging 样式并映射系统消息模板 | 已验证构建链 |
| Transition 模型 | `Transition`/`TransitionSet` 目标与排除目标、时长/延迟/插值器、listener、Epicenter、PathMotion、顺序集合和 `TransitionValues` | 实际 View 属性捕获与 Scene/动画驱动仍需由宿主渲染层接入 | 配置语义已验证 |
| XML 引擎 | packaged KXML、lib 侧 XmlPull/XmlResource/XmlBlock parser、`android.util.Xml` 工厂；core 仅解析 AXML 字节和装配事件数组 | DOM/SAX 高级处理器仍未扩展 | 已验证文本 XML 与 AXML 往返 |
| Activity 状态 API | `setRequestedOrientation/getRequestedOrientation` 保存最后一次请求，`ActivityInfo` 方向常量可见，非法值抛 `IllegalArgumentException` | 尚未把方向请求转成宿主窗口旋转/重建策略 | 已验证状态语义 |
| libc++ | packaged `libc++_shared.so`、STL allocator、异常探针 | locale/RTTI 的更大矩阵仍可继续扩展 | 已验证共享运行时 |
| Surface/TextureView | `runtime-libs` CPU Bitmap/SurfaceTexture 后端；WebView data-directory 进程状态与 destroy 后拒绝继续加载 | 宿主 ViewFactory 映射为普通 View，无真实 buffer queue、GPU surface 或 fence | 骨架 |
| GLES/EGL | EGL display/config/context/pbuffer、shader/program/readPixels 的 Guest 子集，宿主 roundtrip 已验证 | 尚未绑定 SurfaceView/TextureView，缺 GLSurfaceView、fence、transform 和 frame lifecycle | 部分完成 |
| IME | InputMethodManager/InputConnection/EditorInfo、Guest 状态、宿主 show/hide 与 applied 计数 | 完整 composition/candidate/selection 双向流仍需扩展 | 已验证基础通道 |
| 系统栏 | Guest Controller 请求驱动宿主 `WindowInsetsController`，本地记录 appearance/behavior/animation 状态 | 更细粒度 appearance、behavior 和 insets 动画仍需扩展 | 部分完成 |
| 无障碍 | 宿主物化器同步 importance/liveRegion 等少量属性 | AccessibilityManager 仍 disabled，事件发送基本 no-op，缺 provider/action/event 顺序 | 骨架 |
| Service Runtime | start/bind/unbind/rebind/stop/stopSelf/foreground/destroy | 跨进程 Service/AMS 隔离仍不在目标内 | 已验证同进程状态机 |
| 大型 APK | 可执行 conformance 当前覆盖 Jackson/Gson/commons-lang3/Okio；target-app 另有独立功能探针 | Netty/RxJava/fastjson/fastjson2/coroutines 和商业 APK 矩阵尚未进入成功集 | 部分完成 |

## 3. 不可破坏的约束

所有补齐工作必须同时满足：

1. 既有 JNI 名称、签名、返回文本、异常时机和引用类型语义不改变。
2. 既有 UI 协议 magic/version/属性 ID/节点顺序/patch 顺序不改变；新增字段必须
   采用可检测的能力协商或协议版本扩展。
3. 已有 Guest 成功路径不得因新增检查变为失败；严格检查只在显式 CheckJNI/debug
   模式启用。
4. Guest 内存、线程、TLS、signal、FD 和 Service 状态必须随 session 销毁，
   不允许保留跨会话 `VObject*`、宿主 JNI 引用或 Guest 线程指针。
5. Guest 路径必须经过虚拟文件系统策略；禁止把任意 Guest 路径直接传给宿主
   `openat/stat/readlink` 后绕过租户边界。
6. 不添加按包名、厂商、加固产品、业务类名或特定 APK 文件名分支的兼容逻辑。
7. 所有新增公开头文件必须自包含；所有新模块必须进入
   `tools/architecture_boundaries.sh`。
8. 新增失败路径必须有可观测错误码、Guest errno 或结构化诊断，不能静默返回
   `nullptr`/零值。

## 4. 目标模块划分

建议的终态目录如下；目录名表达职责，不要求每个目录单独生成动态库：

```text
app/src/main/cpp/nativevm/
  a64/
    decoder.{h,cc}
    scalar.{h,cc}
    branch.{h,cc}
    load_store.{h,cc}
    fp_scalar.{h,cc}
    simd_neon.{h,cc}
    atomics_exclusive.{h,cc}
    system_registers.{h,cc}
    fault_model.{h,cc}
  jit/
    ir.{h,cc}
    block_cache.{h,cc}
    codegen_a64.{h,cc}
    invalidation.{h,cc}
  bionic/
    vfs_policy.{h,cc}
    process_identity.{h,cc}
    fd_table.{h,cc}
    pthread_runtime.{h,cc}
    tls_runtime.{h,cc}
    signal_runtime.{h,cc}
  elf/
    dynamic_loader.{h,cc}
    dependency_graph.{h,cc}
    symbol_scope.{h,cc}
    platform_libraries.{h,cc}

app/src/main/cpp/guest_jni/
  jni_env.{h,cc}
  handle_table.{h,cc}
  thread_attachment.{h,cc}
  check_jni.{h,cc}

app/src/main/cpp/runtime_session/
  surface_registry.{h,cc}
  input_method_state.{h,cc}
  service_runtime.{h,cc}
  accessibility_state.{h,cc}

app/src/main/cpp/render_contract/
  surface_frame.h
  gl_command.h

app/src/main/cpp/bridge/
  surface_presenter.{h,cc}
  ime_protocol.{h,cc}
  accessibility_protocol.{h,cc}

app/src/main/java/com/dexvm/host/
  GuestSurfaceHost.java
  GuestImeHost.java
  GuestAccessibilityHost.java
  GuestSystemBarsHost.java
```

### 4.1 依赖方向

```text
A64 decoder/ISA
  -> JIT IR/codegen
  -> Guest native runtime

VFS policy / process identity
  -> syscall dispatcher
  -> pthread/TLS/signal

ELF dynamic loader
  -> platform library providers
  -> native binding
  -> guest JNI

render_contract
  -> bridge protocol
  -> host presenter

runtime_session
  -> service/input/accessibility/surface state
contract adapters
  -> runtime_session
```

禁止：

- JIT 直接调用解释器内部局部变量；
- VFS policy 依赖 framework View；
- Guest JNI 依赖 native machine 具体 CPU 实现；
- render DTO 依赖 Guest VM 对象；
- host presenter 持有 `VObject*` 或 Guest 线程指针。

## 5. 能力补齐任务

### 5.1 完整 AArch64 ISA、FP/原子/SIMD 和 JIT

#### 现状

- AArch64 执行器已按职责拆分为 `a64_cpu.cc`（核心分发）、
  `a64_cpu_state.cc`、`a64_cpu_fp.cc`、`a64_cpu_vector.cc`、
  `a64_cpu_jit.cc`、`a64_cpu_memory.cc` 和共享 `a64_cpu_internal.h`；
  已实现大量标量、分支、load/store、selected FP/SIMD、exclusive/atomic 和
  system register 路径。架构检查禁止移动后的实现重新堆回 `a64_cpu.cc`。
- 未知编码按显式 fault 失败，不回退宿主执行。
- `a64_decode_smoke`、`a64_extended_smoke` 已覆盖代表性编码，但不是完整 ISA
  枚举。
- 已存在宿主 AArch64 原生 JIT：基本块执行 GPR 与精确白名单整数 NEON、访存、
  PC-relative 地址/常量读取和直接控制流；scalar FP 走共享 runtime boundary，
  解释器与 JIT 共享原始 A64 语义，
  跨边界时显式转换 `NZCV` 的 PSTATE 高 4 位与上下文低 4 位表示。
- `a64_decode_smoke` 对条件和位分支、`BL/RET`、`ADR`、literal load 使用精确
  原生指令计数，防止分支仍由解释器执行时出现假通过。
- NZCV（含 PSTATE 高 4 位与上下文低 4 位转换）、FPCR/FPSR、TPIDR_EL0/
  TPIDRRO_EL0 及常用 ID 寄存器已接入 JIT；counter/system register 全矩阵、
  完整 safepoint 和全指令族仍未完成。
- SVC/BRK 作为显式 JIT runtime boundary：前缀由 JIT 执行，SVC 直接进入共享
  `syscall_handler_`，BRK 直接进入共享 trap/fault 路径，处理后从 Guest PC+4
  继续执行；native/JNI 调用通过既有 `BL/BR/RET` 与外部 thunk 边界复用同一调用桥，
  不复制第二套实现。
- 带舍入/flag/trap 语义的 scalar FP 指令走共享 runtime boundary。全量差分证明宿主 `FCVTZS`
  的 `FPSR` 累计异常位与 Guest 解释器不一致，且 trap 时目标寄存器可能已有
  微架构中间值；带 flag/异常语义的 scalar FP 保持 boundary。
- FMOV（GPR/SIMD immediate 等）以及 scalar/vector FABS/FNEG 不写 FPSR，已恢复
  原生执行；单/双精度 vector `FADD/FSUB/FMUL/FABD/FMAX/FMIN/FMAXNM/FMINNM/FMLA/FMLS`、
  `FCMEQ/FCMGE/FCMGT`、FP pairwise 和 reduction 在 FPCR 未启用异常 trap 时也原生执行，
  并在 JIT 帧退出时把宿主 FPSR 写回 Guest。FPCR trap 位非零时，包含这些指令的
  已缓存 native block 在执行前动态退出到共享解释器；
  ABI 的 Q8-Q15 和完整 Q0-Q31 仍在 JIT 私有帧中保存/恢复。
- 通用 SIMD data/memory class 默认走共享 boundary；解释器已精确实现的整数
  ADD/SUB/MUL、logical、shift、long/reduction、CNT/UADDLV、DUP/MOVI、TBL/
  permute/EXT、pairwise min/max、integer compare/test、ABS/NEG/MVN/CLZ/RBIT/
  REV16/32/64、SQXTN/UQXTN、SQDMULH/SQRDMULH、SQSHRN/UQSHRN/
  SQSHRUN/SQRSHRN/UQRSHRN/SQRSHRUN、SMULL/UMULL/SMLAL/UMLAL/
  SQDMULL 已补齐共享解释器语义；上述整数 NEON 可走 JIT 原生白名单。
  vector FP 白名单按 FPCR 动态分流：常规模式原生执行，异常 trap 模式走
  boundary。旧 broad class mask 会把 `0xFFFFFFFF` 等未知编码误收为可编译
  指令并触发宿主 UDf；新策略保证未知编码进入 fallback 诊断而非宿主执行。
- ARMv8 crypto 已拆入独立 `nativevm/a64_crypto.cc`：实现 AESE/AESD/AESMC/
  AESIMC、PMULL/PMULL2 的 byte 与 64-bit polynomial form，以及 SHA-1
  C/P/M/H/SU0/SU1、SHA-256 H/H2/SU0/SU1、SHA-512 H/H2/SU0/SU1，
  以及 SHA-3 的 EOR3/BCAX/RAX1/XAR；golden 值来自宿主真实 ARMv8 crypto
  指令，设备探针同时覆盖解释器与 JIT boundary。
- JIT 增加 fallback 计数、最后 unsupported PC/instruction；设备 `VmJit` 暴露
  `fallbacks/boundaries/blocks/lastUnsupportedPc/lastUnsupportedInstruction`
  供兼容矩阵区分原生、显式边界和真正 fallback。
- native code cache 改为 code-epoch 全局失效、每 CPU 最多 512 块，块映射随
  CPU 实例销毁；避免 SMC、模块替换或长时间运行后旧块无界累积。
- 新增 600 入口/512 块容量压力 fixture，验证淘汰后继续执行且 CPU 销毁后
  code-cache 计数回到基线。
- AArch64 Guest native session 默认启用 decoded block cache；native JIT 保持
  显式开关，避免在真实 fault 组合尚未完全闭环时影响 Host 稳定性。两者都不包含
  APK、包名或类名特判，未支持编码继续进入显式 boundary/fallback。
- `CNTVCT_EL0`/`CNTPCT_EL0`/`PMCCNTR_EL0` 统一走显式 runtime boundary，由共享
  decoder/时钟实现取值后再恢复 JIT，避免把宿主 counter frequency 错当 Guest
  nanoseconds；对应 native system/libc 组合探针在 JIT 开启时通过。
- 解释器支持的 `MSR DAIF/FPSR` 掩码写也走显式 system boundary，避免 JIT 与
  Guest 上下文对保留位产生分歧；NZCV/FPCR/TPIDR 等可直接同步的状态继续原生执行。
- `NOP/BTI/PAC/DSB` 等已声明为 no-op 的 hint/barrier 直接折叠为零机器码但保留
  Guest 指令计数，不再截断包含编译器插桩的基本块。
- exclusive/LSE 原子指令显式退出到共享 `exclusive_monitor_` 和
  `GuestAddressSpace::AtomicReadModifyWrite/CompareExchange`，避免 JIT 直接使用
  宿主 exclusive monitor 后与解释器状态分裂。
- `DC ZVA`、I-cache invalidation 与 `__clear_cache` 相关路径显式退出到共享
  Guest memory/code-epoch 逻辑；SMC fixture 每次执行先恢复原机器码，保证 JIT/
  解释器重复差分可重入。
- JIT 每个 native block 入口轮询 cancellation/safepoint；取消时直接回到
  `kReturnSentinel`，不再把同轮解释路径误报成 instruction-fetch fault。
- fault trampoline 使用 thread-local scope；多个 Guest CPU 线程可同时进入原生
  fault、恢复各自 ucontext，并由 `JitFaultScope::previous` 支持嵌套作用域。
- JIT 原生访存 fault 已通过宿主 `SIGSEGV/SIGBUS/SIGILL/SIGFPE` trampoline 回收：
  使用 host PC→Guest PC 映射、ucontext 寄存器恢复和 fault 地址分类进入既有
  GuestSignalDispatcher。普通非法地址和只读写入均可执行 Guest handler 并恢复；
  Android `FPSIMD_MAGIC` 扩展记录和 Apple NEON state 均恢复 FPCR/FPSR/Q0-Q31，
  Q31 已通过跨 fault 端到端探针。完整异常 frames/safepoint 仍未闭环，因此不能把
  `a64.jit` 标为 PASS。
- 新增 `FCSEL`、`FRECPE/FRSQRTE`、`FRECPS/FRSQRTS` 和单/双精度
  `FMLA/FMLS`、`FADDP/FMAXP/FMINP` 和
  `FMAXV/FMINV/FMAXNMV/FMINNMV`；FP invalid/divide-by-zero/overflow/underflow/
  inexact 分类覆盖
  inf−inf、0×inf 和 FPCR trap。完整 NaN payload、DN/FZ 和所有 FPCR 舍入组合
  仍未闭环。
- scalar `FMADD/FMSUB/FNMADD/FNMSUB` 现在在写目标寄存器前分类 invalid/
  overflow/underflow/inexact，并遵循 FPCR exception enable。double 情况使用
  error-free transformation 识别 fused result 的舍入误差；trap 时目标寄存器
  保持调用前内容。
- vector `FADD/FSUB/FMUL/FABD` 现在逐 lane 做 invalid/overflow/underflow/
  inexact 分类，所有 lane 完成后才统一更新 FPSR；若命中 FPCR trap，目标向量
  保持调用前内容并进入共享 `kFpe` fault。vector `FSQRT` 和 directed rounding
  同步补充 inexact 分类。分类器使用显式 half/single/double normal 边界并先
  按目标 lane 舍入；half 已覆盖最小 normal 乘法产生的 subnormal、
  max-finite 溢出、最小 subnormal 加法 inexact 和 invalid trap。half NaN
  payload、DN/FZ 与所有 FPCR 舍入模式仍未闭环。
- scalar/vector `FMAX/FMIN/FMAXNM/FMINNM` 以及 pairwise/reduction 已按宿主
  AArch64 oracle 补齐 NaN 规则：signaling NaN quiet 后保留 payload 并设置
  invalid，优先于 quiet NaN/numeric；非 NM 形式传播 quiet NaN，NM 形式忽略
  quiet NaN 但继续报告 signaling NaN。FP reduction 同时清零目标标量上方的
  128-bit 尾部。其余 arithmetic NaN payload 仍未闭环。
- `FCMP/FCMPE`、`FCCMP/FCCMPE` 与 vector `FCMEQ/FCMGE/FCMGT` 补齐 NaN 规则：
  FCMP 仅对 signaling NaN 设置 invalid，FCMPE 对 quiet/signaling NaN 都设置；
  vector FP compare 对任一 NaN 设置 invalid。NZCV/lane mask 在 FPCR trap
  成功后才提交，trap 时保留原 NZCV/目标向量。修正了 FCMGE/FCMGT 在 S/D/H
  lane 上交叉互换的 mask，并以 2/2、2/1、2/3 边界值覆盖 GE/GT 差异。
- 整数 NEON compare、unary、saturating narrow、long multiply 和 shift-narrow
  已加入 JIT 原生白名单；纯整数 SIMD 基本块现在可直接执行，QC 在 JIT 帧退出时
  写回 Guest FPSR。
- 原子 CAS 补齐 byte/halfword 和 acquire/release 变体；`CASP` 使用
  `GuestAddressSpace::CompareExchangePair` 对连续寄存器对做一次加锁比较交换，
  避免误把 CASP 当成单字 CAS。

#### 补齐范围

支持 profile 按设备与 APK 矩阵显式配置：

- `arm64-v8a-base`：ARMv8.0-A EL0、FP/NEON、基础原子和 CRC；
- `arm64-v8a-lse`：在 base 上增加 LSE 原子指令；
- 后续扩展只有在 decoder、JIT 和故障语义均完成后才进入 profile。

1. 建立单一 decoder，输出操作族、寄存器、访问宽度、内存序、fault 条件；
   解释器和 JIT 必须共用该 decoder，避免两套 ISA 语义漂移。
2. 按操作族补齐 EL0 指令：
   - 标量整数、移位、位域、条件选择/比较、乘除和高位乘；
   - PC-relative、分支、返回、间接调用、BTI/PAC/AUT 邻接；
   - 所有 load/store 寻址模式、符号扩展、未对齐、独占和 release/acquire；
   - FP 标量、转换、比较、舍入、NaN、异常标志；
   - NEON load/store、lane、permute、widen/narrow、饱和、reduce；
   - CAS/LDADD/SWP/LDXR/STXR 等原子和 exclusive monitor；
   - cache maintenance、barrier、counter、TPIDR、FPCR/FPSR、DC ZVA。
3. 明确 privileged 编码：产生确定的 illegal instruction fault，不伪装成功。
4. 特性发现必须诚实：ID registers、`AT_HWCAP`、`AT_HWCAP2`、`getauxval`
   不得声明解释器/JIT 尚未完整实现的扩展。
5. 建立 fault model：SEGV/SEGV_ACCERR/BUS_ADRALN/ILL/FPE 的 `si_addr`、
   `si_code`、PC/SP 和可恢复 ucontext 行为。
6. JIT：
   - 以基本块为单位，从共享 decoder 构建 IR；
   - 未生成可执行代码的块不得计入 JIT 覆盖；JIT 模式不得把未知指令静默降级为
     “已 JIT”；
   - code cache 按 Guest 模块 generation 和代码 epoch 失效；
   - SMC/clear_cache 必须使相关块失效；
   - GC safepoint、线程抢占、线程取消和 signal 只能在安全点进入；
   - 精确维护 Guest PC、寄存器、fault 地址和 JNI/native transition；
   - W^X：Guest 可写页不得同时作为宿主可执行页。
7. 不另写 JNI 调用桥；JIT 的 native call 必须复用现有 Guest JNI 与 native binding。

#### 验收

- 新增 `tools/a64_isa_conformance_tests.sh`：指令族 fixture 全通过。
- 新增 `tools/a64_fp_edge_tests.sh`：NaN、Inf、舍入、饱和、FPSR、异常。
- 新增 `tools/a64_memory_model_tests.sh`：多线程 acquire/release、exclusive、
  CAS、未对齐和 fault 恢复。
- 新增 `tools/a64_jit_equivalence_tests.sh`：同一 fixture 在解释器与 JIT
  输出逐项一致；JIT 关闭时必须可完全回退。
- 随机/差分测试：同一输入在解释器和独立 ARM64 oracle 上比较寄存器和内存；
  oracle 不可用时保存 golden trace 并固定输入生成种子。
- 对目标 APK native 指令分布做覆盖率报告；“未知指令命中数”必须为 0。

### 5.2 完整 Bionic/VFS 权限模型

#### 现状

- `syscall_dispatch/fd/vfs/io/event/net.cc` 按模块维护 Guest FD 表和常用 syscall。
- VFS 先合成 Guest 绝对路径，再做词法规范化和宿主 `realpath` 检查；
  package data、external、`/tmp` 必须留在配置 root 内，宿主私有路径默认拒绝。
- `openat/faccessat/readlinkat/mkdirat/unlinkat/renameat/renameat2/inotify`
  使用同一路径解析入口；相对路径绑定 Guest dirfd 的 guest path，支持
  `O_NOFOLLOW` 和 `AT_SYMLINK_NOFOLLOW`。
- `symlinkat/linkat` 分别解析目标目录和 hard-link 源/目标，拒绝越界 dirfd 和
  未知 flags；`AT_SYMLINK_FOLLOW` 在链接前通过同一 VFS resolver 解析。
- `fchmodat/fchmodat2/fchownat` 支持 dirfd 相对路径和
  `AT_SYMLINK_NOFOLLOW`；chown 仍只允许保持当前 Guest UID/GID，跨身份修改
  返回 `EPERM`，libc 与直接 syscall 使用相同策略。
- `stat/statx/fstat` 投影 Guest uid/gid，支持 `AT_EMPTY_PATH`；FD/CLOEXEC、
  `/proc/self/fd` 和常用 `/dev` 伪文件已有正反向测试。
- `getuid/geteuid/getgid/getegid/getresuid/getresgid/getauxval(AT_UID..AT_EGID)`
  与 stat 使用同一虚拟身份，不再泄漏宿主 UID/GID。
- `setuid/setgid/setreuid/setregid/setresuid/setresgid` 只允许写入当前虚拟
  ID；`setgroups` 返回 `EPERM`，`setfsuid/setfsgid` 保持虚拟身份不变。
- Manifest 解析 `<uses-permission>` 与 `<uses-permission-sdk-23>` 声明序；
  `Context.checkSelfPermission/checkCallingPermission` 对已声明权限返回
  `PERMISSION_GRANTED`、未声明返回 `PERMISSION_DENIED`，enforce API 抛
  `SecurityException`；PackageInfo 暴露同一 requestedPermissions 数组。
- `uses-permission` 的 `maxSdkVersion` 进入请求快照；低于当前 Guest
  `SDK_INT` 上限的权限即使仍出现在 Manifest 中也返回 DENIED。
- Manifest 解析 `<permission>` 的 name/protectionLevel/group；同 App 声明的
  signature 权限可自授，已知平台 signature/privileged 权限即使出现在
  requestedPermissions 中也返回 DENIED。
- 进程内维护跨 App 自定义权限定义注册表；其他 App 定义的 signature
  permission 仅在同 APK 证书时放行；不同证书即使被当前 Manifest 请求也
  返回 DENIED。证书来自 APK Signature Scheme v2/v3 signer 证书 DER。
- `Context.checkPermission(permission,pid,uid)` 校验 Guest VM PID/UID；
  跨 App PID/UID 查询即使权限名相同也返回 `PERMISSION_DENIED`，
  `enforcePermission` 使用相同身份检查。
- `revokeSelfPermissionOnKill(String/Collection)` 只登记 pending revocation，
  当前进程内继续返回 GRANTED；AppProcess 释放时应用撤销，后续进程重新从
  Manifest 快照建立权限。
- `chmod/chown/lchown/fchown` 通过统一 VFS policy；chown 只允许保持当前
  Guest UID/GID，跨身份所有权修改返回 `EPERM`，`lchown` 不跟随最终 symlink。
- Guest `umask` 为进程级独立状态，并作用于 syscall `open(O_CREAT)`、
  `mkdir` 与 libc `fopen` 的新建权限；宿主全局 umask 不再影响 Guest 模式。
- `/proc/self/attr/current` 根据 Guest UID 生成稳定的
  `untrusted_app` category label；`cgroup`、`loginuid`、`oom_score*`
  使用 Guest 投影，不再读取宿主进程状态。该 label 是可见性投影，不声明已
  建立真实 SELinux domain 强制。
- libc `fopen`、`chdir`、`rename`、`symlink`、`readlink`、`realpath`、
  `truncate`、`fchmodat`、`statfs`、`remove`、`mkdir`、`pathconf`、
  `utimensat` 已复用 syscall VFS resolver；`realpath` 返回 Guest 路径，
  `fopen` 失败返回 `NULL` 并保留 Guest errno。
- `fchmod`、`isatty` 和 `fdopendir` 已通过 Guest FD 表解析宿主持久对象；
  `fdopendir` 会把 Guest FD 所有权移交给目录句柄。
- `sendfile` 通过 Guest FD 表完成受限复制，支持显式 Guest offset 指针和输入
  当前文件位置，不再把 Guest fd 直接传给宿主。
- `readv/writev/preadv/pwritev/preadv2/pwritev2` 通过 Guest iovec 边界校验和
  Guest FD 表执行；v2 flags 当前只接受 0，非零 flags、负 offset、超限 vector
  数量和非 Guest 可访问缓冲区均返回确定 errno。libc 与直接 syscall 入口共用
  同一实现。
- `fstatfs/fstatfs64` 从 Guest FD 读取持久对象状态并写出 Android arm64
  `struct statfs`；普通文件使用宿主 filesystem 配额，proc/dev 虚拟 fd 返回
  Guest proc/tmpfs 类型，不把 Guest fd 直接传给宿主。
- `statfs` 直接 syscall 复用 VFS resolver；普通路径返回宿主配额投影，
  `/proc` 与 `/dev` 返回 Guest proc/tmpfs magic，不要求先打开再查 FD。
- `copy_file_range` 支持显式或当前文件 position、逐块部分复制、Guest offset
  回写、非零 flags 拒绝和同一文件重叠范围 `EINVAL`；源和目标均限定为
  Guest FD 表中的宿主持久对象。
- `sendfile` 同时支持 libc 和直接 SVC 入口，输入 offset 指针、当前 position、
  Guest FD 映射和部分复制语义保持一致。
- `fallocate` 支持 mode `0` 与 `FALLOC_FL_KEEP_SIZE`，拒绝未知 mode、溢出、
  无持久后端的虚拟 fd 和已加 seal 的 memfd。Darwin 使用安全扩展/恢复文件长度
  提供逻辑预分配；Android/Linux 调用宿主 `fallocate`。
- `posix_fallocate`、`posix_fadvise` 按 POSIX 契约直接返回错误号；
  `posix_fadvise/readahead` 接受 Guest FD 和合法 advice/range，非法 advice 返回
  `EINVAL`，不把宿主 fd 直接暴露给调用方。
- `fsync/fdatasync/sync` 已接通 syscall 与 libc 入口；`fsync/fdatasync` 仅对
  有宿主持久对象的 Guest FD 生效，procfs 等虚拟 fd 返回 `EINVAL`。Darwin 没有
  独立 `fdatasync` 时退化为 `fsync`，Android Guest ABI 不变。
- `utimensat` 的直接 SVC 和 libc 入口共享 VFS resolver；支持
  `AT_SYMLINK_NOFOLLOW`、空路径及 `futimens` 的 fd-relative 形式。非法 flags、
  不可读 timespec、`AT_FDCWD + 空路径` 和虚拟 fd 返回确定 errno。
- `futimes/futimesat` 将 Guest timeval 转换为 timespec 后复用同一路径策略，
  支持 fd-relative 和时间集合路径形式；负 usec 或 usec ≥ 1,000,000 返回
  `EINVAL`。
- `/proc/self/maps`、`smaps`、`smaps_rollup` 和 `mountinfo` 输出 Guest 地址空间
  与虚拟挂载；runtime 与 syscall/libc 共用同一投影，不包含宿主 data root。
- `/proc/self/task` 和 `/proc/thread-self/task` 只枚举 GuestThread；每个任务目录
  暴露 `comm/stat/status`；同时投影 `statm`、`limits` 和 `mounts`。
- `/dev/ashmem` 使用匿名临时后端，维护 name、page-aligned size 和 protection
  mask；支持 `SET/GET_NAME`、`SET/GET_SIZE`、`SET/GET_PROT_MASK`、pin 查询、
  file id、`mmap(MAP_SHARED)` 以及 NDK
  `ASharedMemory_create/getSize/setProt`。
- `/dev/full` 提供零读、写 `ENOSPC`、字符设备 stat 和 `isatty=0`；
  `/dev/tty` 在无控制终端的 Guest 中确定性返回 `ENXIO`。
- `poll/pselect/epoll` 对无宿主 fd 的 procfs、`/dev/full` 和虚拟文件计算
  Guest readiness 计数；`pselect/select` 使用映射后的最大宿主 fd 计算宿主
  `nfds`，不会因 Guest fd 编号较小而漏掉较高的宿主 fd。
- `ppoll` 支持 timespec 相对超时并转换到 host poll；空 sigmask 走完整 Guest
  fd readiness 路径，非空 sigmask 当前明确返回 `ENOTSUP`，不会静默忽略。
- `clock_getres` 对 realtime/monotonic 返回当前 1 ns 建模精度；
  `clock_nanosleep` 支持相对睡眠和 `TIMER_ABSTIME` 绝对 deadline，非法 clock
  id/flags/timespec 返回确定 errno。libc `clock_nanosleep` 按 Bionic 契约直接
  返回错误号，而不是 `-1 + errno`。
- `sched_getaffinity/sched_setaffinity` 只接受当前 Guest VM PID，向 Guest 投影
  8 个 CPU 的稳定 affinity mask；其他 VM PID 返回 `ESRCH`，空 mask、越界 CPU
  和过小/不可访问 mask 返回 `EINVAL/EFAULT`。`getcpu` 投影 CPU 0、NUMA node 0。
- `close_range` 支持批量关闭 Guest FD 和批量设置 `CLOEXEC`，同步清理 epoll
  interest、目录句柄与宿主持久对象；`CLOSE_RANGE_UNSHARE` 当前明确返回
  `ENOTSUP`，不会伪造 fd-table copy。
- `faccessat2` 复用 Guest VFS resolver，并校验 `AT_EACCESS` /
  `AT_SYMLINK_NOFOLLOW` 等 flags；未知 flags 返回 `EINVAL`。
- `epoll_pwait2` 支持 timespec 超时并复用 Guest epoll readiness；非空 sigmask
  当前返回 `ENOTSUP`，不静默忽略。
- `openat2` 接收 Guest `open_how`，校验结构长度、扩展字段、O_TMPFILE 和 resolve
  flags；`RESOLVE_IN_ROOT/BENEATH/NO_XDEV` 由现有 root confinement 满足，
  `RESOLVE_NO_SYMLINKS` 与未知 resolve 位当前明确返回 `ENOTSUP`。
- `mknod/mknodat` 支持普通文件与 FIFO，应用 Guest umask 和 dirfd 路径策略；
  CHR/BLK/SOCK 设备节点返回 `EPERM`，不会落入宿主特权 `mknod`。
- `mmap(MAP_FIXED)` 可原子替换一个完整、已登记的 Guest mapping；不存在的
  固定地址或部分范围仍返回 `ENOTSUP`，避免向宿主任意地址映射。
- `renameat2` 支持 `RENAME_NOREPLACE` 与 `RENAME_EXCHANGE`；源/目标仍分别
  经过 dirfd、root confinement 和 symlink 策略，冲突 flags 返回 `ENOTSUP`。
- `memfd_create` 保留 Guest 名称、`MFD_CLOEXEC`、`/proc/self/fd` 链接和
  `MAP_SHARED` 映射语义；`F_ADD_SEALS/F_GET_SEALS` 支持
  `SEAL/SEAL_WRITE/SEAL_FUTURE_WRITE/SEAL_SHRINK/SEAL_GROW`，并约束
  write/pwrite/ftruncate/可写 mmap。
- Manifest requested/permission 定义和延迟撤销已有进程内快照；仍没有真实
  SELinux domain 强制、完整 mount namespace，以及其余 procfs/devfs 入口。
#### 补齐范围

1. 建立 `GuestProcessIdentity`：package、appId、uid/gid、supplementary groups、
   SELinux label、data root、native library root、external root。
2. 虚拟挂载表至少覆盖：
   - `/data/data/<pkg>`、`/data/user/0/<pkg>`；
   - `/storage/emulated/0/Android/data/<pkg>`；
   - `/proc/self`、`/proc/self/fd`、`/proc/self/maps`、`/proc/self/mountinfo`；
   - `/dev/null`、`/dev/urandom`、`/dev/random`、`/dev/ashmem` 能力映射；
   - APK native library dir 和 system platform library namespace。
3. 所有路径先规范化为 Guest 绝对路径，再经过：
   - `..`/符号链接规范化；
   - `dirfd + relative path` 解析；
   - `AT_SYMLINK_NOFOLLOW`、`O_NOFOLLOW`；
   - mount 优先级与只读标记；
   - 租户目录越界拒绝；
   - 路径不存在与权限拒绝的 errno 区分。
4. `stat/statx/fstat` 投影 Guest uid/gid/mode/inode；不得泄漏宿主 app uid。
5. `openat/faccessat/readlinkat/mkdirat/unlinkat/renameat` 必须经过同一 policy。
6. FD：
   - `O_CLOEXEC`、`FD_CLOEXEC`、dup/dup3；
   - fork 后继承规则；
   - `/proc/self/fd/N` 的读链接；
   - 关闭 `DIR*`、虚拟文件 offset 和 host fd 所有权。
7. 权限来源：
   - manifest requested permissions；
   - runtime permission/granted permission 快照；
   - exported/provider 权限；
   - 明确记录未实现的 SELinux/AMS 边界，不伪造系统特权。
8. 对 socket、inotify、misc device 和 process syscall 使用相同身份与策略。
9. 执行与提权边界：
   - 检查 `mmap(PROT_EXEC)`、`mprotect(PROT_EXEC)` 与 Guest W^X；
   - `execve`/`clone`/`setuid`/`setgid`/`ptrace` 等超出租户能力的 syscall
     返回确定 errno 或结构化错误，不允许落到宿主并提权；
   - `/proc/self/maps`、`mountinfo`、`status` 只投影 Guest 地址空间和身份。

#### 验收

- 继续扩展独立的 `tools/bionic_vfs_policy_tests.sh`；当前
  `nativevm/syscall_core_smoke` 已覆盖 syscall VFS 主链和负向矩阵。
- 路径穿越、symlink、dirfd、只读挂载、越界、FD_CLOEXEC、rename/unlink
  负向矩阵全部通过。
- `/proc/self`、`/proc/self/fd/*`、`/proc/self/maps`、`/proc/self/mountinfo`
  的结构断言通过。
- 同一 APK 在宿主不同账号/路径布局下，Guest 可见路径和 errno 保持一致。
- Guest 不能通过任意路径访问宿主私有目录。

### 5.3 pthread、TLS、signal、CheckJNI 和跨线程引用

#### 现状

- `GuestThreadManager` 已覆盖 create/join/detach、mutex/cond/rwlock/barrier/
  once/spin、cleanup、cancel、TLS module、futex 和 carrier。
- `GuestSignalDispatcher` 已覆盖 per-thread mask/pending、ucontext、timer。
  每条 Guest 指令的 pending 检查先通过原子计数判断；没有待处理 signal 时直接
  返回，不再获取全局 dispatcher mutex。pending 位仍只在同一 mutex 下修改，
  快路径不改变 signal 的排队与投递语义。
- JNI handle table 已区分 local/global/weak global，并有 local frame。
- Guest Native JavaVM 的 `AttachCurrentThread` 会在当前 `GuestThread` 上记录
  `jni_env`/`jni_attached`，`DetachCurrentThread` 会清除 attached 状态；
  `GetEnv` 对未 Attach 线程返回 `JNI_EDETACHED`。
- 所有 GuestThread 当前仍复用主要 Guest JNIEnv 对象，host-side JNI bridge
  也仍复用主要 attached Env；尚未按线程创建完整独立 JNIEnv/局部引用 frame。
- 尚未实现完整 CheckJNI。

#### 补齐范围

1. JNI JavaVM：
   - `AttachCurrentThread` 为每个 GuestThread 绑定独立 JNIEnv；
   - `DetachCurrentThread` 释放 local frame、thread-local handles 和 attach 记录；
   - `AttachCurrentThreadAsDaemon` 的 daemon 生命周期与 GuestTask 一致；
   - 非法 JavaVM/JNIEnv 跨线程使用可检测。
2. 引用：
   - local ref 属于 thread/JNI frame；
   - global/weak global 可跨线程，但必须经过 handle table；
   - native 返回 local ref 自动转入当前 frame；
   - pending exception、Return、PopLocalFrame 的优先级保持 ART 语义。
3. CheckJNI：
   - 函数签名/参数宽度、jclass/jobject 类型、NULL 规则；
   - 栈上 local frame 越界、跨线程 local ref、释放后使用；
   - critical array/string 的嵌套、模式、长度和释放检查；
   - exception pending 时非法 JNI 调用诊断；
   - 输出区分 fatal/warning，并保持合法路径行为不变。
4. pthread：
   - mutex 类型/protocol、robust owner death、recursive；
   - cond clock、rwlock、barrier、spin、once 的 destroy/reinit 边界；
   - pthread key destructor（线程退出最多迭代轮数）；
   - stack/guard/affinity/scheduling 观测值；
   - detached thread 完成后的资源回收和 join race。
5. TLS：
   - initial-exec/local-dynamic/TLSDESC；
   - DTV resize、module unload、TLS destructor；
   - per-thread errno 和 Java Thread/guest pthread/JNIEnv 三者身份一致。
6. signal：
   - 进程定向与 `pthread_kill` 线程定向；
   - disposition、mask、pending、sigwait、altstack、SA_RESTART；
   - handler 修改 ucontext 后恢复；
   - 取消与 signal 同时到达的确定性。

#### 验收

- 扩展现有 `tools/thread_wait_tests.sh`、`tools/nativevm_tests.sh`。
- 新增 `tools/jni_thread_attachment_tests.sh`、`tools/jni_checkjni_tests.sh`、
  `tools/tls_lifecycle_tests.sh`、`tools/signal_thread_directed_tests.sh`。
- 开启 CheckJNI 后，所有现有合法 JNI smoke、native fixture 和设备 APK 链路
  必须继续通过。
- 跨线程局部引用、未 Detach、重复 Detach、失效 global/weak ref 必须被检测。
- ASAN/TSAN 可用的宿主平台上运行线程/TLS/signal 压力测试。

### 5.4 `DT_NEEDED` 依赖图、平台 NDK 库和 libc++

#### 现状

- `ElfImage` 解析 `DT_NEEDED`；`NativeRuntime::LoadWithDependencies`
  可按依赖优先顺序递归加载子库，可 dump 依赖名，并把当前已有平台 provider
  与 Guest 自带库区分开。
- `dlopen` 可配置 `GuestLibraryResolver`，由同一依赖图加载入口及其 `DT_NEEDED`；
  缺失库报告 parent 与具体依赖。
- `DT_SONAME` 已进入模块身份模型；同一库即使从重命名路径、APK 路径或软链接
  加载，依赖解析和卸载引用检查仍按 SONAME 归一，不会重复加载。
- 循环依赖采用延迟重定位：先映射整张图并发布导出符号，再统一 patch
  `ABS64/GLOB_DAT/JUMP_SLOT` pending relocation；A↔B fixture 可实际调用跨模块
  函数链。
- `NativeManager` 支持有序 native namespace roots；路径 canonicalize 后必须仍在
  配置根内，父目录穿越和 symlink 越界会确定失败。进程数据目录默认登记
  `nativeLibDir`，同时保留 class-loader allocator 冲突检查。
- `dlsym(handle, name)` 按模块自身及递归 `DT_NEEDED` 闭包查找；
  `RTLD_GLOBAL` 将同一闭包发布到默认 `dlsym` 作用域，`RTLD_LOCAL` 新加载模块
  默认不进入全局集合。
- `native_manager` 对 Guest AArch64 ELF 使用自研 native backend；宿主
  `dlopen` 只用于非 Guest native 路径。
- native manifest 已能审计 fixture 的 needed symbols，但覆盖库集合有限。

#### 补齐范围

1. 新增 `DynamicLoader`：
   - `DT_NEEDED` 递归解析、soname 去重、循环依赖；
   - APK `lib/<abi>`、native lib dir、平台库 namespace；
   - absolute/path/soname 查找规则；
   - 加载失败时报告依赖链，而不是只报入口文件。
2. 符号作用域：
   - global/local/weak；
   - symbol version、default/hidden；
   - `RTLD_GLOBAL`、`RTLD_LOCAL`、`RTLD_NOW`、`RTLD_LAZY`；
   - relocation 顺序、IFUNC、TLS、TLSDESC；
   - 依赖拓扑上的 init/fini 顺序、`fini_array` 和 `__cxa_atexit` 清理顺序。
3. `dlsym`/`dladdr`/`dl_iterate_phdr` 返回 Guest 模块视图，不暴露宿主 module base。
4. 平台 library provider：
   - 已有 libc/libm/libdl/liblog 符号分派继续作为稳定 ABI；
   - `libjnigraphics` 已提供 `AndroidBitmap_getInfo/lockPixels/unlockPixels`，
     VM 的 8-byte array slot 与 Android 连续 4-byte RGBA 像素在 lock 边界转换；
   - 继续补齐 libandroid 和其余 jnigraphics 高级符号；
   - 未实现符号仍返回 `UnsatisfiedLinkError`/errno，不伪造成功。
5. libc++：
   - Guest 自带 `libc++_shared.so` 按 ELF 依赖图加载；
   - 验证 exception/RTTI/STL allocator/locale/iostream 边界；
   - 禁止使用宿主静态 libc++ 对象布局替代 Guest ABI；
   - 明确 `libstdc++.so`、`libnativehelper.so`、`libicu*.so` 的投影策略。
6. 依赖图必须可 dump，供 native ABI 审计和崩溃归因。

#### 验收

- 新增 `tools/elf_dependency_graph_tests.sh`。
- fixture 包含：
  - A -> B -> C；
  - 循环 A <-> B；
  - 同名不同 soname；
  - hidden/default version；
  - weak undefined 和 lazy binding；
  - DT_NEEDED 缺失、路径越界和 class loader 冲突。
- 初始化/析构顺序 golden trace 一致。
- 卸载仍被依赖的模块必须拒绝；无引用模块卸载后 mapping、symbol、TLS、
  phdr 全部释放。
- native manifest unresolved symbol 必须为 0；新平台库必须出现在能力报告中。

### 5.5 Surface、TextureView、GL 和 SurfaceTexture bridge

#### 现状

- `runtime-libs` 有 `Surface`、`SurfaceView`、`TextureView`、`SurfaceTexture`、
  `SurfaceHolder` 和 `SurfaceControl` 类型；普通 Surface 数据面仍是 CPU
  `Bitmap + Canvas`，通过 frame-available/`lockCanvas` 发布。
- Host 通过 `GuestSurfaceHostView` 承载 Scene 显式声明的 Surface/Plugin
  节点；旧 `UiBridgeViewFactory` 和专用宿主控件已删除。
- `framework_builtins.cc` 已注册 `EGL14` 与 `GLES20` 子集：display/config/
  pbuffer surface/context 生命周期、clear/viewport、shader/program 和
  `glReadPixels`；外部 EGL window surface 可直接写入宿主 `TextureView`，
  未注册宿主 Surface 时回退 pbuffer/readPixels。
- 没有真实 frame timestamp、transform、buffer release、GLSurfaceView lifecycle
  或 GPU fence handoff。

#### 补齐范围

1. render contract 新增：
   - `SurfaceId`、`SurfaceFrame`、`SurfaceTransform`；
   - `GlContextId`、`GlSurfaceId`、`GlCommand`；
   - frame timestamp、buffer size、format、color space、generation。
2. Guest Java：
   - Surface/SurfaceTexture/SurfaceHolder 生命周期与线程约束；
   - SurfaceView/TextureView listener 回调顺序；
   - `lockCanvas`/`unlockCanvasAndPost` 与 GPU frame publish 统一；
   - native `ANativeWindow` 邻接 API 通过具名 bridge。
3. Host renderer：
   - `TextureView.SurfaceTextureListener` 驱动上下文创建；
   - `SurfaceView`/TextureView 的真实宿主 View 类型；
   - GL work 在固定 host render thread 执行；
   - guest API 只持有 opaque ID，不持有宿主 Surface/EGL handle；
   - resize、detach、activity recreate、surface destroyed 的 frame 丢弃和重建。
4. GLES/EGL：
   - 建立 Guest Java API 到 host render command 的协议；
   - 支持 EGL context/config/surface/pbuffer 最小完整生命周期；
   - shader/program/buffer/texture/framebuffer/draw/readPixels/error；
   - GL error、GL thread、context current 语义；
   - GPU fence/frame available 与 PTS。
5. Media 邻接：
   - MediaCodec/Surface 输出进入同一 SurfaceRegistry；
   - TextureView 变换矩阵和 opaque/transparent 混合。

#### 验收

- 新增 `tools/surface_bridge_tests.sh`、`tools/gl_gles_tests.sh`。
- 设备验证 SurfaceView/TextureView 能显示 shader 输出、Video frame 和
  Canvas frame，旋转/resize/recreate 后不黑屏、不泄漏 surface。
- `lockCanvas` 与 GL 同 surface 并发必须明确拒绝或序列化。
- uiautomator 之外增加截图像素断言、GL error 日志断言和 buffer 释放计数。

### 5.6 IME、系统栏控制器和无障碍事件流

#### 现状

- 文本输入目前主要由 Host materializer 的真实 EditText 回灌 Guest
  `setText`。
- `InputMethodManager`、`InputConnection`、`EditorInfo`、`InputMethodInfo`
  已存在；show/hide 经 `VmWindowInsets -> HostUiBridge -> 宿主
  InputMethodManager` 请求并记录 applied 计数，但 `InputConnection` 仍是接口
  骨架，缺少完整 editor attachment/composition 实现。
- `WindowInsetsControllerImpl` 已通过 `VmWindowInsets` 驱动宿主
  `WindowInsetsController` 的 show/hide/appearance；behavior、animation 和
  Insets 回调仍主要是 Guest 本地状态。
- `AccessibilityManager` 仍恒返回 disabled，`sendAccessibilityEvent` 基本为
  no-op；宿主物化器只同步少量 importance/liveRegion 属性。

#### 补齐范围

1. IME：
   - 本项目的“完整 IME”指 Guest App 的 IME client 契约；第三方输入法
     Service 宿主不在默认范围内，只有兼容矩阵明确需要时另行扩展；
   - Guest focus owner、EditorInfo、InputConnection；
   - `showSoftInput`/`hideSoftInput`；
   - text commit、composing、selection、surrounding text、batch edit；
   - Enter/Done/Next/Search 等 EditorAction；
   - IME insets 进入 Guest WindowInsets；
   - 焦点丢失、窗口重建、session stop 清理。
2. 系统栏：
   - Guest `show/hide`、appearance、behavior、animation 通过 host port；
   - host `WindowInsetsController` 回写真实状态；
   - insets visible/controllable 变化回调；
   - Activity recreate 后从 host 恢复状态。
3. 无障碍：
   - Guest AccessibilityManager 反映宿主 enabled/touch exploration；
   - Guest view ID -> host View 的稳定映射；
   - AccessibilityEvent 双向映射：type、class、text、contentDescription、
     checked/enabled/selected、bounds、live region；
   - AccessibilityNodeInfo/Action 的属性与 action 回灌；
   - custom AccessibilityDelegate、node provider；
   - 无障碍事件在 host main thread 按发生顺序派发；
   - 禁止把 Guest 私有对象暴露给宿主 AccessibilityService。

#### 验收

- 新增 `tools/ime_bridge_tests.sh`：Latin、中文 composition、selection、
  backspace、Enter、hide/show、window recreate。
- 新增 `tools/system_bars_tests.sh`：show/hide/appearance/behavior 和 insets
  visible/controllable 回调。
- 新增 `tools/accessibility_event_tests.sh`：事件顺序、节点属性、action 回灌、
  TalkBack/uiautomator 可见性。
- Guest `AccessibilityManager.isEnabled()` 必须与宿主真实状态一致；
  不允许长期硬编码 false。

### 5.7 完整 Service Runtime 状态机

#### 现状

- Manifest 已解析 `ServiceEntry`，但 `LifecycleConfig` 尚未形成独立
  `ServiceSpec`，foregroundServiceType、process、permission 等字段没有进入
  同一 Service 模型。
- `GuestVmState::service_records` 中的 `GuestServiceRecord` 已记录实例、
  start/bind 计数、startId、bindings、rebind_pending、foreground 和
  notification；Context/Service intrinsic 已实现 start、foreground start、
  bind、unbind、rebind、stop、stopSelf、stopSelfResult、startForeground、
  stopForeground 和 isForeground。
- 仍缺少 START_STICKY/NOT_STICKY/REDELIVER_INTENT 策略、Executor/用户/权限
  绑定、Binder death、onTaskRemoved/onTrimMemory、配置变化、异常 fail-stop
  和真正的前台通知关联；跨 Guest 进程 Service 不在当前能力内。

#### 补齐范围

1. Manifest：
   - `LifecycleConfig` 增加 `ServiceSpec`；
   - process、exported、permission、foregroundServiceType、isolatedProcess；
   - `PackageManager.getServiceInfo` 与 `ServiceRuntime` 使用同一清单模型。
2. `ServiceRuntime` 状态：
   - `NONE -> CREATED`；
   - `CREATED -> STARTED` 与 `CREATED -> BOUND` 可同时成立，不能建模为互斥分支；
   - started 计数归零且 bound connection 归零后才进入 `DESTROYED`；
   - startId、START_STICKY/NOT_STICKY/REDELIVER_INTENT；
   - bind 计数、多个 ServiceConnection、unbind 顺序；
   - `onStartCommand` 返回语义；
   - stopService/stopSelf/stopSelfResult；
   - onUnbind/onRebind；
   - foreground/background 状态、通知绑定和 stopForeground 行为；
   - onTaskRemoved、onTrimMemory、configuration change；
   - destroy 只发生一次，所有容器/回调/引用同步清理。
3. 线程与异常：
   - 生命周期在主 GuestTask/Looper 上执行；
   - onCreate/onBind/onStartCommand 抛异常时执行 AOSP 风格 fail-stop；
   - Service 崩溃不吞异常，不把后续调用派发到半销毁实例。
4. Binder：
   - local binder Stub/Proxy 生命周期；
   - ServiceConnection death/rebind 能力；
   - 不支持跨 Guest 进程 binder 时必须明确失败。

#### 验收

- 新增 `tools/service_runtime_tests.sh`。
- 覆盖 start 多次、stop、stopSelf、bind 多连接、unbind、rebind、
  foreground、Activity 退出后 Service 生命周期、session stop 清理。
- 断言每个回调次数、顺序、startId、返回值、foreground 状态和 destroy 次数。
- 持续 create/destroy/rebind 压力后无重复实例、无悬挂 `VObject*`、无监听器泄漏。

### 5.8 大型第三方 APK 覆盖

#### 现状

- `third_party_conformance_tests.sh` 只运行 Jackson tree/pretty、Gson、
  commons-lang3、okio hash。
- `target-app` 的 `RuntimeLargeAppProbe`/`RuntimeThirdPartyCoroutineFixture`
  另覆盖 Netty、RxJava、fastjson/fastjson2 和 kotlinx.coroutines 的 sentinel
  路径，但还没有统一的库级失败/取消/压力矩阵。
- `demand_report` 是静态使用面排序，不等同于执行覆盖。
- target-app 的设备测试不能代表大型商业 APK 的线程、异常和服务链。

#### 补齐范围

1. 构建分层 APK 矩阵：
   - 基础库：Jackson、Gson、Okio、Commons、Guava、Netty、RxJava；
   - JSON/序列化：fastjson、fastjson2、kotlinx.serialization；
   - 协程：kotlinx.coroutines；
   - Media/GL：视频、相机、TextureView/GLSurfaceView；
   - Service/Binder：前台服务、绑定服务、多进程声明；
   - Native/NDK：自包含 `.so`、多 `DT_NEEDED`、libc++_shared；
   - 大型商业 APK：至少两个不同厂商/加固形态，只在本地证据中使用，不写业务特判。
2. 每个 APK 记录：
   - dex/class/API 使用集合；
   - native ELF、needed 依赖和 undefined symbols；
   - 实际执行到的 A64 指令族；
   - 线程/TLS/signal/JNI 事件；
   - Provider/Activity/Service/Binder 生命周期；
   - 首个失败 phase 的 guest 栈和结构化缺口。
3. 建立 `tools/apk_compatibility_matrix_tests.sh`：
   - 导入、启动、首帧、交互、后台/前台、退出；
   - 网络、TLS、文件、SharedPreferences、数据库；
   - 至少一次 session 重建和一次 App replacement。
4. 建立 `tools/native_instruction_coverage_tests.sh`：
   - 汇总各 APK 的未知 A64 指令、fault、JIT fallback；
   - 新指令若被任何支持矩阵 APK 命中，必须有固定 fixture。
5. 建立稳定性门槛：
   - 连续 launch/stop 100 次；
   - 30 分钟线程/服务/UI soak；
   - ASAN 全量一次；
   - 无跨会话 stale pointer、FD、thread、binder、surface、JNI ref 泄漏。

#### 验收

- 受支持矩阵中的每个 APK 均可完成定义的成功路径。
- `demand_report` 中阻断成功路径的 `MISS` 类必须清零，或有明确的“不支持 API”
  结构化错误和产品级排除说明。
- fixture native manifest 和大型 APK 的 unresolved symbols 均为 0。
- 不支持指令/库/API 不得被静默忽略；错误必须能定位到 phase、组件和 Guest 栈。

### 5.9 `target-app` 测试用例

测试用例必须进入现有的 `target-app` APK，以 Guest App 身份运行，而不是只存在于
宿主 C++ 测试。统一规划如下：

- 包名继续使用 `com.coke.target`；
- 默认测试入口为现有 `MainActivity`，可通过测试按钮或测试标记触发完整探针；
- 所有探针使用固定 tag：`DexVmCompletionProbe`；
- 每个用例输出：

```text
RESULT id=<domain.case> status=PASS|FAIL|SKIP detail=<稳定描述>
SUMMARY pass=<n> fail=<n> skip=<n>
```

- 单项异常必须被记录，后续用例继续执行；
- 测试结束后输出机器可解析的 manifest，包含 ABI、API、page size、用例 ID；
- 默认设备脚本要求 `REQUIRE_COMPLETE=1` 时 `fail=0`、`skip=0`；开发诊断模式允许
  将已知缺口记为 `SKIP` 并附带缺口 ID。

#### 5.9.1 现有探针复用

| 测试 app 入口 | 已覆盖能力 | 规划补齐 |
| --- | --- | --- |
| `ExtendedViewProbe` | Surface/Texture CPU Canvas、View/Adapter、SurfaceControl 类型面 | 增加宿主真实 SurfaceView/TextureView 像素和 frame 断言 |
| `RuntimeCapabilities` | DEX/JVM 基础控制流、异常、泛型 | 保持作为所有兼容矩阵的前置 smoke |
| `RuntimeLibraryCompatibilityFixture` | Context/文件/包信息/标准类 | 增加 VFS errno、FD、路径和权限负向用例 |
| `HardenedNativeLoader` / `HardenedNativeFixture` | ELF、JNI、pthread、TLS、signal、syscall、SMC、IFUNC | 增加完整依赖图、libc++、CheckJNI、JIT 等价用例 |
| `RuntimeBindingFixture` / `RuntimeBoundService` | local bind、Binder transact | 增加 unbind/rebind/death/重复 bind/状态机顺序 |
| `RuntimeService` | startService 最小投影 | 增加 stopSelf、foreground、多 startId、destroy 一次性断言 |
| `RuntimeThirdPartyCoroutineFixture` | Kotlin coroutine、Jackson、Gson、fastjson、Netty、RxJava | 扩展完整成功/失败/取消矩阵并输出每库 sentinel |
| `MainActivity` insets/accessibility 节点 | Host Insets 读取、部分无障碍属性 | 增加 IME、系统栏双向状态和 AccessibilityEvent 顺序 |

#### 5.9.2 已实现的测试用例

| ID | 测试 app 用例 | 断言 |
| --- | --- | --- |
| `A64-STRUCT-001` | `RuntimeA64Probe.scalarFamilies()` | 分支、条件、移位、位域、乘除、符号扩展结果 |
| `A64-FP-001` | `RuntimeA64Probe.fpBoundaries()` | NaN/Inf、舍入、FPSR、转换、异常 trap |
| `A64-FP-002` | `nativevm/a64_extended_smoke` | scalar FMADD/FMSUB/FNMADD/FNMSUB 的 exact/inexact/invalid FPSR、FPCR trap 和目标寄存器不半写 |
| `A64-FP-003` | `nativevm/a64_extended_smoke` | scalar/vector FMAX/FMIN/FMAXNM/FMINNM 的 NaN payload、signaling-NaN invalid、NM quiet-NaN 忽略和 trap |
| `A64-FP-004` | `nativevm/a64_extended_smoke` | FCMP/FCMPE 的 quiet/signaling NaN、invalid flag、unordered NZCV 和 trap 不写回 |
| `A64-SIMD-001` | `RuntimeA64Probe.simdLanes()` | load/store、lane、widening、saturate、reduce |
| `A64-ATOMIC-001` | `RuntimeA64Probe.atomicsStress()` | acquire/release、CAS、exclusive、多线程一致性 |
| `A64-JIT-001` | `RuntimeA64Probe` 的 `a64.jit` | 当前明确记为 GAP；system/fault/完整 ISA 完成后才允许改为 PASS |
| `A64-BLOCK-001` | `RuntimeA64Probe` 的 `a64.block_cache` | 解码缓存 on/off 与解释器结果一致；该结果不计作 JIT |
| `A64-NJIT-001` | `RuntimeA64Probe` 的 `a64.native_jit` | GPR 访存、FP、SIMD 与条件选择在解释器/JIT 下结果一致，原生执行次数和指令数增长 |
| `A64-NJIT-002` | `a64.native_jit_control_flow` | `SUBS/CMP + B.cond` 循环由 JIT 执行，结果与解释器一致 |
| `A64-NJIT-003` | `a64.native_jit_bit_branch` | `CBZ/CBNZ/TBZ/TBNZ` 双向块出口正确 |
| `A64-NJIT-004` | `a64.native_jit_call` | `BL` 返回地址、跨块调用和 `RET Xn` 正确 |
| `A64-NJIT-005` | `nativevm/a64_decode_smoke` | `ADR`、GPR/NEON literal load 使用 Guest PC 语义，且原生指令增量精确 |
| `A64-NJIT-006` | `a64.native_jit_system` | TLS 访问经 JIT 的 TPIDR_EL0 路径完成；NZCV/FPCR/TPIDR 有宿主精确差分 |
| `A64-NJIT-007` | `a64.native_jit_fault` | JIT 非法访存转换为 Guest SIGSEGV，handler 修正 PC 后继续执行；Q31/FPSIMD state 跨 fault 保留，宿主另验证只读写 fault |
| `A64-NJIT-008` | `a64.native_jit_syscall` | JIT SVC 显式退出到共享 syscall handler，返回后恢复原生执行；设备另跑 mmap/FD/random/dlopen 组合探针 |
| `A64-NJIT-009` | `a64.native_jit_signal` | JIT BRK 进入共享 SIGTRAP/ucontext 路径；设备 signal fixture 覆盖 raise、SIGSEGV、BRK 与 timer |
| `A64-NJIT-010` | `nativevm/a64_decode_smoke` | JIT 遇到 monotonic counter 读取时显式退出 runtime boundary，返回后继续原生执行 |
| `A64-NJIT-011` | `a64.native_jit_system_libs` | JIT 开启时 `uname/gettimeofday/nanosleep/prctl/ptrace` 组合成功路径保持 598 |
| `A64-NJIT-012` | `nativevm/a64_decode_smoke` | `NOP/BTI/DSB` 在同一原生块内折叠为 no-op，后续算术与返回结果正确 |
| `A64-NJIT-013` | `nativevm/a64_decode_smoke` | JIT 将 LDADD 路由到共享 Guest 原子运行时，旧值、内存与返回结果正确 |
| `A64-NJIT-014` | `a64.native_jit_atomic` | JIT 开启时 CAS/原子压力探针保持 702 |
| `A64-NJIT-015` | `nativevm/a64_decode_smoke` | `DC ZVA` 经共享 cache/memory runtime 清零 64 字节并恢复 JIT |
| `A64-NJIT-016` | `a64.native_jit_smc` | JIT 开启时写入机器码、clear-cache、code epoch 失效和重取指令均保持 593 |
| `A64-NJIT-017` | `nativevm/a64_decode_smoke` | `MSR FPSR/DAIF` 经共享 system runtime 保留解释器掩码，返回后继续 JIT |
| `A64-NJIT-018` | `nativevm/a64_extended_smoke` | 独立 JIT CPU 重跑 carry、系统寄存器、CRC、scalar/vector FP、结构化访存和 SIMD 全量套件，结果与解释器一致 |
| `A64-NJIT-019` | `nativevm/a64_decode_smoke` | JIT 无限分支循环在第三个 block safepoint 响应取消，无取指 fault 或步骤失控 |
| `A64-NJIT-020` | `nativevm/a64_decode_smoke` | 4 个 JIT Guest 线程同时触发非法访存，各自 fault PC/寄存器和恢复结果不串线 |
| `A64-NJIT-021` | `nativevm/a64_decode_smoke` | 未知 `0xFFFFFFFF` 不得被 broad SIMD mask 接收；fallback 计数与最后 PC/opcode 可定位 |
| `A64-NJIT-022` | `a64.native_jit` | 设备侧 `VmJit` fallback/last-unsupported 诊断入口可调用 |
| `A64-NJIT-023` | `nativevm/a64_decode_smoke` | SVC boundary 计数增长，与 native instruction/fallback 指标独立 |
| `A64-NJIT-024` | `nativevm/a64_decode_smoke` | JIT code-cache mapping 计数随 CPU 实例销毁归零，不泄漏全局 block |
| `A64-NJIT-025` | `nativevm/a64_decode_smoke` | 白名单整数 NEON ADD 由 JIT 原生执行，lane 结果与解释器一致 |
| `A64-NJIT-026` | `nativevm/a64_decode_smoke` | 白名单 CNT/DUP 在同一原生块执行，bit-count 与广播 lane 正确 |
| `A64-NJIT-027` | `nativevm/a64_decode_smoke` | FMOV immediate/GPR 在同一 JIT 块执行，位模式精确 |
| `A64-NJIT-028` | `nativevm/a64_decode_smoke` | vector FABS/FNEG 无 FPSR 副作用并原生执行，lanes 精确 |
| `A64-NJIT-029` | `nativevm/a64_decode_smoke` | 600 个独立入口触发 512 块上限、FIFO 淘汰与销毁回收 |
| `A64-NJIT-030` | `nativevm/a64_decode_smoke` | 扩展 NEON fixture 经 JIT 显式 boundary 执行，不增加 unknown-opcode fallback |
| `A64-NJIT-031` | `nativevm/a64_decode_smoke` / `a64.native_jit_crypto` | AES crypto fixture 经 JIT 显式 boundary 执行，结果正确且 fallback 不增长 |
| `A64-NJIT-032` | `nativevm/advanced_load_smoke` | 新 AArch64 NativeRuntime 默认启用 decoded block cache；JIT 仍由显式开关控制 |
| `A64-SIMD-002` | `nativevm/a64_extended_smoke` | integer compare/pairwise、ABS/NEG/CLZ/RBIT/reverse、饱和 narrow、SQDMULH/SQRDMULH 的解释器/JIT 差分与非法 shape fault |
| `A64-SIMD-003` | `nativevm/a64_extended_smoke` | 饱和 shift-narrow、widening multiply-long、128-bit 向量上下半区、源/目标别名与 QC 饱和边界在解释器/JIT 下逐 lane 一致 |
| `A64-SIMD-004` | `nativevm/a64_extended_smoke` | FCSEL、FRECPE/FRSQRTE、FRECPS/FRSQRTS、FMLA/FMLS、FP invalid/inexact/除零边界 |
| `A64-SIMD-005` | `nativevm/a64_extended_smoke` | FADDP/FMAXP/FMINP、FMAXV/FMINV/FMAXNMV/FMINNMV 的 lane 合并与 NaN 处理 |
| `A64-SIMD-006` | `nativevm/a64_extended_smoke` | vector FP arithmetic 的 FPSR invalid/inexact、FPCR trap、目标向量不半写，并在解释器/JIT 下一致 |
| `A64-SIMD-007` | `nativevm/a64_extended_smoke` | half normal/subnormal、overflow、最小 subnormal 加法 inexact 和 invalid trap |
| `A64-SIMD-008` | `nativevm/a64_extended_smoke` | FMAXP/FMAXV 等 pairwise/reduction 的 NaN payload、invalid flag、trap 和 reduction 高位清零 |
| `A64-SIMD-009` | `nativevm/a64_extended_smoke` | S/H FCMGE/FCMGT 编码、GE/GT lane 差异、NaN invalid、trap 不半写 |
| `A64-ATOMIC-002` | `nativevm/a64_decode_smoke` | CASB/CASH/CASAL/CASP、字节 mask、成对内存原子交换和旧值写回 |
| `A64-NJIT-033` | `nativevm/a64_decode_smoke` | 整数 NEON compare/unary/narrow/multiply 不进入 runtime boundary，结果与解释器一致 |
| `A64-NJIT-034` | `nativevm/a64_decode_smoke` | 单/双精度 vector FADD/FSUB/FMUL/FABD/FMLA/FMLS 原生执行、精确指令计数；FPCR trap 启用后动态退回共享解释器 |
| `A64-NJIT-035` | `nativevm/a64_decode_smoke` | vector FMAX/FMIN/FMAXNM/FMINNM、FADDP/FMAXP/FMINP 与 FP reduction 原生执行，保持精确指令计数和标量高位清零 |
| `A64-NJIT-036` | `nativevm/a64_decode_smoke` | FCMEQ/FCMGE/FCMGT 原生执行、lane mask 与精确指令计数；FPCR trap 时退回共享解释器 |
| `A64-CRYPTO-001` | `nativevm/a64_extended_smoke` / `a64.crypto` | AESE/AESD/AESMC/AESIMC、PMULL/PMULL2、SHA-1、SHA-256、SHA-512 与 SHA-3 logical 的完整向量结果与宿主 oracle 一致 |
| `VFS-ROOT-001` | `RuntimeVfsProbe.privateRoots()` | files/cache/databases/shared_prefs/external 路径投影 |
| `VFS-ESCAPE-001` | `RuntimeVfsProbe.hostEscapeDenied()` / `nativevm/syscall_core_smoke` | 宿主私有目录不可见；路径穿越、只读根和 symlink 被拒绝 |
| `VFS-FD-001` | `RuntimeVfsProbe.fdLifecycle()` | CLOEXEC、dup、readlink、rename/unlink、errno |
| `VFS-FD-002` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | sendfile 直接 SVC/libc Guest FD 映射、offset 指针更新与当前位置复制 |
| `VFS-FD-003` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | close_range 批量关闭、批量 CLOEXEC、UNSHARE 边界和 Guest FD 表清理 |
| `VFS-FD-004` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | faccessat2 dirfd/flags、未知 flags 和 Guest VFS policy |
| `VFS-ALLOC-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | fallocate KEEP_SIZE、posix_fallocate、posix_fadvise/readahead、非法 mode/advice 和 Guest FD |
| `VFS-IOV-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | readv/writev/preadv/pwritev Guest iovec 边界、positioned offset、v2 flags 拒绝和 libc 路由 |
| `VFS-STATFS-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | fstatfs/fstatfs64 与直接 statfs 的 Guest FD/路径映射、Android statfs ABI 和无效 fd 拒绝 |
| `VFS-COPY-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | copy_file_range 显式 offset、当前 position、部分复制、flags 和重叠范围拒绝 |
| `VFS-FSYNC-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | fsync/fdatasync/sync 的 Guest FD、libc 路由和虚拟 fd EINVAL |
| `VFS-TIMESTAMP-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | utimensat/futimens/futimes/futimesat 显式 atime/mtime、空路径、timeval 转换、flags 与 errno |
| `VFS-SYSCALL-001` | `nativevm/syscall_core_smoke` | dirfd 相对 open/mkdir/rename、`O_NOFOLLOW`、`AT_EMPTY_PATH` 和 Guest stat uid/gid |
| `VFS-DIRFD-002` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | linkat/symlinkat、fchmodat/fchmodat2/fchownat、dirfd confinement、flags 和身份限制 |
| `VFS-CREATE-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | openat2 open_how/resolve 边界、mknod/mknodat 普通文件与 FIFO、设备节点 EPERM |
| `VFS-ID-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | getgid/getegid/getresgid/getauxval 和 stat 统一返回 Guest UID/GID |
| `VFS-ID-002` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | 同值 setuid/setgid/setres* 成功，跨 ID 提权和 setgroups 返回 EPERM |
| `VFS-META-001` | `nativevm/guest_libc_vfs_smoke` | chmod 路径策略、lchown nofollow、fchown Guest FD 和跨身份拒绝 |
| `VFS-UMASK-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | Guest umask 对 open/mkdir/fopen 创建模式的隔离 |
| `PERM-001` | `core/resource_smoke` | Manifest uses-permission 声明序、Context.checkSelfPermission 正负路径和权限快照 |
| `PERM-002` | `core/resource_smoke` | checkPermission 当前 Guest pid/uid 放行、跨 Guest uid 拒绝 |
| `PERM-003` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | attr/current、cgroup、loginuid、oom_score_adj 仅输出 Guest SELinux/进程投影 |
| `PERM-004` | `core/resource_smoke` | revokeSelfPermissionOnKill 进程内延迟和释放后 DENIED |
| `PERM-005` | `core/resource_smoke` | 自定义 signature 权限解析与自授、平台 signature 权限拒绝 |
| `PERM-006` | `core/resource_smoke` | uses-permission maxSdkVersion 解析与过期权限拒绝 |
| `PERM-007` | `core/resource_smoke` | 同 App signature 自授、其他 App signature 定义拒绝 |
| `PERM-008` | `core/resource_smoke` | 不同包同证书 signature 共享与不同证书拒绝 |
| `VFS-LIBC-001` | `nativevm/guest_libc_vfs_smoke` | libc 文件入口统一路径策略、Guest errno、fchmod/isatty Guest FD 映射和 fdopendir 所有权转移 |
| `VFS-PROC-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | maps/smaps/mountinfo 只输出 Guest range、虚拟挂载和 Guest 路径 |
| `VFS-PROC-002` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | task 目录枚举、任务文件、statm/limits/mounts 和 Guest-only 内容 |
| `VFS-ASHMEM-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | /dev/ashmem ioctl 状态、ASharedMemory NDK 边界和共享映射持久性 |
| `VFS-DEV-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | /dev/full 读写/stat/isatty 和 /dev/tty ENXIO |
| `VFS-POLL-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | poll/ppoll/pselect/epoll/epoll_pwait2 readiness、timespec timeout、sigmask 边界及宿主 fd 上界映射 |
| `VFS-MMAP-001` | `nativevm/syscall_core_smoke` | MAP_FIXED 覆盖完整 Guest mapping、清零语义和越界地址拒绝 |
| `VFS-RENAME-001` | `nativevm/syscall_core_smoke` | renameat2 NOREPLACE/EXCHANGE、冲突与越界路径策略 |
| `VFS-MEMFD-001` | `nativevm/syscall_core_smoke` | memfd 名称、CLOEXEC、fd 链接、共享映射、seal 状态和写/截断/mmap 拒绝 |
| `TIME-002` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | clock_getres、相对/绝对 clock_nanosleep、timespec/flags 和 libc 错误号契约 |
| `SCHED-001` | `nativevm/syscall_core_smoke` / `nativevm/guest_libc_vfs_smoke` | Guest PID affinity mask、跨 VM PID ESRCH、空/越界 mask 和 getcpu 投影 |
| `THREAD-001` | `RuntimeThreadProbe.pthreadLifecycle()` | create/join/detach/cancel/cleanup/robust mutex |
| `TLS-001` | `RuntimeThreadProbe.perThreadIdentity()` | TLS module、DTV、errno、Java Thread/JNIEnv 一致 |
| `SIGNAL-001` | `RuntimeSignalProbe.threadDirected()` | mask/pending/ucontext/altstack/SA_RESTART |
| `SIGNAL-002` | `nativevm/signal_smoke` | blocked→pending→unblock→sigwait 完整跨越 pending 计数的零/非零状态，消费后仍可继续投递与故障恢复 |
| `JNI-ATTACH-001` | `RuntimeJniProbe.attachCycle()` | Attach/Detach、thread-local ref、异常跨越 native 返回 |
| `JNI-CHECK-001` | `RuntimeJniProbe.invalidCalls()` | CheckJNI 对非法 class/ref/thread/signature 的诊断 |
| `ELF-GRAPH-001` | `RuntimeElfProbe.neededGraph()` | A→B→C、循环、版本符号、缺失依赖错误链 |
| `ELF-GRAPH-002` | `nativevm/advanced_load_smoke` | advanced→IFUNC provider 自动递归加载、平台库跳过、依赖列表与缺失 parent/dependency 错误链 |
| `ELF-GRAPH-003` | `nativevm/advanced_load_smoke` | provider 以重命名路径加载后，advanced 的 `DT_NEEDED` 仍按 `DT_SONAME` 去重，不重复解析 |
| `ELF-GRAPH-004` | `nativevm/advanced_load_smoke` | A↔B 互相依赖模块先加载全图，再统一解析延迟 JUMP_SLOT，跨模块调用链返回正确结果 |
| `ELF-GRAPH-005` | `nativevm/guest_native_search_smoke` | namespace roots 有序解析、缺失诊断、父目录穿越和 symlink 越界拒绝 |
| `ELF-GRAPH-006` | `nativevm/advanced_load_smoke` | `dlsym(handle)` 搜索递归依赖闭包，`RTLD_GLOBAL` 发布到默认符号作用域 |
| `PLATFORM-JNIGRAPHICS-001` | `a64.jnigraphics` | Guest native 读取 BitmapInfo、lock 像素、写入 2×2 RGBA 像素，unlock 后 Java Bitmap 可见；解释器和 JIT mode 均通过 |
| `PLATFORM-SYSPROP-001` | `RuntimePlatformProbe` | `SystemProperties.get/getInt/getBoolean` 读取宿主平台值，缺失键返回调用方默认值 |
| `PLATFORM-LRU-001` | `RuntimePlatformProbe` | LRU 的访问顺序、最旧项淘汰、淘汰计数和 resize/evictAll 与 Android 契约一致 |
| `PLATFORM-JAVA8-001` | `RuntimePlatformProbe` | 缺失外层实现的 streamsupport marker interface 按实际二进制名可加载 |
| `PLATFORM-MEDIA-001` | `RuntimePlatformProbe` | PlaybackState Builder 复制与 custom action、MediaDescription 元数据、Rating 各评分风格值语义 |
| `PLATFORM-MEDIA-002` | `RuntimePlatformProbe` | 同进程 MediaSession/Controller 的 play/pause/seek/custom action、State/Metadata 订阅和 session release |
| `PLATFORM-NOTIFICATION-001` | `RuntimePlatformProbe` | RemoteInput 结果往返、Person、Action remote inputs、MessagingStyle 消息顺序与通知内容投影 |
| `UI-TRANSITION-001` | `RuntimePlatformProbe` | Transition target/exclude、时长/延迟、listener start/end、TransitionSet 顺序与成员访问 |
| `PLATFORM-XML-001` | `RuntimePlatformProbe` | KXML serializer 写出文档，pull parser 读回元素、属性与文本，并校验编码枚举 |
| `UI-WEBVIEW-001` | `RuntimeInputUiProbe` | data-directory suffix 仅允许设置一次；destroy 幂等，销毁后 loadUrl 抛 IllegalStateException |
| `UI-A11Y-COLLECTION-001` | `RuntimeInputUiProbe` | 集合行列、层级、选择模式和 item 跨行列/heading/selected 元数据可设置、复制和读回 |
| `ELFX-001` | `RuntimeElfProbe.libcxxShared()` | exceptions/RTTI/STL allocator/locale |
| `GFX-SURFACE-001` | `RuntimeGraphicsProbe.surfaceCanvas()` | CPU Canvas publish、frame callback、resize/release |
| `GFX-TEXTURE-001` | `RuntimeGraphicsProbe.textureLifecycle()` | attach/detach/recreate/frame timestamp |
| `GFX-GL-001` | `RuntimeGraphicsProbe.eglGlesRoundtrip()` | context/surface/shader/readPixels/error |
| `UI-IME-001` | `RuntimeInputProbe.imeComposition()` | commit/composition/selection/action/insets |
| `UI-BARS-001` | `RuntimeInputProbe.systemBars()` | host show/hide、appearance、insets callbacks |
| `A11Y-001` | `RuntimeAccessibilityProbe.eventOrder()` | event type/text/bounds/action 顺序 |
| `A11Y-002` | `RuntimeAccessibilityProbe.nodeProvider()` | NodeInfo、delegate、collection/range/actions |
| `SVC-001` | `RuntimeServiceProbe.startStop()` | onCreate/onStartCommand/startId/stopSelf/destroy |
| `SVC-002` | `RuntimeServiceProbe.bindUnbind()` | bind 计数、onBind/onUnbind/onRebind、connection |
| `SVC-003` | `RuntimeServiceProbe.foreground()` | startForeground/stopForeground/isForeground |
| `APK-NET-001` | `RuntimeLargeAppProbe.netty()` | Netty bind/accept/read/write/shutdown |
| `APK-RX-001` | `RuntimeLargeAppProbe.rxJava()` | scheduler/backpressure/cancel/error |
| `APK-JSON-001` | `RuntimeLargeAppProbe.jsonLibraries()` | Jackson/Gson/fastjson/fastjson2 sentinel |
| `APK-STRESS-001` | `RuntimeLargeAppProbe.repeatLaunch()` | 100 次启动/停止、线程/FD/ref/surface 无增长 |

测试 app 文件按域列（均为当前实际入口）：

```text
target-app/src/main/java/com/coke/target/
  RuntimeA64Probe.java
  RuntimeA64ProbeNative.java
  RuntimeVfsProbe.java
  RuntimeThreadJniProbe.java
  RuntimeElfProbe.java
  RuntimeGraphicsProbe.java
  RuntimeInputUiProbe.java
  RuntimeServiceProbe.java
  RuntimeLargeAppProbe.java
  RuntimeCompletionProbe.java       # 聚合 runner，只负责顺序/汇总
target-app/src/main/cpp/
  runtime_a64_probe.cpp
  hardened_cxx_shared.cpp
  hardened_dependency_entry.cpp
  hardened_dependency_leaf.cpp
  a64_block_cache.S
  a64_block_cache.cpp
```

线程、signal、TLS 与 JNI 用例由 `RuntimeThreadJniProbe` 聚合；IME、系统栏与
无障碍由 `RuntimeInputUiProbe` 聚合。最终以实际类名为准。

#### 5.9.3 设备执行入口

`tools/runtime_completion_tests.sh` 已实现，执行：

1. 构建并安装 Host、`target-app`；
2. 清空 Session，启动 target-app；
3. 触发 `RuntimeCompletionProbe`；
4. 收集 `DexVmCompletionProbe` 日志和 `uiautomator` 结果；
5. 对通过项、缺口项和失败项分别汇总；
6. 生成 `build/reports/runtime-completion/` 下的文本和 JSON 报告。

当前设备验收结果：

```text
runtime completion: pass=66 gap=1 fail=0
RUNTIME COMPLETION BASELINE PASS
```

因此当前 `REQUIRE_COMPLETE=1` 应当失败，直到 system/fault/完整 ISA 的剩余
AArch64 JIT 边界闭环。

测试 app 的 fixture 必须可以被同一 APK 的后续 session 重复执行；测试产生的文件、
Service、线程、Surface 和 JNI ref 在单个用例结束时清理。

### 5.10 工作包和追踪标识

| ID | 工作包 | 前置依赖 | 主要产物 |
| --- | --- | --- | --- |
| A64-01 | 用户态 ISA/FP/SIMD/原子完整化 | 基线观测 | decoder、ISA fixture、fault model |
| A64-02 | AArch64 JIT 与失效 | A64-01、GC/线程安全点 | IR、code cache、解释器 fallback |
| BIONIC-01 | VFS policy 与 Guest 身份 | 基线观测 | mount table、path policy、errno 表 |
| THREAD-01 | pthread/TLS/signal 完整边界 | BIONIC-01 | 线程/TLS/signal 扩展语义 |
| JNI-01 | JNI thread attachment / CheckJNI | THREAD-01 | thread-local Env、CheckJNI 诊断 |
| ELF-01 | `DT_NEEDED` 图与符号作用域 | A64-01、BIONIC-01 | dynamic loader、dependency dump |
| PLATFORM-01 | 平台 NDK provider / libc++ | ELF-01 | platform registry、libc++ ABI 回归 |
| GFX-01 | Surface/TextureView/GL bridge | A64-01、JNI-01、PLATFORM-01 | frame/GL 协议、host presenter |
| UI-01 | IME、Insets、无障碍 | GFX-01、JNI-01 | typed input/accessibility ports |
| SVC-01 | Service Runtime 状态机 | THREAD-01、JNI-01 | ServiceRecord、bind/start/foreground |
| APK-01 | 大型 APK 矩阵与 soak | GFX-01、UI-01、SVC-01 | compatibility matrix、coverage report |

表中的依赖是语义依赖；“一次性交付”要求所有工作包在同一最终验收中闭合，
不能把某一项单独标记为最终交付。

## 6. 一次性交付的依赖顺序

以下只是同一变更集内部的依赖顺序，不表示分批发布：

```text
1. 测试基线与观测口径
   |
   +--> 2. AArch64 decoder/fault/FP/SIMD/atomics
   |       |
   |       +--> 3. AArch64 JIT
   |
   +--> 4. Bionic VFS/process identity
   |       |
   |       +--> 5. pthread/TLS/signal/JNI thread ownership
   |
   +--> 6. ELF dependency graph/platform libs/libc++
           |
           +--> 7. Surface/GL
           +--> 8. IME/system bars/accessibility
           +--> 9. Service Runtime
                   |
                   +--> 10. 大型 APK 矩阵与稳定性门禁
```

合并门禁：

- 任何能力改动未完成单元、集成、ASAN 和至少一个设备路径前，不合并；
- 所有能力共享同一 decoder、JNI handle table、VFS policy、render contract 和
  session state，禁止复制临时实现；
- 最后统一跑全量测试并生成一份兼容矩阵报告。

## 7. 验收矩阵

| 能力 | 单元/负向 | 宿主机集成 | 设备 | 稳定性/性能 |
| --- | --- | --- | --- | --- |
| A64 ISA | 全指令族 golden | native fixture | target/大型 APK native | JIT vs 解释器差分 |
| FP/SIMD | NaN/Inf/NaN payload/rounding | NEON fixtures | Camera/Media/GL | 长时间随机运算 |
| 原子/内存序 | acquire/release/exclusive | 多线程 stress | Service/Netty | TSAN/ASAN |
| VFS | 路径逃逸/errno | file/socket fixture | 真实 APK 文件链 | FD soak |
| pthread/TLS | create/join/cancel/TLS unload | 多线程 fixture | 大型 APK worker | 100 launch / 30min soak |
| signal | thread/process directed | ucontext recovery | native signal module | 并发 signal stress |
| CheckJNI | 非法 signature/ref/thread | JNI full/deep | 合法 APK 开启 CheckJNI | 零回归 |
| ELF | needed cycle/version | advanced load | 多 .so APK | reload/unload soak |
| Surface/GL | lifecycle/error | CPU/GPU fixture | TextureView/SurfaceView | frame/fence/surface leak |
| IME | composition/action | real EditText bridge | 中文输入/rotate | focus/activity recreate |
| Insets/System bars | show/hide/appearance | host controller | emulator | recreate restore |
| Accessibility | node/action/event | host tree mapping | uiautomator/TalkBack | event ordering |
| Service | full state machine | local binder fixture | foreground/background | repeated bind/unbind |
| Third-party APK | API trace | library fixtures | compatibility matrix | 100 launches / soak |

所有测试必须保存：

- 输入 APK 的 manifest、dex/native inventory；
- 软件版本、ABI、page size 和 API level；
- 首次失败 phase、Guest 栈、JNI trace、A64 trace；
- UI 截图/无障碍树；
- unresolved symbol 和 unknown instruction 统计。

## 8. 完成门槛

本补齐任务完成必须同时满足：

1. 受支持 AArch64 用户态 ISA 的 decoder 覆盖率报告无未知编码缺口；未知编码
   只在明确不在支持范围时失败。
2. JIT 开启和关闭的 Guest 行为、异常、线程、GC、signal 和 JNI 结果一致。
3. VFS 负向测试证明 Guest 无法越出租户目录；路径/FD/errno 稳定。
4. 所有合法 JNI fixture 在 CheckJNI 模式下通过，非法跨线程/ref/signature
   测试被稳定检测。
5. ELF 依赖图加载、初始化、卸载和符号作用域测试全部通过；native manifest
   unresolved symbols=0。
6. Surface/TextureView/GL 在设备上可显示并可在 resize/recreate 后恢复。
7. IME、系统栏和无障碍事件流有设备端可观察证据，不是仅类可链接。
8. Service Runtime 状态机测试覆盖所有生命周期转移，且无重复 destroy/悬挂实例。
9. 大型 APK 矩阵达到约定成功路径；任何未支持项有结构化、可定位失败。
10. Debug/Release/Lint、architecture boundary、ASAN、hygiene、设备回归和 soak
    全部通过。

## 9. 非目标

- 不执行 EL1/SVC 特权模式和真实 Android system_server；
- 不承诺 Guest 能绕过宿主安全边界访问任意系统文件；
- 不为特定 APK、包名、加固库或业务类名添加兼容分支；
- 不用静默 no-op 代替未实现的系统能力；
- 不通过放宽测试断言、删除负向测试或跳过 ASAN 达成绿灯；
- 不在 JIT 中复制一套与解释器不同的指令语义。

## 10. 维护要求

每个能力落地时必须同步更新：

- 能力矩阵的实际状态；
- 新增测试入口和 fixture 的 manifest；
- `tools/architecture_boundaries.sh` 中对应模块方向；
- native ABI/平台库能力清单；
- 设备兼容矩阵和已知限制；
- 相关文件中的“TODO/后置/no-op”注释，已完成即删除，未完成必须明确原因。

## 11. 基线证据索引

以下路径用于把文档判断绑定到当前源码；实现过程中若文件迁移，应同步更新索引：

| 领域 | 当前证据 |
| --- | --- |
| AArch64 ISA / 解码块缓存 | `nativevm/a64_cpu.cc`、`a64_cpu_state.cc`、`a64_cpu_fp.cc`、`a64_cpu_vector.cc`、`a64_cpu_jit.cc`、`a64_cpu_memory.cc`、`a64_cpu_internal.h`、`nativevm/a64_cpu.h`、`nativevm/a64_crypto.cc`、`nativevm/a64_crypto.h`、`target-app/src/main/cpp/a64_block_cache.S`、`target-app/src/main/cpp/runtime_a64_probe.cpp` |
| AArch64 测试入口 | `tools/nativevm_tests.sh` |
| VFS/syscall | `nativevm/syscall_runtime.h`、`nativevm/syscall_{dispatch,fd,vfs,io,event,net}.cc`、`nativevm/native_runtime.cc`、`nativevm/process_fs.cc` |
| pthread/TLS | `nativevm/guest_thread.h`、`nativevm/guest_futex.h`、`nativevm/guest_address_space.h` |
| signal | `nativevm/guest_signal.h`、`nativevm/guest_signal.cc` |
| JNI 线程与引用 | `guest_jni/jni_env.cc`、`guest_jni/handle_table.h`、`native_binding/guest_native_jni_runtime.cc` |
| ELF 依赖与重定位 | `nativevm/elf_image.h`、`nativevm/elf_image.cc`、`native_binding/native_manager.cc`、`target-app/src/main/cpp/hardened_dependency_*` |
| native 能力审计 | `tools/generate_native_manifests.py`、`build/native-manifests/`（生成物） |
| Surface/GL | `runtime-libs/src/main/java/android/view/Surface.java`、`SurfaceView.java`、`TextureView.java`、`android/graphics/SurfaceTexture.java`、`core/framework_builtins.cc` 的 EGL/GLES 面 |
| Host View 映射 | `app/src/main/java/com/dexvm/host/scene/GuestSceneView.java`、`GuestSurfaceHostView.java`、`SceneCanvasRenderer.java` |
| IME/系统栏 | `runtime-libs/src/main/java/android/view/WindowInsetsControllerImpl.java`、`android/view/inputmethod/`、`core/ui_host_bridge.*`、`app/src/main/java/com/dexvm/host/platform/HostUiBridge.java` |
| 无障碍 | `runtime-libs/src/main/java/android/view/accessibility/AccessibilityManager.java`、`AccessibilityEvent.java`、`AccessibilityNodeInfo.java` |
| Service | `app/src/main/cpp/core/framework_builtins.cc`、`runtime-libs/src/main/java/android/content/ServiceConnection.java`、`apk_resources/session.h` 的 `ServiceEntry` |
| 第三方库 | `tools/third_party_conformance_tests.sh`、`tests/core/third_party_smoke.cc`、`tests/third_party-src/` |
| 大型 APK 需求排序 | `tools/demand_report/demand_classes.tsv`、`tools/demand_report/report.txt` |
| 现有 UI/设备回归 | `tools/ui_bridge_tests.sh`、`tools/imported_apk_tests.sh` |

这些索引描述的是文档编制时的事实基线。每项能力完成后必须用对应新测试覆盖上述
“缺口”列，而不能只删除文档条目。

## 12. 本轮实施结果

本轮新增并已验证：

- `RuntimeCompletionProbe` 与 8 个 Guest 域探针；
- AArch64 解码块缓存、运行时开关、代码 epoch 失效以及与解释器共享完整 decoder；
- JNI `AttachCurrentThread`/`DetachCurrentThread` 状态与非法引用异常；
- 递归 `DT_NEEDED` 加载、真实 `libc++_shared.so` 打包和共享 C++ allocator/异常；
- 宿主 EGL pbuffer/context、shader 编译链接和 readPixels；
- IME/系统栏宿主请求通道及可观测 applied 计数；
- Service start/bind/unbind/rebind/stop/stopSelf/foreground/destroy 状态机；
- Unsafe 数组边界、`Class.isRecord`、`Class.getProtectionDomain`、
  `Unsafe.unalignedAccess` 等大型库阻断点；
- fastjson2 与 Netty 库级成功路径。

设备验收命令：

```bash
REQUIRE_COMPLETE=1 bash tools/runtime_completion_tests.sh
```

报告路径：

```text
build/reports/runtime-completion/latest.log
```

当前边界仍需在更大矩阵中继续验证：

- 已有 AArch64 原生 JIT 基线：`VmJit` 为 GPR/整数 NEON 数据流、访存、
  PC-relative 操作和直接控制流生成宿主 AArch64 机器码，建立可执行 code cache，
  并通过设备 fixture 与宿主精确指令计数验证原生执行；
- 完整 JIT 仍未完成：counter/system 全矩阵、完整异常 frames 与 safepoint 尚未
  闭环，因此 `a64.jit` 保持 GAP；
- ELF 循环依赖、完整 namespace/search path 和更大依赖图尚未作为独立压力项；
- IME 的 composition/candidate 双向流、无障碍 provider/action 全事件顺序
  仍需扩大设备矩阵；
- 商业 APK 的 100 次启动、30 分钟 soak、ASAN 和服务/线程/FD 泄漏门槛
  仍应作为独立发布验收执行。
