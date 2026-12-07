# 当前实施状态

> 更新时间：2026-12-07
> 基线：`35df320 feat(runtime): project guest proc identity and drawer visibility`
> 本文是各设计、规格、实施和测试文档的当前状态入口。正文中的章节编号、
> Android/ART 行为规格和未来阶段仍保持原意；本文记录已经落地并验证的边界。

## 1. 当前结论

独立测试 APK 已能在本机可见 Android Emulator `emulator-5554`（API 36、
arm64-v8a）经设备内 MCP 导入，并按普通应用会话完成安装、启动、生命周期和
首帧提交。`tools/imported_apk_tests.sh` 当前完整通过，最终输出
`IMPORTED APK TEST PASS`。

需要区分“导入 APK 主链通过”和“完整 Bionic 语义通过”：当前 target APK 的
生命周期、首帧、native fixture 和完整 `nativeHookProbe` 均可运行。报告已形成
Java/JNI/libc/syscall/raw procfs 的统一 UID/GID、FD、ELF、maps、线程、子进程、
socket、popen 和文件系统结果。此前的 `memmove dst=0` 根因是 A64 单寄存器
pre/post-index 存取漏掉基址写回，破坏 libc++ `std::string`；后续栈 canary
失败则由 `statfs/statvfs` 桩超出 AArch64 结构大小导致。两项均已修复并有设备回归。
这不等于任意加固 APK 自动通过；完整 A64 ISA/JIT、完整 JNI 边界、
libc++/NDK 平台库和商业 APK 矩阵仍是缺口。逐项状态见
[Guest Native / Bionic 缺口清单](guest-native-bionic-gap-checklist.md)。

### 知乎 11.14.0 实测进度

设备内通过 MCP 运行
`futureve-app-market(zhihuwap64)-release-11.14.0(41410)-arm64-v8a-bangcle.apk`
（SHA-256 `92cc6ae0e8e9f03aa28789e31f19ec5f65aca6ed60c7cbfcb94f000d69b1f52d`）。
当前已验证的真实链路：

```text
ZhihuApplication
  -> libDexHelper.so
  -> Guest A64 ELF
  -> JNI_OnLoad
  -> APK certificate integrity check
  -> application.create
  -> application.attachBaseContext
  -> provider[0..28] create/attachInfo/onCreate
  -> libbangcle_crypto_tool.so / libtquic_jni.so / libpangleflipped.so
```

本轮由知乎实际执行暴露并修复的通用问题：

- A64 extended-register offset、8 种 extend、SP 基址与 32/64 位 load/store。
- A64 extended-register add/sub、signed byte/halfword/word load、`EXTR/ROR`。
- SIMD `STR/LDR Q` 的 post-index/pre-index/unscaled 地址模式。
- `STLR` 不再被误当成 `STXR` 从而把寄存器 31 写成 SP。
- `SBFIZ` 不再错误保留目标寄存器低位。
- ELF `STB_WEAK` 未定义符号按 ABI 绑定为 0。
- Guest `dlsym(RTLD_DEFAULT, name)` 在 Guest 模块未命中时回落到已注册的
  capability thunk，修复加固壳自行构建 `g_func_map` 的路径。
- `_ctype_` Guest 数据表、`random/srandom`、`ALooper_*`、FD 检查函数、
  `android_fdsan_exchange_owner_tag` 和常用 wmem 接口。

尚未把“知乎完整进入主界面”列为通过：最新构建已越过签名校验和主加固初始化，
但 `libdexjni.so` 的注册表初始化仍有长链路/后续故障需要继续差分。不得把本进度
表述为“该 APK 或任意加固 APK 必然通过”。

```text
MCP initialize / tools/list                  PASS
MCP APK upload / install / launch            PASS
normal session / firstFrame.present          PASS
host View materialization                    PASS
Runtime status / ABI / native fixture        PASS
drawer / animation / Path / host Skia        optional regression
```

宿主 `uiautomator` 真控件树同时验证窗口根尺寸、交互回灌和动画状态；设备日志
确认 Guest native 资源由 Guest 路径加载：

```text
libhardened_payload.so -> guest native VM ok, no JNI_OnLoad
libhardened_fixture.so -> guest native VM ok, JNI_OnLoad version=65542 ok
```

## 2. 已落地架构

```text
Guest DEX
  -> 自研 ClassLinker + Interpreter

Guest ELF (.so)
  -> 自研 GuestAddressSpace
  -> 自研 ELF loader / relocation
  -> 自研 AArch64 CPU
  -> Guest JNIEnv / JavaVM

x86_64 Android 构建
  -> APK lib/x86_64
  -> 同 ABI Android native backend
  -> VM JNIEnvExt / JavaVMExt

Host
  -> UI bridge
  -> TLS / Font / Toast / Notification / Popup / Sensor capability bridges
```

关键事实：

- arm64 Guest ELF 使用本项目 ELF loader，不使用宿主 `dlopen/dlsym` 装载 Guest
  `.so`；Guest 原始代码页可读写、不可执行，指令由 Guest AArch64 CPU 解释执行。
- x86_64 Android 构建从导入 APK 选择 `lib/x86_64`，由同 ABI Android native
  backend 执行，JNI_OnLoad/RegisterNatives 仍绑定 VM 的 JNIEnvExt/JavaVMExt。
- 不存在 arm64 ↔ x86_64 的跨 ABI 回退。
- `JNI_OnLoad`、`RegisterNatives`、`Java_*` 入口保存为 Guest PC。
- Guest JNIEnv/JavaVM 函数表由项目实现；target fixture 所需 JNI 子集已接通。
- 设备 native 加载失败不会回退到宿主 loader。
- 解释器到 JNI 的派发由每个 `VMState` 持有，不使用进程级 Hook 注册。
- UI 和平台能力只通过显式 bridge/ABI 交互，不修改宿主 ART 方法、GOT/PLT 或
  native 指令。
- 常驻会话现在会排空运行期 `startActivity` 请求；新 Activity 完成
  `onCreate -> onResume -> onPostResume` 和首帧后，UI 桥以全量快照重基线。
- `HookProbeActivity` 作为兼容性诊断页，验证常见运行时和系统环境观察 API
  能在 VM 内完成；它不是项目目标，也不引入针对具体检测器的特判。当前设备
  实测 Activity 提交约 3.2-3.6 秒。
- Guest 运行页提供宿主侧浮窗日志：实时显示 VM 阶段，错误态高亮，可收起；
  Activity 切换期间显示明确的启动等待层。
- `String.split` 对换行、单字符、转义标点和 `\\s+` 提供通用快路径；复杂模式
  仍走 RE2J。`String.indexOf`/`substring` 改为范围拷贝，避免扫描 `/proc`
  时反复复制整段文本。
- Java `FileInputStream` 对 `/proc/self|pid/{cmdline,comm,status}` 做 Guest
  进程身份投影：cmdline 为 Guest 包名，comm/status Name 使用 Linux 15 字节
  截断规则；其余 status 字段继续来自真实宿主内核视图。
- 宿主 DrawerLayout 关闭时会从无障碍树隐藏抽屉后代，避免隐藏菜单仍被
  uiautomator/辅助功能当成当前页面内容。

## 3. Guest Native VM 能力

| 能力 | 已验证范围 | 完整度 |
| --- | --- | --- |
| ABI | arm64-v8a 自研 Guest Native Machine；x86_64 同 ABI Android native backend | 🟡 arm64 target 子集；无自研 x86 CPU |
| ELF | ET_DYN、PT_LOAD、BSS、PT_DYNAMIC、PT_TLS、dynsym/dynstr、init/fini array | 🟡 常用路径；依赖图和完整 linker 语义未完成 |
| Relocation | `RELATIVE/GLOB_DAT/JUMP_SLOT/ABS64`、IRELATIVE、RELR、Android packed REL/RELA、DTPMOD/DTPREL/TPREL/TLSDESC | 🟡 已验证使用面；完整 relocation 集合未完成 |
| CPU | 整数、分支、标量/pair/字面量 load-store、acquire/release 与 exclusive、CRC32、PAC/BTI HINT、常见 NEON 结构/lane 访存、S/D/H FP、常用整数向量与转换 | 🟡 解释器覆盖面显著扩大；仍未覆盖任意 ARMv8-A、完整异常环境和 AArch64 JIT |
| JNI | 233 槽 JNIEnv/8 槽 JavaVM 全部安装 Guest thunk；常用类、字符串、数组、异常、注册、静态回调和 DirectBuffer 行为 | 🟡 ABI 完整；多项生命周期/边界未完成 |
| libc / libm | target fixture 所需的 libc/pthread/property/dladdr/getpid shim；目录枚举已接通 | 🟡 仍存在固定返回值和 ENOSYS 桩 |
| 模块 | 多模块 Guest symbol graph、跨库导出、`dlopen/dlsym/dlclose`、TLS 注册、finalizer 与引用计数 | 🟡 flags、namespace、lazy binding 和自动依赖图未完成 |
| 失败策略 | 未识别指令/符号/ABI 明确失败，不自动执行宿主代码 | ✅ 当前路径成立 |

## 4. 无 Hook 边界

完整 VM 路线下，DEX、ELF、JNI 和 native 方法执行不需要 Hook：

| 边界 | 实现 |
| --- | --- |
| Guest DEX | 自研类链接和解释器 |
| Guest ELF / native | 自研 loader、CPU、JNI 和 ABI shim |
| Guest Framework | runtime-libs、framework builtins、RuntimeService |
| UI | ViewSnapshot/ViewPatch + 输入回灌 bridge |
| TLS/字体/通知/弹层/传感器 | 显式 capability bridge |

这里保留的 bridge 是受控 ABI，不是 Hook。arm64 设备通过自研 Guest native
路径加载；x86_64 设备通过同 ABI Android native backend 加载，两者都绑定 VM
的 JNIEnvExt/JavaVMExt，不做跨 ABI 回退。

## 5. 回归入口

```bash
tools/mcp_http_tests.ps1
tools/imported_apk_tests.sh
tools/nativevm_tests.sh
tools/core_tests.sh
tools/jni_tests.sh
tools/jni_full_tests.sh
tools/jni_deep_tests.sh
tools/jni_shell_tests.sh
tools/render_tests.sh
tools/hygiene_tests.sh
tools/runtime_coverage_tests.sh
tools/native_abi_audit.sh

UI_BRIDGE_DEVICE=emulator-5554 tools/ui_bridge_tests.sh
```

2026-12-05 最近一次完整设备结果（当前可见设备为 API 36 arm64；x86_64 行来自
对应 ABI backend 回归）：

| 检查 | 结果 |
| --- | --- |
| `tools/mcp_http_tests.ps1` | HTTP initialize、tools/list 与 APK 上传/安装 PASS |
| `tools/imported_apk_tests.sh` | IMPORTED APK TEST PASS |
| MCP 导入与普通会话 | 上传、安装、启动、`firstFrame.present`、宿主 View 物化 PASS |
| 默认 UI 回归 | Runtime status 自动显示 ABI，native ELF/JNI/RegisterNatives PASS |
| 可选 UI 回归 | `RUN_ANIMATION_TESTS=1` 时执行 Drawer、滚动、Insets、无障碍、动画与 Skia |
| x86_64 native ABI | 设备 ABI 选择、JNI_OnLoad、RegisterNatives、native 导出调用 PASS |
| 启动期网络 | 首帧前的 Socket/HTTP 任务等待并重试，首帧后恢复成功，无残留离线错误 PASS |
| `tools/nativevm_tests.sh` | ALL PASS |
| `tools/core_tests.sh` | ALL PASS |
| `tools/jni_full_tests.sh` | ALL PASS |
| `tools/jni_deep_tests.sh` | regular + ASAN ALL PASS |
| `tools/jni_shell_tests.sh` | ALL PASS |
| `tools/ui_bridge_tests.sh` | host + emulator + click + render ALL PASS |
| `tools/hygiene_tests.sh` | regular + ASAN ALL PASS |
| `tools/runtime_coverage_tests.sh` | PASS |
| `tools/native_abi_audit.sh` | PASS；JNI 233+8、8 target modules、115 undefined、0 unresolved |
| `:app:assembleDebug` | PASS |
| `:app:assembleRelease` | PASS |
| `:app:lintDebug` | PASS |

## 6. 尚未承诺

- 完整 Bionic、pthread/TLS、signal、JNI 行为、AArch64 JIT 和扩展平台回归的
  实施顺序见 [完整平台运行时实施文档](nativevm-full-runtime-implementation.md)；
  当前实际完成度和阻塞项以
  [Guest Native / Bionic 缺口清单](guest-native-bionic-gap-checklist.md) 为准。
- 完整平台 P0 已完成：generated JNI/Bionic/A64/target/ABI manifests、
  `tools/native_abi_audit.sh`、Session-owned module generation。
- 完整平台 P1 基础已实现：`A64ThreadContext`、`GuestThreadManager`、
  Guest TLS/errno/pthread-specific 和基础 carrier create/join/exit；
  Guest A64 `pthread_create -> carrier -> pthread_join` 路径已通过；
  mutex/cond/rwlock/barrier/once 基础语义和 thread-safe GuestAddressSpace
  已接入；futex wait/wake 和 thread exit callback/key destructor 基础路径已接入。
  Guest cleanup push/pop、`pthread_exit` LIFO 清理、mutex/cond/rwlock/barrier
  attributes、spinlock、真实 FIFO futex wait queue/requeue/WAKE_OP、robust
  owner-death、线程属性/名称/tid/调度/亲和性和 JNIEnv 身份均已通过测试。
  内部取消状态也已成为阻塞等待的可中断源；32 个阻塞 + 8 个可运行线程压力测试
  通过，target `.so` 新增 pthread 探针返回 588。
  Android Bionic public 表面没有 pthread cancellation API，故未向 Guest 暴露
  非 Bionic 取消符号。可恢复 carrier pool 和真实 priority inheritance 调度仍是
  性能级深化项，不影响当前 Guest pthread/futex 功能语义。
- P2 常用平台面已接入：Guest `svc #0` 与 `syscall()` 共用
  `GuestSyscallDispatcher`，支持 FD/VFS 常用调用、AArch64 stat 布局、
  mmap/mprotect/munmap、4/16/64 KB Guest page 对齐、Guest
  `dlopen/dlsym/dlerror` 和 syscall futex。target `.so` 的
  `nativeSyscallProbe` 已返回 589。常用 FD/VFS 路径、符号版本、
  external IFUNC、packed RELR 和 `dl_iterate_phdr` 已接入；目标新增
  packed RELR + external IFUNC 模块，`nativeAdvancedProbe` 返回 590；
  legacy Android packed RELA 模块返回 591。共享文件 mmap/msync 和 owned
  module `dlclose` unmap 已通过；Guest module 卸载前会执行 `JNI_OnUnload`。
- P2 TLS/finalizer 已接入：PT_TLS template、每 GuestThread TLS block、
  `DTPMOD64/DTPREL64/TPREL64/TLSDESC`、`__tls_get_addr`、动态 TLS
  descriptor resolver、`DT_FINI/DT_FINI_ARRAY`、`__cxa_atexit/__cxa_finalize`
  和模块 TLS 注销已通过 host 与设备探针。target `nativeTlsProbe` 返回 592；
  Guest native/JNI fixture 22 项通过。完整 VFS 权限模型仍未完成。
- P3 JNI ABI 基础设施已接入：229 个 JNIEnv callable 槽和 5 个 JavaVM
  callable 槽全部自动安装为 Guest token，不再出现空槽或宿主函数指针；
  Guest A64 已实测调用 `GetVersion`、JavaVM `GetEnv`。行为层已接入
  Field/Call/Nonvirtual/Static A/V/varargs、字符串、基础数组与
  elements/region/critical、引用/异常、Monitor 和 DirectBuffer。target
  `nativeJniBehaviorProbe` 已在设备上完成静态方法、int 数组和 UTF 字符串往返。
  `long double`、positional varargs、monitor 并发压力和所有边界诊断仍在继续。
  `NATIVE ABI COMPLETE · probe=581` 已包含 Guest `.so -> A64 -> JNIEnv ->
  DirectByteBuffer -> Java put/get` 的完整设备探针。
- P3 Bionic 格式化面已接入：`snprintf/vsnprintf/sprintf/vsprintf`、
  fortified `*_chk` 入口、`fprintf/vfprintf/vasprintf`、Android log 与
  Guest syslog 共用独立的 AArch64 varargs/format 模块。target
  `nativeFormatProbe` 覆盖直接寄存器参数、Guest `va_list`、动态分配和
  `__android_log_print`，返回 596。常见整型、字符串、字符、指针、浮点、
  动态宽度/精度和 `%n` 已覆盖；位置参数与 `%ls` 等扩展格式仍会明确失败。
- P3 常用 libm 面已接入：常见单/双精度一元、二元和融合函数由独立
  `guest_math` 表驱动模块处理，Guest 的 GPR/FP 参数和 S/D 返回值按
  AArch64 ABI 传递。target `nativeMathProbe` 使用真实
  `pow/sin/sinf/fmaf` 调用并返回 597。
- P3 hardening 常见观察面已接入：Guest `uname` 固定返回
  `Linux/aarch64`，`gettimeofday/nanosleep/getppid/getuid/getgid`、
  `prctl` 和 `ptrace` 进入自有 syscall 路由；无调试器时 `ptrace` 返回
  `EPERM`。target `nativeSystemProbe` 返回 598。
- 完整 `nativeHookProbe` 已在 `emulator-5554` 通过：报告返回
  `libc/syscall.getuid=10214`、Guest cmdline/status、procfs/FD/maps/smaps、
  AArch64 stat/statx、popen、IPv4 loopback 和 fork/waitpid 子进程。
- `__fread_chk` 的 Bionic AArch64 ABI 参数顺序已修正，`/proc` 文件不再被读空；
  `fopen/fread/fgets/fwrite/popen/pclose` 使用 Guest 文件句柄，不向 Guest
  暴露宿主 `FILE*`。
- syscall/VFS 新增 `statx`、`getdents64`、`access/symlink/statvfs`、
  IPv4 `bind/connect/listen/accept/getsockname/sendto/recvfrom` 和
  fork/waitpid。Java `Os`、`AccountManager`、`AppOpsManager`、
  `UsageStatsManager` 的缺类/缺方法已补齐；内部/外部存储使用统一虚拟路径映射。
- P3 常用 string/ctype/conversion 面已接入：`strcpy/strcat/strncpy`、
  `strchr/strrchr/strstr`、大小写比较、span/search、`mem*` 扩展、
  `atoi/strto*` 和 ctype 函数由独立 `guest_string` 模块执行。target
  `nativeLibcProbe` 覆盖 fortified `__strchr_chk` 与真实转换路径，返回 599。
- P2 原生 socket 基础已接入：`socket/socketpair/shutdown` 复用 Guest FD 表，
  socket 数据继续通过统一 `read/write` 路径访问 Guest 缓冲；target
  `nativeSocketProbe` 完成 Unix socketpair 双向收发并返回 600。
- P3 Guest 私有环境表已接入：`getenv/setenv/unsetenv/clearenv` 使用 VM
  自己的变量表，不回读宿主环境；target `nativeEnvProbe` 返回 601。
- P3 目录枚举已接入：`opendir/readdir/closedir` 使用 Guest 目录句柄和 AArch64
  `struct dirent` 布局；target advanced probe 已在 nativevm host 回归中验证目录枚举。
- M2 内存 DEX 加载已覆盖 `byte[]`、`byte[][]`、heap ByteBuffer 和 direct ByteBuffer；
  `InMemoryDexClassLoader` 可直接读取应用自行解密到直接缓冲区的 DEX。
- P5 解释器 SMC 已接入：Guest 地址空间写操作和 `mprotect/unmap/__clear_cache`
  推进 per-range code epoch；`LSLV/LSRV/ASRV/RORV`、UBFM、`MRS CTR_EL0`、
  `DC CVAU`、`IC IVAU`、cache barrier 和 A64 HINT（含 `YIELD`/`WFE`/
  `WFI`/`SEV`）已支持。target
  `nativeSmcProbe` 覆盖指令覆写并返回 593。
- P5 编译器常量路径已补齐：修正 AArch64 logical-immediate 的 element-size
  解码，支持 `FMOV S/D` 立即数、S/D 标量 load/store、
  `FADD/FMUL/FDIV/FABS/FSQRT/FCMP/FMADD`、`CSEL` 和常用 HINT；新增
  重复位模式、标量浮点、条件选择和链式 `CCMP` 回归。逻辑立即数缺陷此前会把
  `0x30303030...` 错解为
  `0x33333333...`，并影响真实 C++ `.so` 的字符串/格式比较。
- AArch64 执行器新增 `ADCS/SBCS` 进位链、CRC32/CRC32C、`LDR` 字面量、
  `DC ZVA`、`CNTPCT_EL0`/`PMCCNTR_EL0`/CPU 识别寄存器和通用
  `FPCR/FPSR/NZCV/DAIF` 读写。FPCR 舍入、异常使能和 FPSR 累计标志已进入
  Guest 上下文，不再借用宿主浮点环境。
- SIMD/FP 新增 S/D/H 向量算术、比较、平方根、舍入、整数/浮点互转、
  `FCVTN/FCVTL/FCVTXN`、`SHL/SSHR/USHR/SSRA/USRA/SRI/SLI`、
  `SMAX/SMIN/UMAX/UMIN`、饱和加减、`MLA/MLS`、`SABD/SABA/UABD/UABA`、
  `ADDP/UADDL/UADDW/SADDL/SADDW/USHLL/XTN`、整数与 lane `DUP/UMOV/SMOV`、
  `MOVI/MVNI`。结构访存覆盖 `LD1-LD4`、`ST1-ST4`、`LD1R-LD4R` 及
  single-structure lane/post-index。
- A64 未对齐 exclusive/atomic 访问进入 Guest `SIGBUS/BUS_ADRALN`；启用
  FPCR 异常时非法浮点转换进入 `SIGFPE/FPE_FLTINV`。signal ucontext 现保存并恢复
  FPCR、FPSR、DAIF、TPIDR_EL0 和 32 个 SIMD 寄存器。
- LSE `LDADD/LDCLR/LDEOR/LDSET/LDSMAX/LDSMIN/LDUMAX/LDUMIN/SWP` 与
  `CAS` 的读改写已移入 `GuestAddressSpace` 单一写锁内执行，避免原先
  “先读再单独写”的竞态；新增 8 线程、8000 次原子累加压力回归。
- P4 Guest signal 基础已接入：每线程 blocked/pending mask、signal action 表、
  `sigaction/signal/sigprocmask/pthread_sigmask/raise/kill/tgkill/pthread_kill`、
  `sigpending/sigwait/sigtimedwait`、sigset 操作、`sigaltstack` 和
  Guest siginfo/ucontext frame。线程定向 pending signal 在目标 GuestThread
  的下一条指令 boundary 投递。非法指令、Guest 取指越界和全部解释器数据
  访存失败已路由为 `SIGILL/SIGSEGV`，`siginfo` 携带 `si_addr`，SIGSEGV
  区分 `SEGV_MAPERR/SEGV_ACCERR`；A64 `BRK` 映射为
  `SIGTRAP/TRAP_BRKPT`。handler 可通过 ucontext 修改 PC 后恢复。target
  `nativeSignalProbe` 同时覆盖 `raise`、`pthread_kill` worker、
  `SIGILL`、数据 `SIGSEGV`、`SIGTRAP`、`SIGBUS`、`SIGFPE` fault recovery 和
  `setitimer/SIGALRM`，返回 595。宿主 signal handler 链仍未完成。
- 尚未实现 arm64 设备上的 x86_64 Guest CPU 或跨 ABI 解释执行。
- 尚未覆盖任意大型商业 APK 的任意 A64 指令、完整 Bionic、pthread/TLS、
  JIT 和全部 JNI 边界。现有证据是 target/testapp 和本仓库 native 回归，
  不是“所有加固检查必然通过”的承诺。
- Guest Native/Bionic 的逐项实际缺口、当前阻塞项和实施顺序见
  [Guest Native / Bionic 缺口清单](guest-native-bionic-gap-checklist.md)。
- APK 内 `DT_NEEDED` 的自动 Guest 依赖图加载仍需扩展；当前 `target-app` 测试 APK 按
  payload -> fixture 顺序显式加载。
- Surface/TextureView/GL 和完整 IME 输入链路仍未接线。
- XML/Java 动画、帧动画、布局动画、无障碍状态、WindowInsets 读取/listener 和
  `fitsSystemWindows` 已落地；XML SVG pathData（含 A/S/T）、PathMotion、Path/PathMeasure、
  Path 布尔运算、宿主 Skia Path.op/drawPath、`Property<T,V>`、`ofObject`、
  非 View ObjectAnimator 和 AnimatorSet 依赖图也已接线。完整无障碍事件流仍待补。
- Service Runtime 目前是设计基线，尚未实现完整 `startService/bindService` 状态机。
- “使用 VM”不等于任意 APK 自动兼容；只对已建模并测试的 Android 可观察语义
  提供一致性保证。

## 7. 文档导航

- [项目总结](../README.md)
- [Guest Runtime 实施手册](runtime-implementation.md)
- [Guest Native Machine VM 主计划](guest-native-machine-vm-design.md)
- [Guest Native Machine VM 技术规格](guest-native-machine-vm-reference.md)
- [Guest Native / Bionic 缺口清单](guest-native-bionic-gap-checklist.md)
- [Guest Service Runtime 设计](service-runtime-design.md)
- [架构重构与精简方案](runtime-architecture-refactor-plan.md)
- [target-app 独立测试 APK](../target-app/README.md)
