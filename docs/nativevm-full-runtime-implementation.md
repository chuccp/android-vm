# Guest Native VM 完整平台运行时实施文档

> 状态：P0 已完成；P1 的 A64ThreadContext、GuestThreadManager、Guest TLS/
> errno、carrier 和 pthread create/join/detach/self/equal/exit 已实现。
> mutex/cond/rwlock/barrier/once、cleanup handler、key destructor、
> mutex/condition/rwlock/barrier attributes、spinlock、FIFO futex wait queue、
> requeue/WAKE_OP、robust owner-death、线程属性和 Guest/host 身份已接入。
> P1 的功能语义与 target native 探针已完成；剩余是可恢复 carrier pool 和真实
> priority inheritance 调度的性能级深化，不阻塞当前 Guest pthread 正确性。
> P2 常用 syscall/FD/mmap、Guest `svc #0`、4/16/64 KB Guest page policy 和
> Guest `dlopen/dlsym/dlerror/dl_iterate_phdr` 已接入；符号版本、外部 IFUNC、
> packed RELR、legacy Android packed REL/RELA、共享文件映射和 module unload
> 已完成。PT_TLS、Bionic per-thread TLS、传统/descriptor TLS relocation、
> dynamic TLS、`DT_FINI/DT_FINI_ARRAY` 和 `__cxa_atexit` finalizer 也已接入。
> 完整 Guest VFS 权限模型仍在继续。
> P3 常用 JNI 行为、格式化、libm、string/ctype、环境表和 socket 基础路径已接入；
> P4 signal 基础路径和 P5 解释器 SMC 已接入。AArch64 JIT 尚未实现。
> APK 导入统一经设备内 HTTP MCP，普通会话、UI/动画/Skia 和 native fixture
> 通过 `tools/imported_apk_tests.sh` 回归。
> x86_64 Android 构建从 APK `lib/x86_64` 选择 native 库，进入同 ABI Android
> native backend；arm64 构建继续使用自研 ELF loader/AArch64 CPU。不存在
> arm64 ↔ x86_64 跨 ABI 回退。
> 日期：2026-12-06
> 当前基线：[current-status.md](current-status.md)  
> 逐项实际缺口：[guest-native-bionic-gap-checklist.md](guest-native-bionic-gap-checklist.md)
> 目标：在现有 Guest Native VM 上实现完整 Bionic ABI、pthread/TLS、
> Guest signal、完整 JNI API、自修改代码语义和 AArch64 JIT，并将每一层接入
> 独立测试 APK 的导入回归。
> 2026-12-06 设备结果：完整 `nativeHookProbe` 已通过。`memmove` 根因是 A64
> pre/post-index 基址写回缺失；后续 `statvfs` ABI 尺寸越界和
> `__fread_chk` 参数顺序也已修复。完整 A64 ISA、JIT 和商业 APK 矩阵仍是后续门槛。

## 1. 目标定义

本阶段完成后，target APK 中的 arm64 native 库应满足（x86_64 同 ABI backend
单独验证 ABI 选择、JNI_OnLoad、RegisterNatives 和 native 导出调用）：

1. 不依赖宿主 ART、宿主 Guest-SO linker 或宿主 CPU 直接执行 Guest 原始代码。
2. Bionic 公开 ABI 在定义的 Android API 矩阵内完整可用，系统调用和错误语义一致。
3. Guest pthread、TLS、线程局部 errno、线程销毁和 JNI attach/detach 可用。
4. Guest signal handler 是可执行的 Guest PC，信号栈、掩码、pending 和
   `sigreturn` 由 VM 管理。
5. `JNINativeInterface` 233 个槽位和 `JNIInvokeInterface` 8 个槽位全部完成：
   保留槽为零，所有 callable 槽都有 Guest thunk。行为测试覆盖全部 API 类别。
6. Guest 对代码页的写入能够可靠失效解释器/JIT 缓存，随后取到新指令。
7. JIT 生成的是本项目自己的宿主机器码，执行结果与解释器逐项一致。
8. 独立测试 APK 覆盖 Bionic、pthread/TLS、signal、JNI 与 JIT/SMC 测试组，
   所有 native 结果由 Guest Native VM 产生。

这里的“完整 Bionic”定义为：

- Android NDK/Bionic 导出 ABI 符号全集；
- target APK 实际引用的私有/版本化符号；
- API 37 arm64-v8a 的公开 libc/libm/libdl/liblog/libandroid/libc++ ABI。

不把 Bionic 内部未导出的实现细节当作稳定性 ABI；发现目标 APK 依赖内部符号时，
将其加入显式 compatibility matrix，而不是伪装成公开稳定接口。

当前代码已经落地的能力和仍处于“未实现 / 桩 / 部分实现”状态的项目，以
[Guest Native / Bionic 缺口清单](guest-native-bionic-gap-checklist.md) 为准。
本文第 13 节之后的分阶段 PASS 是已经验证的子项，不等价于完整平台门槛全部通过。

## 2. P0 前初始基线

| 组件 | P0 前状态 | 本阶段目标 |
| --- | --- | --- |
| Guest ELF | ET_DYN、PT_LOAD、动态表、基础 relocation | 完整依赖图、TLS segment、IFUNC、版本符号、unload |
| A64 CPU | 整数/分支/访存和 fixture 所需 SIMD 子集 | 系统指令、signal 边界、完整常用 SIMD/atomic |
| Guest JNIEnv | 15 个已安装槽 | 233 槽完整表 |
| Guest JavaVM | 基础 shell + GetEnv | 8 槽完整生命周期 |
| libc | fixture 所需 thunk | Bionic ABI 符号矩阵 |
| pthread | key/value 和 mutex no-op/shim | 完整线程、futex、条件变量、TLS |
| TLS | 单 CPU `TPIDR_EL0` 存储 | 每 GuestThread Bionic TLS block |
| signal | 宿主 CrashGuard | GuestSignalDispatcher + Guest handler |
| 代码执行 | 解释器 | 解释器 + SMC invalidation + tiered JIT |
| APK 回归 | 语义/UI/native 基础组 | 增加 Bionic、pthread/TLS、signal、JNI、JIT/SMC 测试组 |

P0 前的 JNI 实现只覆盖 hardened fixture 的 `JNI_OnLoad`、`RegisterNatives`、
字符串、byte array、异常和静态 void 回调，不能作为完整 JNI 运行时。

### 2.1 P0 前检查结论

- 已按 `jni_env.h` 实测：JNIEnv 233 槽 = 4 reserved + 229 callable；
  JavaVM 8 槽 = 3 reserved + 5 callable。
- 当前 Guest JNI 仅安装 15 个 JNIEnv 槽，缺口 218 个 callable 槽。
- 当前 A64 CPU 没有 `SVC` dispatcher、Guest signal、IFUNC/RELR/版本符号和
  translation cache。
- 当前 pthread 只有 mutex no-op/shim 与 key/value，没有真正的 GuestThread、
  futex wait queue、condition/rwlock/barrier 和 carrier 饥饿处理。
- 当前 TLS 是单 CPU 的 `TPIDR_EL0` 槽，不是每线程 Bionic TLS block。
- 既有 native 报告只统计 `jni_native_fn`，需要同时统计 `guest_native_pc`。
- APK 测试入口和导出脚本以当前仓库 `tools/` 为准，不依赖已下线的旧轮次脚本。

这些检查项已纳入下面的文件结构、阶段任务和验收矩阵。

### 2.2 实施前必须同步修正的测试编排

审计中发现的旧测试编排问题已按下列口径收敛：

- 历史注释仍写“依赖链 dlopen”；
- `app/src/main/cpp/jni/contract/exam_entrypoints.inc` 仍写“native 派发钩子”、
  “设备钩子”和“dlopen”；
- `CountRegisteredNatives` 与报告列表只检查 `jni_native_fn`，必须加入
  `guest_native_pc`；
- 设备测试不得依赖宿主编译期打包的测试 APK；
- target-app 说明中的历史 dlopen 记录只能保留为历史验收，不得描述当前设备路径。

普通测试 APK 只通过 MCP 上传、安装和启动；内部统计口径继续覆盖
`guest_native_pc`。

### 2.3 P0 前第二次代码状态检查

- `ElfImage` 仍使用函数内 `static next_generation`，必须迁到
  Session/ModuleRegistry，避免两个 Guest Session 的 module ID 相互影响。
- `GuestAddressSpace` 当前直接使用宿主 `mmap()` 地址，并只有粗粒度 range；
  JIT/SMC 前必须补页级 tag、protection、code generation 和 guard metadata。
- `A64Cpu` 当前把寄存器、SP、TPIDR_EL0 放在单对象中；必须拆成每线程
  `A64ThreadContext`。
- 当前 A64 没有 `MRS/MSR`、exclusive/atomic、cache maintenance、`SVC` 和
  完整 FPCR/FPSR 路径，不能直接开始 JIT codegen。
- 当前 `TPIDR_EL0` 仅由 `SetStack` 初始化，JIT 绝不能写宿主硬件 TLS；
  Guest `MRS TPIDR_EL0` 必须返回虚拟 GuestTLS。
- 设备测试需要明确总超时和故障日志；当前统一入口是
  `tools/imported_apk_tests.sh`。

### 2.4 整体检查补充项

- 必须加入 Android 15+ 的 16 KB page-size 兼容，不能固定 4 KB。
- Bionic struct 布局要按 Guest API level/ABI 冻结，不能复用宿主结构体直接
  reinterpret。
- ELF binding 要明确 eager/lazy 和 symbol interposition 规则。
- JIT atomic memory model 需要 Guest exclusive monitor；解释器/JIT 不能只把
  exclusive load/store 当普通 load/store。
- 所有 ABI 清单应机器生成并接入 CI，防止手工漂移。
- JNI/ELF/A64/syscall 需要 fuzz/stress，不把 hardened fixture 全绿当作完整覆盖。

## 3. 强制不变量

### 3.1 执行隔离

- Guest `.text`、PLT 和 signal trampoline 保持 Guest 虚拟地址。
- Guest 代码页不映射为宿主 `PROT_EXEC`。
- JIT 只能执行本项目生成的宿主代码，不复制 Guest 原始指令直接执行。
- Guest PC 不转换为宿主函数指针。
- 宿主 signal handler 只用于捕获 JIT/CPU 运行期故障并转译为 Guest signal。

### 3.2 环境一致性

以下接口必须读取同一份 GuestProcessDomain 状态：

- Java `Process.myPid/myTid/myUid`；
- Guest `getpid/gettid/getuid/pthread_self`；
- `/proc/self/status`、`/proc/self/maps`、`/proc/self/task`；
- `dladdr`、`dl_iterate_phdr`、Guest module registry；
- Guest Binder、PackageManager 和 Service 身份。

任何接口不能单独返回宿主值。

### 3.3 失败策略

- 未实现 Bionic 符号返回明确 Guest `ENOSYS` 或结构化 loader 错误。
- 未识别 A64 指令返回 Guest `SIGILL`，并在诊断中记录 PC/mnemonic/寄存器。
- JIT 编译失败回退解释器；解释器失败不得回退宿主执行。
- Guest native crash 只终止对应 GuestThread/ProcessDomain，不拖垮宿主报告。

## 4. 目标架构

```text
Session
  owns GuestProcessDomain
    owns GuestAddressSpace
    owns GuestThreadManager
    owns GuestSignalDispatcher
    owns GuestFdTable / VfsView
    owns GuestModuleRegistry
    owns GuestNativeRuntime
      owns GuestJniRuntime
      owns GuestBionicRuntime
      owns Interpreter
      owns TranslationCache
```

每个 GuestThread：

```text
GuestThread
  tid
  A64ThreadContext
    x0..x30 / SP / PC / NZCV / SIMD
    TPIDR_EL0
  Guest stack + guard page
  GuestTLS
  JNIEnvExt
  Java Thread peer
  signal mask / pending set / alternate stack
  pthread state / join state / cleanup handlers
  current GuestTask / host carrier binding
```

宿主线程只是执行本项目解释器/JIT 的 carrier。Guest `pthread_self`、TLS、
errno 和 JNIEnv 不由宿主线程身份决定。

## 5. 推荐目录

不立即大搬迁现有 `nativevm/`，先按职责新增文件，稳定后再移动：

```text
app/src/main/cpp/nativevm/
  process/
    guest_process_domain.{h,cc}
    guest_thread.{h,cc}
    guest_tls.{h,cc}
    futex_table.{h,cc}
  memory/
    guest_page_table.{h,cc}
    guest_fault_router.{h,cc}
    translation_cache.{h,cc}
    code_generation.{h,cc}
  abi/
    linux_uapi.h
    syscall_dispatcher.{h,cc}
    guest_errno.{h,cc}
    vfs_view.{h,cc}
    fd_table.{h,cc}
  bionic/
    bionic_symbols.def
    guest_bionic_runtime.{h,cc}
    guest_stdio.{h,cc}
    guest_network.{h,cc}
    guest_dlfcn.{h,cc}
    guest_libcxx.{h,cc}
  jni/
    guest_jni_table.{h,cc}
    guest_jni_dispatch.{h,cc}
    guest_jni_va_list.{h,cc}
  signal/
    guest_signal_dispatcher.{h,cc}
    guest_signal_frame.{h,cc}
    guest_sigreturn.{h,cc}
  cpu/
    a64_thread_context.{h,cc}
    a64_ir.{h,cc}
    a64_jit_arm64.{h,cc}
    a64_jit_x86_64.{h,cc}       # 后续
```

## 6. GuestThread 与 TLS

### 6.1 `A64Cpu` 改造

当前 `A64Cpu` 自带一份寄存器状态。目标改为：

```cpp
class A64Cpu {
 public:
  A64CallResult Run(GuestThread& thread, uint64_t pc,
                    uint64_t max_steps);
 private:
  GuestAddressSpace& address_space_;
  TranslationCache& cache_;
};
```

寄存器和 TLS 移入 `A64ThreadContext`。这样线程切换不需要复制整个 CPU 对象，
也不会把不同 pthread 的 `TPIDR_EL0`、SP 和异常状态串在一起。

### 6.2 TLS 布局

GuestTLS 由 GuestThreadManager 分配并注册到 GuestAddressSpace：

```text
GuestTLS
  bionic_thread_self
  tls_slot_self
  errno
  stack_guard/canary
  dtv pointer
  pthread_specific[]
  JNIEnv pointer
  current signal frame
```

`TPIDR_EL0` 指向 GuestTLS。`__tls_get_addr`、PT_TLS template、TLS relocation、
`pthread_key_create` destructor 和 `__cxa_thread_atexit_impl` 均通过
GuestThreadManager 执行。

### 6.3 pthread 范围

至少包括：

- create/join/detach/self/equal/exit；
- mutex normal/recursive/errorcheck、trylock、timedlock、robust；
- cond init/destroy/wait/timedwait/signal/broadcast；
- rwlock/barrier/spin/once；
- key create/delete/get/set + destructor；
- cleanup push/pop；
- affinity/name/priority/CPU set；
- cancellation 基础语义；
- `pthread_kill`、`pthread_sigmask`；
- futex wait/wake/requeue；
- atfork prepare/parent/child。

目标 API 必须按响应式 Bionic 表面裁剪：NDK API 35 的 public pthread headers
没有 cancellation family，robust mutex API 也未公开。VM 可以实现内部状态机，
但不能把宿主并不存在的 public ABI 虚构成 Guest 可见 Bionic ABI。

GuestTask 负责调度状态，GuestThread 负责 native ABI 身份；两者通过稳定 TID
绑定。阻塞的 pthread 操作进入 wait queue 或 FutexTable，不阻塞所有 GuestTask。

### 6.4 A64 指令与系统寄存器完整性

“完整 Bionic/JNI”还要求目标 native 库的指令面足够完整。P0 必须生成 A64
instruction census，覆盖：

- 整数算术、逻辑、移位、位域、乘除、条件选择；
- 分支、link、return、indirect branch；
- load/store 标量、pair、register offset、unscaled、pre/post-index；
- exclusive/acquire-release atomic 与 memory ordering；
- SIMD/FP 标量、向量、转换、比较、shuffle、reduce；
- SIMD load/store multiple、structure load/store；
- PAC/authentication 与 pointer tagging；
- `MRS/MSR`：`TPIDR_EL0`、`TPIDRRO_EL0`、`CNTVCT_EL0`、`CNTFRQ_EL0`、
  `FPCR/FPSR`、`NZCV`；
- barrier、cache maintenance、`DC ZVA`、`IC/DC` 操作；
- `SVC`、`HINT`、`YIELD`、`WFE/SEV`、`NOP/BRK`。

向量寄存器不能只保留低 128 位，还需支持 target 库实际使用的 `q/d/s/h/b`
视图和 lane 操作。crypto 扩展按 target census 开启，未覆盖时产生 Guest
`SIGILL`，不能 no-op。

### 6.5 Carrier 饥饿与大线程数

Guest pthread 不得简单一对一占用宿主 carrier，否则多个 Guest 线程阻塞在
futex/IO 时会耗尽 carrier。策略：

- runnable GuestThread 绑定 carrier；
- futex/IO/cond/join wait 释放 carrier；
- 阻塞 syscall 进入 IOReactor 或同步 native wait 分类；
- Carrier 数量按 runnable + pinned native 扩容，不按 GuestThread 总数扩容；
- `@CriticalNative`/不可中断 native frame 标记 pin，避免误切换；
- 超过线程预算返回 Guest `EAGAIN`，不静默降低并发语义。

验收加入“32 个 GuestThread、8 个 carrier、mutex/futex/cond 混合等待”压力用例。

### 6.6 Host ABI 隔离

- Host 与 Guest 都是 AArch64 时也不能直接共享寄存器语义。
- Android AArch64 的 x18 是 platform register；JIT 生成代码不得占用或破坏。
  Guest 自己的 x18 保存在 `A64ThreadContext`。
- 宿主 `TPIDR_EL0` 属于 app/runtime TLS；JIT 不得 MSR 修改。Guest
  `MRS/MSR TPIDR_EL0` 由 runtime helper 读写 GuestTLS。
- Guest `FPCR/FPSR` 独立保存，宿主浮点环境在 block 进入/退出时保持一致。
- Guest SP 必须 16-byte 对齐；external thunk 进入宿主 C++ 时另外建立合法
  host stack frame。
- Guest 返回地址、PAC、BTI landing pad 和 host JIT cache 地址必须分离。
- Host sanitizer 的 TLS、shadow memory、signal handler 不能被 Guest 观察。

### 6.7 Exclusive monitor 与内存模型

Guest atomic 必须跨 GuestThread 保持一致：

```text
GuestExclusiveMonitor
  owner_tid
  address
  size
  generation
```

- `LDXR/LDAXR` 建立 exclusive reservation；
- `STXR/STLXR` 只在 reservation 仍有效时成功；
- 普通 store、other thread write、context switch、signal delivery 和 JIT
  invalidation 都按架构规则清除相关 reservation；
- `CLREX` 显式清除；
- `DMB/DSB/ISB` 映射到正确的 host memory/cache barrier；
- `LDAPR/LDADD/LDCLR/SWP/CAS` 等 armv8.1+ atomic 必须按 target census 支持；
- Guest 解释器与 JIT 共享同一内存模型，不允许 JIT 为性能弱化 acquire/release。

测试包含多线程 spinlock、CAS、seqlock、message queue 和 context switch
打断 exclusive 的 case。

## 7. Syscall 与 Bionic

### 7.0 Bionic 与 Android Java 能力的边界

“Bionic”和“Android framework 能力”不是同一层：

```text
libc/libm/libdl
  -> Bionic core
  -> Guest native ABI

libandroid/Media/Camera/Audio/GPU
  -> Android native platform capability
  -> may bridge to RuntimeService/Java

android.* Java framework
  -> runtime-libs/builtins
  -> may provide business/device capabilities to a native bridge
```

本地 NDK 27.2 API 35 stub 的 `llvm-nm -D` 行数（含版本化别名，不代表需要
逐条独立手写）：

| library | stub 导出行 |
| --- | ---: |
| `libc.so` | 1,434 |
| `libm.so` | 286 |
| `libdl.so` | 12 |
| `liblog.so` | 18 |
| `libandroid.so` | 339 |
| `libmediandk.so` | 304 |
| `libGLESv2.so` | 204 |
| `libvulkan.so` | 233 |
| `libbinder_ndk.so` | 148 |

当前 target APK 的八个 arm64 `.so` 实测合计只有 **115 个去重 undefined
symbols**：

```text
libhardened_payload.so
  __cxa_atexit/__cxa_finalize/__register_atfork

libhardened_fixture.so
  alloc/string/stdio
  pthread/TLS
  dladdr/dl_iterate_phdr
  log/property/getauxval/syscall
  __cxa_atexit/__cxa_finalize/__register_atfork
  __stack_chk_fail
  hp_alive_7f/hp_mix_7f（跨 Guest module）
```

这说明 target closure 不需要立刻实现 `libc` 的 1,434 个导出行。实施采用三层：

| 层级 | 目标 | 说明 |
| --- | --- | --- |
| T0 target closure | 115 个实际 undefined symbols | 先让 hardened native 与平台测试组闭环 |
| T1 common NDK ABI | 常用 libc/libm/libdl/pthread/NDK 平台库 | 跑普通商业 SDK |
| T2 full export ABI | public API/version manifest 全量 | 完整平台兼容 |

高层 Android Java/bridge 能力不会替代 T0/T1 的 Bionic 核心：
stdio、pthread、TLS、dl、signal 仍由 Guest native runtime 提供。

`libc` 的 1,434 个导出行包含大量 `_64`、fortify、locale、线程/进程别名和
版本化符号，不等于需要手写 1,434 套算法。实现应以 syscall/内存/线程/TLS 等
少量语义内核生成符号包装，但公开 ABI 仍需完整映射和测试。

因此不能把整个 Bionic 都改成 Java 桥：

- `malloc/memcpy/strlen` 必须是 Guest native intrinsic；
- `pthread_*` 必须有 GuestThread/TLS/futex 语义；
- `dlopen/dlsym` 必须查询 Guest module registry；
- `signal/sigaction` 必须保存 Guest PC 和 Guest context；
- `_Unwind_*`/C++ exception 需要 Guest stack/unwind；
- `open/read/write/socket` 可直接进入 SyscallDispatcher；
- `libm` 纯函数可按 target census 选择 Guest 实现或宿主 thunk。

可以桥接的是 Android 设备能力：

- `libandroid` 的 Window/Asset 能力；
- EGL/GLES/Vulkan；
- MediaCodec/Image/Camera；
- Audio/MIDI/NNAPI；
- Binder 白名单服务；
- Toast/Notification/Sensor/UI。

Bridge 的宿主侧可以由 Kotlin/Java framework 实现，但 Guest 侧仍必须是同步 C
ABI shim。不能把 `malloc()` 或 `pthread_mutex_lock()` 直接变成一次 Java
回调，否则会改变线程、TLS、errno、阻塞和性能语义。

高频调用分层建议：

| 调用类型 | 实现层 |
| --- | --- |
| 内存/字符串/原子 | 解释器/JIT + GuestAddressSpace |
| syscall 薄包装 | SyscallDispatcher -> host kernel |
| pthread/futex/TLS | GuestThreadManager + FutexTable |
| 数学纯函数 | Guest libm 或 native host thunk |
| GL/Media/Audio 控制 | native shim -> RuntimeService |
| UI/通知/传感器业务 | native shim -> capability bridge -> Java |

Java bridge 的 request/response 必须绑定 GuestThread，使用 generationed
request id；不能让阻塞 native 调用持有会阻止 Looper/GC 的宿主锁。Bridge
响应通过 GuestTask wait/wake 返回，超时和取消要映射为 Guest errno/异常。

### 7.1 统一入口

```text
Guest libc function
  -> Guest Bionic shim
  -> SyscallDispatcher
  -> VfsView / FutexTable / RuntimeService / host kernel policy
  -> Guest errno/value
```

Guest `svc #0` 也进入同一 `SyscallDispatcher`。禁止部分 libc 走 shim、部分
直接调用宿主 libc 而绕过身份和资源表。

### 7.2 符号清单

建立 `bionic_symbols.def`，由以下来源合并：

1. API 37 NDK stable API stub；
2. current Bionic 导出符号；
3. target APK 的 undefined/versioned symbol census；
4. 已知第三方 SDK 矩阵。

每项标注：

```text
symbol
library
API level
forked/versioned
signature
implementation class
test case
```

CI 检查：

- Guest module 的每个未解析外部符号都能在 manifest 命中；
- manifest 声明为 supported 的符号不得落到 ENOSYS；
- manifest 声明 unsupported 的符号必须在报告中出现，不能静默返回 0。

### 7.3 文件与内存

实现 `open/openat/close/read/write/pread/pwrite/lseek/fstat/stat/lstat`、
目录遍历、pipe、dup、fcntl、`mmap/munmap/mprotect/msync`、`clock_gettime`、
`getrandom`、`sendfile`、`copy_file_range`、eventfd、epoll 和 inotify。

`/proc` 使用 VfsView 生成：

- `/proc/self/status`；
- `/proc/self/maps`；
- `/proc/self/task/<tid>/status`；
- `/proc/self/fd/*`；
- `/proc/self/exe`；
- `/proc/cpuinfo`、`/proc/version`、`/proc/sys/*` 的白名单视图。

FD、mmap、Futex 和 signal timer 都挂在 GuestProcessDomain 生命周期上。

进程 APIs 同样进入 GuestProcessDomain：`fork/vfork/clone`、`execve`、
`posix_spawn`、`wait4/waitid`、`setsid/setpgid`。新进程拥有独立 Guest VA、
FD、TLS、signal 和 module registry；不直接把宿主 PID 暴露给 Guest。

多线程进程 `fork` 后子进程只保留调用线程；宿主载体线程、futex wait、
JNI local ref 和其他 GuestThread 不得复制到子域。`execve` 清空旧 Guest
ProcessDomain 并建立新地址空间/module registry；若执行目标不是 Guest ELF，
返回明确 `ENOEXEC`。`posix_spawn` 复用同一 Guest 进程创建路径，不直接 host
`fork+exec` 一个未隔离的第三方二进制。

### 7.4 网络

实现 socket family/type 检查、bind/connect/listen/accept/getsockname/getpeername、
send/recv、sendmsg/recvmsg、shutdown、setsockopt/getsockopt、poll/epoll。

底层可使用宿主内核 socket，但 Guest 看到的是 Guest FD 和 Guest address；
宿主 fd 不直接暴露。DNS、TLS 等高层能力继续通过 RuntimeService。

### 7.5 libm

`libm` ABI 必须覆盖 target 引用面：

- `float/double/long double` 基础函数和 rounding modes；
- `fenv`、异常标志、`feclearexcept/fetestexcept`；
- complex arithmetic；
- `nextafter/remquo/fma` 等 IEEE 754 特例；
- Bionic 的 `__math_*` 内部符号按 target census 映射；
- arm64 `rint/nearbyint` 与 FPCR 舍入模式一致。

数学库测试使用边界值、NaN/Inf、signed zero 和不同 FPCR rounding mode 差分。

### 7.6 libc++

优先提供 Guest `libc++_shared.so` ABI：

- operator new/delete；
- `__cxa_*` exception/guard；
- dynamic cast/typeinfo；
- thread-safe static；
- `std::call_once`、mutex、condition variable、thread；
- locale/iostream 最小面；
- exception unwinding 与 Guest signal/stack frame 协作。

禁止把宿主 `libc++_shared.so` 映射给 Guest 执行。

### 7.7 动态链接器完整性

Guest ELF loader 除现有 PT_LOAD/RELA 外还需补齐：

- `SYSV DT_HASH` 与 `DT_GNU_HASH`，保持 symbol lookup 语义；
- `DT_VERSYM/DT_VERNEED/DT_VERDEF` 版本化符号；
- symbol visibility、binding、weak/global/local、common symbol；
- `DT_RELR`、`R_AARCH64_IRELATIVE`、IFUNC resolver；
- `PT_TLS`、TLS relocation 和 module ID/dtv；
- `PT_GNU_RELRO` 的 guest 只读保护；
- `DT_RPATH/DT_RUNPATH` 的 Guest namespace 解析；
- `RTLD_LOCAL/GLOBAL/NOLOAD`、dependency refcount；
- `DT_BIND_NOW`、`DT_FLAGS/DT_FLAGS_1`（NODELETE/INITFIRST/GROUP 等）；
- `DT_PLTGOT`、PLT lazy binding 与 symbol interposition 顺序；
- constructor/destructor 依赖先于本模块；
- `dl_iterate_phdr`、`dladdr`、`dlinfo/dmopen` 所需的 Guest module 元数据。

缺少版本或 hash 支持时，不能仅按未版本化字符串猜测符号；必须明确报告
missing version 或 malformed ELF。

Guest loader 默认优先 correctness：若 target 需要 lazy binding side effect，
再实现 PLT resolver；不能让“先 eager 绑定”改变 IFUNC、constructor 或
interposition 可观察顺序。`GNU_RELRO`、BSS、segment flags 和 `p_align` 必须
按 Guest page-size policy 处理。

### 7.8 liblog/libandroid/平台 ABI

除 libc/libm/libdl/libc++ 外，target ABI manifest 还需覆盖：

- `__android_log_*`、`__android_log_buf_*`、log priority/tag；
- `android_get_device_api_level`；
- `android_set_abort_message`；
- `AAssetManager_*`、`AAsset_*` 的 Guest APK asset 读取；
- `ANativeWindow_*`、`ASurfaceTexture_*` 的 capability bridge；
- `__system_property_get/find/read_callback` 的 Guest property view；
- `android_getaddrinfo`/network glue 若 target 实际引用；
- `libjnigraphics` 的 bitmap 访问边界。

ANativeWindow/ASurfaceTexture 的实际 buffer 由 UI/GPU capability bridge 提供，
但句柄、生命周期和错误码必须由 GuestProcessDomain 管理。

### 7.9 Android 系统动态库使用矩阵

“可以直接使用”必须区分普通 NDK app 链接和 Guest Native VM 内部解析。
本项目不允许把宿主系统 `.so` 直接映射给 Guest 执行，也不把宿主函数地址
写入 Guest GOT/PLT。系统库按以下三类处理：

1. **Guest ABI 自研实现**：库语义依赖 Guest TLS、errno、线程、linker 或
   process identity，必须由 Guest runtime 提供。
2. **纯计算宿主 thunk**：无状态、无宿主指针、无系统资源生命周期的公开 C
   ABI，可经参数翻译后调用宿主实现。
3. **capability bridge**：需要 Surface、GL context、硬件、Binder 或系统服务
   句柄的能力，由 Guest shim 调 RuntimeService。

#### 7.9.1 Link stub、public allowlist 与 runtime availability

系统库判断必须同时检查三个事实，不能只看名字：

1. **NDK link stub**：`meta/system_libs.json` 和 sysroot 中是否存在。
2. **device public allowlist**：目标设备
   `/system/etc/public.libraries.txt` 及 system_ext/vendor/product 对应文件。
3. **runtime availability**：库是否实际安装、是否 `nopreload`、是否位于 APEX、
   Mainline module 或 OEM namespace。

三者不是同一集合。能编译链接不等于目标设备一定存在；出现在
`public.libraries.txt` 也不等于推荐 public API；实际存在私有库也不等于允许
Guest 依赖。

本地检查基线为 NDK 27.2.12479018；其 `meta/system_libs.json` 最大 API 为
35。target-app 的 compileSdk/targetSdk 为 API 37，清单生成另外读取当前
API 36 emulator 的 `/system/etc/public.libraries.txt`，不能把“NDK 当前最大 API
的清单”或某台设备的 allowlist 直接当成 API 37 目标/OEM 永久全集。

NDK system stubs 中常见库：

```text
libc.so
libm.so
libdl.so
liblog.so
libandroid.so
libjnigraphics.so
libz.so
libEGL.so
libGLESv1_CM.so
libGLESv2.so
libGLESv3.so
libvulkan.so
libmediandk.so
libcamera2ndk.so
libaaudio.so
libamidi.so
libOpenSLES.so
libOpenMAXAL.so
libneuralnetworks.so
libnativewindow.so
libsync.so
libbinder_ndk.so
```

最小 API 与 app-facing 状态（以当前 NDK manifest 对照）：

| 库 | 最小 API | 当前策略 |
| --- | ---: | --- |
| `libc/libm/libdl/liblog/libandroid/libjnigraphics/libz/libmediandk` | 21 | Guest ABI / capability |
| `libEGL/libGLESv1_CM/libGLESv2/libGLESv3/libOpenMAXAL/libOpenSLES` | 21 | GPU/Multimedia bridge |
| `libcamera2ndk.so` | 24 | Camera bridge |
| `libvulkan.so` | 24 | GPU bridge |
| `libaaudio.so` | 26 | Audio bridge |
| `libnativewindow.so/libsync.so` | 26 | GraphicBuffer/fence bridge |
| `libneuralnetworks.so` | 27 | NNAPI bridge |
| `libamidi.so` | 29 | MIDI bridge |
| `libbinder_ndk.so` | 29 | Guest Binder + 白名单 capability |

当前 API 36 emulator 的 public allowlist 还包含 `libicu.so`、`libicui18n.so`、
`libicuuc.so`、`libnativehelper.so`、`libstdc++.so`、`libneuralnetworks.so`、
`libRS.so`、`libwebviewchromium_plat_support.so` 和 HWASan runtime 等。
其中：

- `libicu*` 是公开 allowlist 库，但 NDK 没有提供完整通用 ICU app 头文件；
  仅在 target APK 明确引用并完成符号/版本 census 后兼容。
- `libnativehelper` 在 public allowlist 中，但不是通用 NDK 应用 API；默认不
  主动暴露。
- `libstdc++` 是历史兼容 stub，不能作为新 Guest C++ ABI。
- `libneuralnetworks` 在设备清单中可能标记 `nopreload`，也可能由 Mainline
  module/服务提供；不能假设已加载。
- `libRS` 是 RenderScript 兼容面；target 不引用时不移植。
- HWASan runtime 只属于 sanitizer/toolchain 运行面，不是普通业务依赖。

`libc++.so`/`libc++_shared.so` 由 NDK/APK 提供，不属于 Android system
library allowlist；Guest 必须使用自己的 Guest C++ runtime。

“公共稳定库”表示普通 NDK app 可以链接，不表示这些库可以绕过 Guest VM
直接执行。具体处理如下：

| 系统库 | Guest 实现方式 |
| --- | --- |
| `libc.so` | Guest Bionic 自研实现 |
| `libm.so` | Guest libm；纯计算函数可经受控宿主 thunk |
| `libdl.so` | Guest module registry；禁止查询宿主 linker |
| `liblog.so` | Guest ABI shim + 宿主日志服务 |
| `libandroid.so` | AAsset、NativeWindow 等 capability bridge |
| `libjnigraphics.so` | Guest bitmap handle + 宿主 Bitmap bridge |
| `libz.so` | Guest zlib，或无语义差异的纯数据宿主 thunk |
| `libc++_shared.so` | 由 Guest/APK 自带，不使用宿主 C++ runtime |
| `libEGL/GLES/Vulkan` | GPU/Surface capability bridge |
| `libmediandk.so` | MediaCodec/Buffer/Surface 经 RuntimeService |
| `libcamera2ndk.so` | Camera 经 RuntimeService |
| `libaaudio/OpenSLES/OpenMAXAL` | Audio 经 RuntimeService |
| `libamidi.so` | MIDI 设备经 RuntimeService |
| `libneuralnetworks.so` | NNAPI 经能力桥 |
| `libnativewindow.so` | Guest 句柄 + Surface/GraphicBuffer bridge |
| `libsync.so` | Guest fence 句柄 + 宿主 fence bridge |
| `libbinder_ndk.so` | Guest BinderDomain；只开放白名单系统服务 |
| `libicu*/libnativehelper.so` | public allowlist 兼容面；目标 APK 明确依赖时加入 compatibility matrix |
| `libstdc++.so` | 历史兼容 stub，禁止作为新依赖 |
| `libRS/libwebviewchromium_plat_support` | 默认不暴露，按 target 引用面扩展 |

`libEGL/GLES/Vulkan/Media/Camera/Audio/Binder` 的宿主实现可能跨进程执行
驱动或系统服务代码，这不是“把 Guest `.so` 交给宿主执行”。边界要求是：

- Guest `.so` 自身仍由 Guest ELF loader/CPU 执行；
- API 参数中只传不可伪造句柄/token；
- 驱动/服务不获得 Guest PC 或 Guest 地址空间任意写权限；
- 返回 Guest 的结果经过句柄与错误码翻译。

#### 7.9.2 非稳定或私有平台库

以下库不得作为 Guest 稳定依赖直接暴露：

```text
libart.so
libandroid_runtime.so
libnativeloader.so
libbinder.so
libutils.so
libcutils.so
libui.so
libgui.so
libhardware.so
libhidlbase.so
libselinux.so
OEM/vendor private libraries
```

`libnativehelper.so` 虽然不在“通用 NDK app API”推荐面，但确实出现在当前 API 36
设备的 public allowlist 中；它属于 compatibility-only，不能与
`libart/libnativeloader` 等完全私有库混为一类。

`libcrypto.so`、`libssl.so` 即使出现在某些系统中，也不是稳定 NDK 公共 ABI，
不能作为通用 Guest 依赖。优先让 APK 自带，或由 Guest runtime 提供兼容库。

私有库不能直接使用的原因：

- namespace/linker namespace 会阻止 app 链接；
- 符号、结构体布局和 API level 不稳定；
- OEM Android 实现差异大；
- 返回 ART、Binder、Surface 等宿主对象；
- 内部依赖宿主 TLS、libc、libc++ 和全局 linker 状态；
- 通过 Java/native 多观察面容易暴露宿主环境。

#### 7.9.3 判定规则

新增一个系统库符号时按顺序判断：

1. 是否属于 VM 核心：libc/libdl/pthread/TLS/signal？是则 Guest 自研。
2. 是否是纯计算且 ABI 稳定：可做宿主 thunk，必须做输入输出和 errno 校验。
3. 是否产生/消费系统句柄：进入 capability bridge，使用 generationed handle。
4. 是否属于私有平台库：默认禁止；只有目标 APK 明确依赖且完成 ABI census
   后才增加 compatibility namespace。

Guest ELF 的 `DT_NEEDED` 不按宿主 `LD_LIBRARY_PATH` 解析，而按以下优先级：

```text
APK lib/arm64-v8a module
  -> Guest runtime compatibility module
  -> public NDK ABI shim
  -> capability bridge symbol table
  -> explicit ENOSYS / UnsatisfiedLinkError
```

因此，“可以使用”的准确含义是：

```text
可以使用其公开 API 语义
不能直接把宿主同名 .so 交给 Guest loader/CPU
```

#### 7.9.4 public.libraries namespace

Guest module registry 需要一份按目标设备/SDK 生成的 system library manifest：

```text
name
library_path/namespace
min_api
nopreload
public_headers
guest_classification
capability_backend
```

启动/安装阶段扫描：

```text
/system/etc/public.libraries.txt
/system_ext/etc/public.libraries.txt
/vendor/etc/public.libraries.txt
/product/etc/public.libraries.txt
```

规则：

- 每个文件必须按设备实际内容解析，不跨 OEM 写死；
- 带 `64` 标记的库只用于 64-bit Guest；
- `nopreload` 表示 public namespace 可加载，但不保证 preloaded；
- public allowlist 只决定 library name 能否解析，不决定应使用 Guest shim、
  API bridge 还是 private；
- Guest `dlopen("libX.so")` 仍进入 Guest module registry，不能直接返回宿主
  handle；
- 设备不存在、namespace 未开放或 API level 不足时返回 Guest
  `UnsatisfiedLinkError`/`ENOSYS`，并记录目标库和原因。

### 7.10 stack guard、fortify、异常与崩溃归因

Bionic/NDK 编译产物常见以下 ABI，必须纳入同一 symbol manifest：

- `__stack_chk_guard`、`__stack_chk_fail`；
- `__memcpy_chk`、`__memmove_chk`、`__memset_chk`、`__strcpy_chk` 等 fortify；
- `setjmp/longjmp/_setjmp/_longjmp`；
- `_Unwind_*`、`__cxa_throw/rethrow/begin_catch/end_catch`；
- `__cxa_atexit`、`__cxa_thread_atexit_impl`、`__cxa_finalize`；
- `backtrace`、`backtrace_symbols`、`dladdr`；
- `abort`、`__assert*`、`__android_log_assert`。

Guest stack guard 保存在 GuestTLS 中，不能使用宿主 canary。unwinder 读取 Guest
`.eh_frame`、module registry 和 Guest stack，不能把 Guest frame 交给宿主
libgcc/libunwind。致命 native 错误生成 Guest tombstone/diagnostic，至少包含：

```text
Guest pid/tid
signal + si_code
guest PC/SP/LR/FP
module/soname and module-relative PC
Guest unwinder frames
last JNI function
last syscall
JIT block id + guest PC map
```

### 7.11 Page size 与 Bionic 结构体 ABI

GuestProcessDomain 必须记录 target ABI/API/page-size，而不是直接使用宿主
`sizeof(struct)`：

- 4 KB、16 KB 和后续 64 KB Guest page-size；
- ELF `p_align`、segment padding、`mmap` 返回对齐和 BSS 清零；
- `getpagesize`、`sysconf(_SC_PAGESIZE)`；
- relro/guard/JIT cache 和 code page 失效粒度；
- `.so` 的 LOAD alignment 至少满足目标 page-size；
- APK native library 的 alignment 诊断。

结构体 ABI 由 `guest_abi_<api>_arm64.h` 冻结，至少包括：

```text
stat/lstat/fstat
dirent
pollfd
sigaction/siginfo/ucontext/stack_t
pthread_attr/mutex/cond/rwlock/barrier
jmp_buf
iovec/msghdr
sockaddr_storage
FILE 的 opaque 表示
```

不能把 Guest pointer 强制 cast 成宿主 struct。所有 syscall/JNI 边界都经过
layout encode/decode；targetSdk/API level 影响的行为由 GuestProcessDomain
固定版本决定，不能随宿主 API 漂移。

## 8. Guest JNI 全 API

### 8.1 ABI 目标

```text
JNINativeInterface: 233 slots
  reserved0..reserved3 = null
  229 callable slots = guest thunk

JNIInvokeInterface: 8 slots
  reserved0..reserved2 = null
  DestroyJavaVM
  AttachCurrentThread
  DetachCurrentThread
  GetEnv
  AttachCurrentThreadAsDaemon
```

当前手工安装 15 个 JNIEnv 槽，必须改成表驱动。

此外还要实现 JNI native library 可 `dlsym` 到的导出入口：

```text
JNI_GetDefaultJavaVMInitArgs
JNI_CreateJavaVM
JNI_GetCreatedJavaVMs
```

`JNI_CreateJavaVM` 在已有 Guest Session 内默认返回 `JNI_EEXIST`；独立子进程
场景可创建 Guest VM 实例。`JavaVMInitArgs`、`JavaVMOption` 和 ignore flags
必须按 Android JNI 语义解析，不能暴露宿主 `JavaVM*`。

### 8.2 自动安装

以 `JNINativeInterface` 的真实 offsetof 生成 descriptor 表：

```cpp
struct GuestJniSlot {
  size_t offset;
  const char* name;
  GuestJniSignature signature;
  Handler handler;
  bool callable;
};
```

初始化时：

1. Guest 内存清零整张表；
2. 遍历 descriptor；
3. 每个 callable 槽写入唯一 Guest thunk token；
4. 校验无重复/无漏槽；
5. 与 NDK `jni.h` 做 233 槽 offsetof 对照；
6. 扫描所有槽，reserved 为 0，callable 非 0。

### 8.3 调用与 va_list

`Call<Type>Method`、`CallStatic<Type>Method`、`CallNonvirtual<Type>Method`
的 `...` 形式必须从 Guest AAPCS64 寄存器/栈读取变参。不能把 Guest `va_list`
直接交给宿主 C varargs 函数。

新增 `GuestJniVaList`：

- 解析 JNI signature；
- 按类型从 GPR/FPR/stack 取值；
- 处理 `jlong`、`jdouble` 对齐；
- 转为项目内部 `std::vector<jvalue>`；
- 对 `A/V` 形式保持相同语义。

### 8.4 JNI 功能分组

| 组 | API |
| --- | --- |
| Version/Class | GetVersion、DefineClass、FindClass、GetSuperclass、IsAssignableFrom |
| Reflection | From/ToReflectedMethod、From/ToReflectedField |
| Exception | Throw、ThrowNew、Occurred、Describe、Clear、FatalError、ExceptionCheck |
| Local/Global | Push/PopLocalFrame、New/DeleteGlobalRef、DeleteLocalRef、IsSameObject、NewLocalRef、EnsureLocalCapacity、New/DeleteWeakGlobalRef |
| Object/Method | AllocObject、NewObject、GetObjectClass、IsInstanceOf、GetMethodID、Call/Nonvirtual/V/A 全族 |
| Field | Get/Set 实例/静态字段全族 |
| String | UTF-16/UTF/Region/Critical 全族 |
| Array | 全 primitive array 的 New/Length/Elements/Region/Critical |
| Native | RegisterNatives、UnregisterNatives |
| Monitor | MonitorEnter、MonitorExit |
| JavaVM | GetJavaVM、GetEnv、Attach/Detach/Daemon、DestroyJavaVM |
| Buffer/Ref | NewDirectByteBuffer、GetDirectBufferAddress/Capacity、GetObjectRefType |

### 8.5 引用与异常

- 每个 GuestThread 拥有独立 local frame 栈。
- Global/weak ref 由 JavaVM 持有，Session 销毁统一撤销。
- JNI 返回的 local ref 必须在调用帧结束后失效。
- 待决异常跨 JNI 边界保留，不能在 helper 返回时清理。
- CheckJNI 诊断模式记录非法引用、跨线程 local ref、重复删除和 descriptor 错误。

### 8.6 宿主 JNI 内核复用边界

可以复用当前仓库中自研的 JNI 语义实现和 Guest ClassLinker，但不能把
`JNIEnvExt*`、`jmethodID` 指针或宿主 C++ 函数地址直接暴露给 Guest。
Guest JNIEnv 表只包含不可伪造的 Guest thunk token。

所有 Guest 指针参数都必须经 GuestAddressSpace 拷贝/校验后再交给内部实现：
`JNINativeMethod[]`、`jvalue[]`、`va_list`、`JNIEnv*`、数组数据、direct
buffer 和 `JNIInvokeInterface` option struct 都不得直接 `reinterpret_cast`
成宿主可解引用指针。

### 8.7 GC、safepoint 与线程状态

完整 JNI 必须和当前 GC 共同工作，不能只在单线程测试中通过。

```text
GuestThreadState
  kRunnable
  kBlocked
  kInNative
  kInCritical
  kWaitingForMonitor
  kTerminated
```

要求：

- interpreter 在分配、JNI external call、back-edge 和可能阻塞点进入 safepoint；
- JIT 在 block entry、allocation、external call、back-edge 放置 safepoint；
- `GetPrimitiveArrayCritical/GetStringCritical` 增加 pin 计数；
- `RegisterNativeAllocation/RegisterNativeFree` 进入 Guest Heap 记账；
- local/global/weak JNI ref 是精确 GC root；
- direct buffer 记录 Guest backing/external memory 生命周期；
- 进入 `kInNative` 的线程状态、栈顶和 JNIEnv 可被 stop-the-world 扫描；
- blocked/futex 线程不阻止 GC 完成；
- thread detach/exit 必须先撤销 local ref、monitor、critical pin 和 native allocation。

新增测试：

- native 持 GlobalRef 期间触发 GC，对象不回收；
- Critical pin 期间 GC 不改 backing；
- native allocation 超阈值触发 GC；
- N 个 GuestThread 同时分配/等待并做 stop-the-world；
- JIT safepoint 上触发 GC 后恢复 Guest PC/寄存器一致。

### 8.8 ClassLoader、DefineClass 与 native 注册

- `FindClass` 顺序保持：JNI_OnLoad/nativeLoad override -> 当前 native 方法
  declaring loader -> system loader -> boot loader。
- `DefineClass` 接受 Guest DEX byte buffer，按调用中的 loader 定义类；拒绝
  跨 loader 伪造类身份。
- `RegisterNatives` 先从 Guest 内存完整复制 `JNINativeMethod[]`，再校验
  name/signature/fnPtr；Guest PC 绑定必须落在已加载 module 的可执行范围。
- `UnregisterNatives` 清除 Guest PC 绑定，但已运行 frame 继续完成。
- `NewObject/GetMethodID/GetFieldID` 的继承链和接口默认方法查找必须与 DEX
  VM 的 ClassLinker 共用同一解析结果。

## 9. Guest Signal

### 9.1 状态

```text
GuestSignalState
  handler_table[NSIG]
  blocked_mask
  pending_mask
  alternate_stack
  current_signal_frame
  siginfo_queue
```

每个 GuestThread 独立保管 mask/pending/altstack；process-wide signal 投递到
选定的 GuestThread，线程定向信号只进入目标 TID。

### 9.2 API

实现：

- `sigaction/signal/sigprocmask/pthread_sigmask`；
- `raise/kill/tgkill/tkill`；
- `sigpending/sigsuspend/sigwait/sigwaitinfo/sigtimedwait`；
- `sigaltstack`；
- `alarm/setitimer/getitimer`；
- `sigemptyset/sigfillset/sigaddset/sigdelset/sigismember`；
- `__restore_rt/sigreturn`。

### 9.3 投递

异步信号只在指令边界或 JIT safepoint 投递。投递时：

1. 保存 A64ThreadContext；
2. 构造 Guest `siginfo` 和 `ucontext`；
3. 遵守 SA_SIGINFO/SA_ONSTACK/SA_NODEFER/SA_RESTART；
4. 把 PC 设置为 Guest handler；
5. handler 返回 trampoline -> Guest sigreturn；
6. 恢复 mask、浮点状态和原 PC。

同步故障映射：

| 故障 | Guest signal |
| --- | --- |
| 非 Guest/权限错误访存 | SIGSEGV + SEGV_MAPERR/ACCERR |
| 未识别或非法指令 | SIGILL |
| 启用 FPCR.IOC 的非法浮点操作 | SIGFPE + FPE_FLTINV |
| 未对齐 exclusive/atomic 访问 | SIGBUS + BUS_ADRALN |
| 断点指令 | SIGTRAP |
| abort | SIGABRT |

### 9.4 Host fault router

JIT 快速路径若直接访问 Guest backing memory，必须安装受控宿主 handler：

- 只处理当前线程确实在 Guest/JIT 代码中的故障；
- 读取 GuestThread PC、fault address 和访问类型；
- 转为 Guest signal；
- VM 自身 bug 仍按 VM crash 上报，不能伪装成 Guest SIGSEGV。

纯解释器路径应优先使用显式页表检查，减少宿主 signal。

### 9.5 宿主 signal 冲突约束

Android 宿主 app 可能已有其他 signal handler。实现必须：

- 使用 `sigaction` 保存旧 handler，只在 VM 活动线程/地址范围接管；
- handler 内只做 async-signal-safe 操作，不分配、不 log、不持普通 mutex；
- 通过 `thread_local GuestThread*` 或等价快速映射定位 Guest 上下文；
- 非 Guest PC 故障链回旧 handler 或显式 VM crash；
- 不把宿主 JIT 自身 SIGSEGV/SIGILL 误判为 Guest signal；
- 对实时信号保持排队，对普通 POSIX signal 保持标准合并语义；
- Guest signal handler 运行期间嵌套故障按 Guest mask 和 SA_NODEFER 处理。

## 10. 自修改代码

### 10.1 Code region

GuestAddressSpace 为映射维护 tag：

```text
kData
kStack
kGuestCode
kJitMetadata
kGuard
```

`kJitMetadata` 不暴露给 Guest。Guest 可写代码页，但永远不获得宿主 PROT_EXEC。

### 10.2 写入失效

```text
Guest Store / memcpy / mprotect / mmap
  -> GuestAddressSpace::Write/Protect
  -> find overlapping GuestCode pages
  -> bump page generation
  -> TranslationCache::InvalidateRange
  -> current translated block checks code_epoch before branch
  -> next fetch uses new bytes
```

要求：

- 写跨页时逐页失效；
- 写入当前正在执行的 translation block 也要失效；
- Bionic 的 `memcpy/memmove/memset`、`read/recv/ioctl` 写 Guest buffer、
  JNI `Set*ArrayRegion` 和 direct buffer 写入都必须经过同一 guarded write；
- `mprotect` 改变可写/可执行语义时更新 Guest page metadata；
- `__clear_cache` 至少完成 translation invalidation，并记录 Guest cache maintenance；
- 不因失效清理整张 cache，只清理受影响 block。
- 页 generation 由 Session 的 code epoch 统一管理；两个 Session 不能共享静态
  module/page generation。
- 其他 GuestThread 命中旧 block 时在 entry safepoint 检测 epoch 并退出。

## 11. JIT

### 11.1 分层

```text
Tier 0: interpreter
Tier 1: basic-block JIT
Tier 2: hot-loop superblock JIT
```

第一阶段只做 Tier 1。Tier 2 在同一正确性门槛通过后再引入。

### 11.2 IR

```text
A64 instruction
  -> decoded IR
  -> CFG block
  -> host code emitter
  -> TranslationCache entry
```

IR 必须保留：

- Guest PC 与每条指令映射；
- NZCV；
- SP/TPIDR_EL0；
- memory access size/alignment/permission；
- branch target；
- external thunk/safepoint；
- exception/signal 精确恢复点。

### 11.3 执行安全

- Guest 页不执行；JIT cache 使用 W^X。
- 写入完成并 `clear_icache` 后才切到 RX。
- 每个 block 有 code epoch；SMC 失效后拒绝进入旧 block。
- block 内遇到未支持指令、异常或信号时退出到 dispatcher。
- JIT 失败不影响解释器继续执行。
- 不允许把 Guest code bytes 按原样 memcpy 到 JIT cache。
- JIT block 保存 guest start/end、host code range、source map、stack map 和
  safepoint 列表。
- 退出/异常时把 host PC 精确映射回 Guest PC；未知映射产生 VM 内部错误。
- 代码 cache 发布使用平台 cache flush；Android 上使用本 runtime 的 cache
  maintenance helper，不依赖 Guest `__clear_cache`。
- 若宿主启用 BTI/PAC 保护，JIT cache 必须满足宿主 landing/tag 约束，不改变
  Guest 可见 PAC 语义。
- GC stack map 只记录 Guest frame 和 pinned native spill；宿主寄存器中的
  Guest object 必须按 safepoint 描述可扫描。

### 11.4 性能目标

正确性优先，之后测量：

- 循环 fixture 的解释器/JIT 结果一致；
- 热循环 JIT 吞吐不低于解释器 3 倍；
- JIT 命中后单次分支 dispatch 开销显著下降；
- SMC 后首条新指令结果正确，无旧 translation 重用。

性能目标不改变语义门槛；未达性能只保留解释器，不是测试失败。

### 11.5 Differential 测试

- 同一 A64 block 在解释器和 JIT 下比较 x0..x30、SP、PC、NZCV、SIMD 和内存写入。
- 随机生成合法 A64 指令序列，检查 flag/overflow/shift/edge case。
- 用 target probes 对 atomic、SIMD、branch、load/store 和 cache maintenance
  做 golden 对照。
- JIT 每 N 个 block 强制 flush 一次，验证 cache rebuild 不改变结果。

## 12. 独立测试 APK 的 native 覆盖

### 12.1 Java 测试入口

```text
target-app/src/main/java/com/coke/vm/HardenedNativeFixture.java
target-app/src/main/java/com/coke/target/...
```

`HardenedNativeFixture` 最终编译进独立测试 APK 的 dex，通过公开的类、方法、
JNI 签名和哨兵结果调用。不要给 APK 增加特殊注册表，也不要按测试类名特判
宿主业务行为。

### 12.2 native 源码

```text
target-app/src/main/cpp/
  hardened_payload.cpp
  hardened_fixture.cpp
  hardened_advanced.cpp
  hardened_android_packed.cpp
  hardened_ifunc_provider.cpp
  hardened_tls.cpp
  hardened_signal.cpp
  hardened_smc.cpp
```

CMake 必须生成 arm64-v8a 与 x86_64 probe `.so` 并打入 APK。arm64 产物进入
Guest Native VM；x86_64 产物在 x86_64 Android 构建中进入同 ABI backend。

每个 probe 返回 64-bit 结果位图：

```text
bit n = 子项 n 通过
0xffffffffffffffff = 当前组全部通过
```

Java wrapper 只有在 mask 等于 expected mask 时返回正式哨兵：

| 测试组 | fixture | 哨兵 |
| --- | --- | ---: |
| Bionic | `nativeSyscallProbe` / `nativeLibcProbe` | 589 / 599 |
| pthread/TLS | `nativePthreadProbe` / `nativeTlsProbe` | 588 / 592 |
| signal | `nativeSignalProbe` | 595 |
| JNI | `nativeJniBehaviorProbe` / `nativeFormatProbe` | 594 / 596 |
| SMC | `nativeSmcProbe` | 593 |

### 12.3 Bionic

覆盖：

- mmap/mprotect/munmap；
- file/stat/directory/pipe；
- `/proc/self/status`、maps、fd；
- getpid/gettid/uid/euid；
- malloc/free/realloc/posix_memalign；
- stdio；
- dlopen/dlsym/dladdr/dl_iterate_phdr；
- socket/loopback/HTTP；
- libc++ allocation/thread/exception 基础面。
- public NDK library shims：liblog/libandroid/libjnigraphics/libz/libEGL/
  libGLES/libvulkan/libmediandk/libaaudio 的符号是否存在正确分类；
- public.libraries.txt 的设备解析：64/nopreload/namespace、缺失库和 API level
  门槛；测试不得依赖 `/system/lib64` 一定有文件；
- Guest page size 4 KB/16 KB、`getpagesize/sysconf`、ELF `p_align` 和 mmap 对齐；
- Guest `stat/dirent/sigaction/ucontext/pthread_*` struct layout；
- ELF eager/lazy binding、IFUNC 和 symbol interposition；
- 私有平台库被 `DT_NEEDED` 引用时必须进入显式 compatibility 报告，不能悄然
  落到宿主 namespace。

### 12.4 pthread/TLS

覆盖：

- 多线程 create/join/detach；
- mutex/cond/rwlock/barrier/once；
- futex wait/wake timeout；
- `pthread_self` 与 Java Thread；
- `errno` 线程隔离；
- `pthread_key` destructor；
- dynamic TLS；
- `__cxa_thread_atexit`；
- JNI Attach/Detach。

### 12.5 signal

覆盖：

- raise + handler + return；
- sigaction SA_SIGINFO；
- mask、pending、suspend、sigwait；
- alternate stack；
- timer signal；
- thread-directed signal；
- 已覆盖解释器 fault：SIGSEGV/SIGILL/SIGTRAP/SIGBUS/SIGFPE；JIT fault 路由仍待补齐；
- ucontext 中的 PC/SP/寄存器。

### 12.6 JNI 矩阵

静态检查：

- JNINativeInterface 233 槽；
- JNIInvokeInterface 8 槽；
- reserved 为空；
- callable 槽全部非空；
- 与 NDK offsetof 完全一致。

运行检查：

- class/reflection/exception/ref；
- object/method/field/static/nonvirtual 全族；
- UTF/UTF-16/region/critical；
- 所有 primitive/object array；
- direct buffer/monitor；
- Attach/Detach/GetEnv；
- weak/global/local ref 生命周期。

`FatalError` 和 `DestroyJavaVM` 必须在独立的 GuestProcessDomain 子进程/会话中
测试，避免破坏主会话；测试记录子进程预期退出码，不把宿主 app 进程杀掉。

### 12.7 JIT/SMC

当前解释器 SMC 已覆盖：

- Guest 改写代码后立即执行新指令；
- 跨页 SMC；
- 当前 block 自修改；
- mprotect 后再写；
- `__clear_cache`；
- 代码页仍保持不可执行。

JIT 尚未实现，后续仍需覆盖解释器/JIT 哈希一致、translation cache、cache flush、
exclusive monitor 失效、跨 GuestThread 内存可见性和 JIT 关闭时的结果一致。

### 12.8 编排入口

主机能力与 ABI 检查：

```text
tools/nativevm_tests.sh
tools/native_abi_audit.sh
```

设备端完整链路：

```text
tools/mcp_http_tests.ps1 -Apk target-app/build/outputs/apk/debug/target-app-debug.apk
IMPORTED_APK_DEVICE=emulator-5554 tools/imported_apk_tests.sh
```

测试 APK 由 MCP `/upload`、`install_apk` 和 `launch_apk` 安装启动，必须进入
普通应用生命周期。超时日志至少包含最后 phase、JNI/syscall、Guest native
thread 和 UI bridge revision。

测试隔离：

- `FatalError`、signal crash、`DestroyJavaVM` 使用子 GuestProcessDomain；
- 主会话进程必须始终存活并继续输出报告；
- pthread/TLS 与 signal 多线程用例使用固定 seed 和 barrier，避免偶发调度
  导致伪失败；
- JIT 测试分别运行 off/on/invalidate-each-block；
- ASAN 仅用于 interpreter/fault-router 子轨；JIT cache 使用独立发布测试，
  避免 ASAN 对 W^X 可执行页产生无关误报。

新增日志 tag：

```text
DexVmNativeThread
DexVmNativeTls
DexVmNativeSignal
DexVmNativeJni
DexVmNativeJit
DexVmNativeSmc
```

## 13. 实施顺序

### P0：基线与 ABI 清单（已完成，2026-12-01）

交付：

- 新 JNI slot manifest；
- Bionic symbol census（`system_libs.json` + public headers + targetSdk/API 37
  目标 + 当前 API 36 device 的 system/system_ext/vendor/product
  `public.libraries.txt`）；
- A64 instruction/system-register census；
- target APK undefined-symbol 报告；
- GuestThread/ProcessDomain 所有权设计冻结。
- `ElfImage` generation 和 GuestAddressSpace metadata 迁入 Session 所有权。
- machine-readable ABI manifests 生成器。

门槛：

- 当前 MCP 导入、首帧、UI/动画和 hardened native fixture 不回归；
- 所有缺失符号有明确 owner/task。
- `libamidi`、`libicu`、`libnativehelper`、`libstdc++` 等非默认库有明确的
  public/private/legacy 分类，不能默默暴露给 Guest。

2026-12-01 P0 实测结果：

```text
NDK                                     28.2.13676358
NDK stub API                            35
device                                  emulator-5554 API 36 arm64-v8a
JNIEnv slots                            233 (4 reserved + 229 callable)
JavaVM slots                            8 (3 reserved + 5 callable)
target arm64 modules                    8
target unique undefined symbols        115
target unresolved symbols               0
target LOAD alignment                   0x4000
target instructions                     34,853
target unique A64 mnemonics             115
Guest ABI layout probe                  available (API 35, 4 KB page)
session module generation               first=1, second=2, new session=1
```

### P1：GuestThread 与 TLS（核心已通过，完整 pthread 进行中）

交付：

- A64ThreadContext；
- GuestThreadManager；
- TLS/TPIDR_EL0/errno；
- pthread 基础 API；
- JNI attach/detach。
- carrier release/pin 与阻塞操作路由。

门槛：

- pthread/TLS host/device 测试先通过；
- 多线程 JNI local frame 隔离。
- 阻塞线程不耗尽 carrier。

2026-12-01/02 P1 核心结果：

```text
A64ThreadContext                   implemented
per-thread Guest TLS                implemented
per-thread errno                    implemented
per-thread pthread specifics        implemented
guest carrier (host execution)      implemented
pthread create/join/detach          implemented
pthread self/equal/exit             implemented
main/worker/carrier TLS isolation   PASS
Guest A64 pthread_create/join path  PASS
mutex/cond/rwlock/barrier/once      implemented
concurrent mutex serialization      PASS
thread-safe address-space ranges    PASS
guest futex wait/wake               PASS
futex requeue/wake-op               PASS
thread exit callback                 PASS
cleanup push/pop LIFO                PASS
pthread_exit cleanup                 PASS
mutex attribute round-trip           PASS
cond/rwlock/barrier attributes      PASS
thread attrs/tid/name/sched/affinity PASS
spinlock lifecycle                   PASS
robust owner-death recovery          PASS
internal deferred/async cancellation PASS
32 blocked + 8 runnable carriers     PASS
target native pthread probe          PASS (588)
PT_TLS + per-thread TLS              PASS (592)
dynamic TLSDESC TLS                  PASS
A64 CCMP/CCMN                        implemented
A64 HINT/YIELD/WFE/WFI/SEV            implemented
```

重要边界：Android NDK/Bionic public headers 不提供 `pthread_cancel`、
`pthread_testcancel`、`pthread_setcancelstate`、`pthread_setcanceltype`，
因此这些取消入口不会作为 Guest Bionic 符号暴露。VM 内部已保留取消状态机，
用于 carrier 回收和未来非 Android Guest 运行时；当前 Guest 可见的线程清理
入口是 Bionic 确实提供的 `pthread_cleanup_push/pop` 与 `pthread_exit`。

robust mutex 同样不是当前 Android public pthread 表面的一部分。VM 内部实现
`EOWNERDEAD`、`MutexConsistent` 和 `ENOTRECOVERABLE` 状态机，为后续 Guest
ABI/系统库扩展预留；目标 APK 不能声称可以通过 public Android API 调用它。
`PTHREAD_PRIO_INHERIT` 属性已可保存和读取，但当前 dynamic carrier lease 调度器
尚未实施真实优先级继承；这是调度性能/实时性深化项。

### P2：Syscall、Bionic、Guest dl*（常用面已接入）

2026-12-02 P2 当前结果：

```text
SyscallDispatcher/SVC #0             PASS
FD table openat/read/write/pipe      PASS
fstat AArch64 layout                 PASS
mmap/mprotect/munmap                 PASS
4/16/64 KB Guest page policy         PASS
Guest dlopen/dlsym/dlerror           PASS
target native syscall probe          PASS (589)
A64 CCMP/CNT/UADDLV/FMOV             PASS
JNIEnv/JavaVM all-slot thunks        PASS (229+5)
Guest dl_iterate_phdr                PASS
ELF symbol versions                  PASS
external IFUNC resolver              PASS
packed RELR                          PASS
target RELR/IFUNC probe              PASS (590)
legacy Android packed RELA           PASS
target Android packed probe          PASS (591)
shared file mmap/msync               PASS
owned module dlclose/unmap           PASS
PT_TLS/DTPMOD/DTPREL/TPREL/TLSDESC   PASS
module fini_array/__cxa_atexit       PASS
target SMC probe                     PASS (593)
target signal probe                  PASS (595)
```

当前 syscall 表覆盖 `openat/read/write/close/lseek/pread/pwrite/fstat/
newfstatat/mmap/mprotect/munmap/pipe2/dup/dup3/fcntl/clock_gettime/getrandom/
memfd_create/ftruncate/getpid/gettid/futex/exit` 等常用路径。文件映射当前为
private 和 shared 文件映射均已支持；PT_TLS 和动态 TLS 已闭环；完整 Guest VFS
权限模型属于后续收口项。

交付：

- SyscallDispatcher；
- FD/VFS/Futex/mmap；
- Bionic symbol manifest；
- 当前 target 八个 `.so` 的 115 个 undefined symbols T0 closure；
- Guest module dependency graph 和 dlopen/dlsym/dladdr。
- 4 KB/16 KB page policy 和 Guest API struct layout。

门槛：

- Bionic host/device 测试通过；
- libc 与 `/proc` 身份一致。
- target `.so` 的每个 undefined symbol 要么命中 T0 implementation，要么明确
  归入 bridge/unsupported，不允许静默 0。

### P3：JNI 全表（ABI 基础设施与常用行为已接入）

2026-12-03 已落地 ABI 基础设施：

```text
JNIEnv callable slots                 229/229 Guest thunks
JavaVM callable slots                   5/5 Guest thunks
reserved slots                          zero
GetVersion Guest A64 call               PASS
JavaVM GetEnv Guest A64 call            PASS
Guest CallStaticIntMethodA              PASS
Guest string/array elements             PASS
target nativeJniBehaviorProbe           PASS (594)
target nativeFormatProbe                PASS (596)
target nativeMathProbe                  PASS (597)
target nativeSystemProbe                PASS (598)
target nativeLibcProbe                  PASS (599)
target nativeSocketProbe                PASS (600)
target nativeEnvProbe                   PASS (601)
target nativeDirectBufferProbe          PASS (603)
Guest opendir/readdir/closedir          PASS
Guest JNI_OnUnload before unmap          PASS
```

行为分发已覆盖 Field/Call/Nonvirtual/Static A/V/varargs、字符串、基础数组与
elements/region/critical、引用/异常、Monitor 和 DirectBuffer。target
`NATIVE ABI COMPLETE · probe=581` 已验证 Guest `.so -> A64 -> JNIEnv ->
DirectByteBuffer -> Java put/get` 全链。完整浮点 varargs ABI、monitor 并发压力和
所有边界诊断仍在继续；未实现的具体槽会明确返回 `unsupported JNI function slot`，
不会落成空指针或宿主函数地址。

交付：

- 233 + 8 槽自动安装；
- Guest va_list；
- 全 Call/Field/Array/String/Ref/Monitor/Buffer；
- CheckJNI 诊断。
- JNI root、critical pin 和 native allocation 的 GC 接线。

门槛：

- ABI offset 扫描零差异；
- JNI 全部 callable 槽覆盖；
- 不可在调用槽中看到宿主函数指针。
- stop-the-world + JNI critical/native allocation 压测通过。

### P4：Signal（基础路径已接入）

2026-12-03 已落地基础信号面：

```text
per-thread blocked/pending mask         implemented
process signal action table             implemented
sigaction/signal/sigprocmask            implemented
raise/kill/tgkill/pthread_kill          implemented
Guest siginfo + ucontext frame          implemented
SA_SIGINFO / SA_ONSTACK / SA_NODEFER    implemented
thread-directed instruction delivery    implemented
sigwait/sigtimedwait                    implemented
SIGILL/fetch SIGSEGV ucontext recovery  implemented
data SIGSEGV si_addr/SEGV_MAPERR/ACCERR implemented
A64 BRK -> SIGTRAP/TRAP_BRKPT           implemented
unaligned exclusive -> SIGBUS/BUS_ADRALN implemented
FPCR trapped invalid conversion -> SIGFPE/FPE_FLTINV implemented
alarm/setitimer/getitimer + SIGALRM      implemented
target nativeSignalProbe                PASS (595)
```

宿主 handler 链仍待继续。

交付：

- GuestSignalDispatcher；
- signal trampoline/sigreturn；
- host fault router；
- timer/thread-directed signal。
- Guest unwind/backtrace/tombstone 基础接线。

门槛：

- signal 测试通过；
- Guest signal 不触发宿主进程退出；
- VM 自身崩溃仍能区分。

### P5：SMC（解释器路径已接入）

2026-12-03 解释器 SMC 已落地：

```text
GuestAddressSpace per-range code epoch   implemented
write/mprotect/unmap invalidation        implemented
__clear_cache external                  implemented
target nativeSmcProbe                    PASS (593)
```

JIT translation cache 尚未实现，因此当前门槛完成的是“解释器 SMC 子项”；
后续 JIT block 必须读取同一 code epoch 并在 entry safepoint 拒绝旧翻译。

交付：

- code-page metadata；
- generation/epoch；
- TranslationCache invalidation；
- mprotect/clear-cache 语义。

门槛：

- 解释器 SMC 子项先通过；
- 代码页仍无宿主执行权限。

### P6：AArch64 JIT（尚未实现）

交付：

- IR；
- basic-block emitter；
- W^X cache；
- tiering 和 deopt；
- JIT 诊断/关闭开关。
- GC/signal safepoint 与精确 Guest PC 恢复。
- x18/TPIDR_EL0/FPCR host ABI 隔离。
- exclusive monitor/atomic memory model。

门槛：

- 解释器/JIT differential fixture；
- SMC 测试通过；
- ASAN/hygiene 无回归。

### P7：独立 APK 与大型第三方应用矩阵

交付：

- Bionic、pthread/TLS、signal、JNI、SMC 的独立 APK 测试组；
- 现有 hardened native fixtures 扩展；
- T1 common NDK ABI 清单和 T2 full export 差异报告；
- 冷启动、重复运行、并发和卸载回归；
- 未修改商业 APK 的 native census。

门槛：

- 独立测试 APK 的 MCP 导入、首帧、UI/动画与全部 native 测试组通过；
- 设备日志证明每个 native 结果来自 Guest Native VM；
- 不出现宿主 Guest-SO loader fallback。

## 14. 测试矩阵

### 14.1 Host

```text
tools/nativevm_tests.sh
  A64 decode/execute property tests
  ELF/relocation/TLS
  syscall table
  JNI slot manifest
  pthread/TLS
  signal
  SMC
  interpreter/JIT differential
```

### 14.2 Device

```text
tools/mcp_http_tests.ps1 -Apk target-app/build/outputs/apk/debug/target-app-debug.apk
IMPORTED_APK_DEVICE=<serial> tools/imported_apk_tests.sh
```

### 14.3 组合矩阵

| 维度 | 值 |
| --- | --- |
| ABI | arm64-v8a |
| JIT | off / tier1 / invalidate each block |
| Threading | single / multi GuestThread |
| Signal | none / async / synchronous fault |
| JNI | target subset / full matrix |
| Bionic | core / file / net / libc++ / public NDK shims |
| Memory | interpreter / JIT fault router |
| GC | idle / allocation stress / stop-the-world |
| Host signals | no handler / preinstalled handler / chained handler |
| Process | single / fork+exec / posix_spawn |
| Unwind | C++ throw / longjmp / backtrace / fatal tombstone |
| JIT host ABI | x18 preserved / virtual TPIDR_EL0 / FPCR isolated |
| Page size | 4 KB / 16 KB / target ELF alignment |
| Guest ABI layout | target API / targetSdk struct and time_t |

### 14.4 质量门槛

- `jit=off` 与 `jit=on` 的语义结果一致。
- ASAN/hygiene 无新增失败。
- `runtime_coverage_tests.sh` 不回归。
- JNI ABI 槽和 NDK 完全一致。
- 设备连续冷启动 10 次无状态串扰。
- fork/exec 子域和主域模块 generation/JNI ref/FD 不串扰。
- C++ exception、longjmp 和 Guest tombstone 帧可归因到 module-relative PC。
- native 测试组各有独立 sentinel 和失败码。
- generated manifest 与 NDK、target device、public.libraries 和 APK 实际内容一致。

## 15. 交付物

代码：

- GuestThread/TLS/ProcessDomain；
- SyscallDispatcher/VFS/FD/Futex；
- Bionic symbol manifest 和 runtime；
- 233 + 8 JNI 表；
- Guest signal dispatcher/trampoline；
- SMC generation/cache；
- AArch64 JIT（尚未实现）；
- 独立 APK 的 Bionic、pthread/TLS、signal、JNI、SMC 与 JIT 测试组。

文档：

- Bionic ABI 支持矩阵；
- JNI 233/8 槽覆盖表；
- signal ABI 和 fault routing 说明；
- JIT IR/缓存/SMC 说明；
- native 测试组失败码表；
- generated native platform/JNI/Bionic/A64/ABI-layout manifests；
- 未支持 ABI/符号清单。

## 16. 风险与边界

主要风险：

- Guest TLS/Bionic layout 错误会造成难归因的 native 崩溃；
- 宿主 varargs ABI 与 Guest AAPCS64 不能直接互换；
- signal 与 JIT safepoint 结合容易出现不可恢复 PC；
- 自修改代码若只失效解释器缓存会产生 JIT 旧指令；
- Bionic private symbol 的依赖无法仅靠 NDK stub 预测；
- 多线程与 JVM GC/JNI local ref 生命周期容易交叉污染。

边界：

- 不承诺任意大型商业 APK 的全部私有实现自动兼容；
- 不借用宿主 ART/宿主 linker 执行 Guest `.so`；
- 不伪造 TEE、硬件证明或真实系统服务权限；
- 不用包名、类名或 fixture 名称做业务特判。

## 17. 机器可读清单与持续 ABI 审计

不能靠手写文档维护 JNI/ELF/Bionic 全覆盖。固定产物：

```text
build/native-manifests/native_platform_manifest.json
  device API, ABI, page size, public.libraries entries

build/native-manifests/bionic_symbols.generated.tsv
  library, symbol, version, min_api, classification

build/native-manifests/jni_slots.generated.inc
  JNIEnv/JavaVM offset, name, signature, callable/reserved

build/native-manifests/guest_abi_layout_arm64.json
  struct sizes/offsets by guest API level

build/native-manifests/a64_instruction_census.json
  fixture/device opcode and system instruction requirements

build/native-manifests/target_native_requirements.json
  target APK unresolved/versioned symbols, ABI and page alignment
```

生成/校验入口：

```text
tools/generate_native_manifests.sh
tools/native_abi_audit.sh
```

CI 必须：

1. 从 NDK `meta/system_libs.json` 生成 linkable system library 集；
2. 从 target device public.libraries 生成 public namespace 集；
3. 从 target APK 所有 arm64 ELF 生成 undefined/versioned symbol 集；
4. 从 `jni.h` 生成 233/8 slot manifest；
5. 检查 generated 文件与源码/设备基线一致；
6. 对 target probe 执行 `llvm-readelf -d`、`llvm-nm -D` 和 alignment 检查；
7. 如果 target 新增未分类符号，CI 失败而不是静默 ENOSYS。

测试增加：

- ELF/relocation/version parser fuzz；
- A64 decoder fuzz + property tests；
- JNI pointer/layout/ref fuzz；
- syscall 参数越界、错误 errno、EINTR 测试；
- SMC 随机写入/code epoch 测试；
- 32 GuestThread + futex/IO + GC stress 30 分钟；
- target APK 连续冷启动 10 次和会话反复加载/卸载。

ASAN 轨覆盖 interpreter、VFS、JNI、GC，不做 JIT 可执行页的误报判断；JIT
另用 guard-page、W^X、cache flush 和 differential 测试。

## 18. 完成定义

本阶段可标记完成的最低条件：

1. arm64 target APK 的 Bionic、pthread/TLS、signal、JNI、SMC、JIT 探针全部通过。
2. 独立 APK 的 Bionic、pthread/TLS、signal、JNI、SMC 与 JIT 测试组全部通过，
   且结果来自 Guest Native VM。
3. JNI 233 + 8 槽静态覆盖和 NDK offsetof 校验通过。
4. JIT 开启/关闭结果一致，SMC 后无旧 translation 重用。
5. Guest 代码页始终不可执行，宿主动态链接器不装载 Guest `.so`。
6. 连续冷启动与并发运行无 Guest VA、JNI ref、FD、pthread 或 signal 泄漏。
7. ASAN、hygiene、runtime coverage、debug/release/lint 全部通过。

当前 hardened fixture、常用 Bionic、pthread/TLS、signal、扩展 A64 FP/SIMD 和
解释器 SMC 已通过；JIT、完整 VFS/权限模型、完整 FP 环境、完整 JNI 边界和
商业 APK 矩阵仍是未完成项。
