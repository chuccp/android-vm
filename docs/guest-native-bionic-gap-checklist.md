# Guest Native / Bionic 缺口清单

> 审计日期：2026-12-07
> 审计基线：`35df320 feat(runtime): project guest proc identity and drawer visibility`
> 状态入口：[current-status.md](current-status.md)
> 完整平台实施计划：[nativevm-full-runtime-implementation.md](nativevm-full-runtime-implementation.md)
> 相关行为规格：[JNI 核心](runtime/05-jni-core.md)、
> [JNI 回调](runtime/06-jni-callbacks.md)、
> [Guest Native Library](runtime/07-native-libraries.md)

本文记录当前 Guest Native VM、Bionic、JNI、syscall 和 AArch64 CPU 的**实际缺口**。
“符号存在”“函数表槽位存在”或“API 名称可解析”不等于行为已经完成。
本文是 **as-built 状态矩阵**；设计、规格和实施计划文档描述目标语义。实现变更时
必须同步更新本文和 [当前实施状态](current-status.md)。

状态定义：

- ❌：未实现，调用会明确失败、返回空值或固定占位值。
- 🟡：部分实现，当前 target fixture 可运行，但还不满足完整 Android/Bionic 语义。
- ⛔：当前已知阻塞缺陷，会阻断后续观察项。

## 0. 总览

| 能力域 | 当前级别 | 结论 |
| --- | --- | --- |
| DEX / ClassLinker / Java 解释器 | 🟡 | 当前 APK 主链可运行，但不是完整 Android Runtime |
| AArch64 ELF / CPU | 🟡 | 核心整数、atomic/exclusive、结构/lane SIMD、S/D/H FP 与故障路由已补齐；完整 ISA/JIT 未完成 |
| syscall / VFS / socket | 🟡 | FD、mmap、futex、statx、getdents64、fork/wait 和 IPv4 loopback 可用；完整 VFS/namespace/网络语义未完成 |
| Bionic libc / libm | 🟡 | 常用 target 子集可用；存在固定返回值和未实现符号 |
| pthread / TLS / signal | 🟡 | 常用同步、TLS、futex 和信号路径可用；fork、完整调度和宿主 signal 链缺失 |
| JNI / JavaVM | 🟡 | 233 + 8 槽 ABI 完整；DirectBuffer 已接通；生命周期和边界行为仍不完整 |
| libc++ / Android NDK 库 | ❌ | 没有完整 Guest C++ runtime 和平台 capability 实现 |
| Guest 身份 / `/proc` | 🟡 | nativeHookProbe 已形成 Java/JNI/libc/syscall 身份对照；宿主线程名、模块 namespace 和完整 procfs 权限仍待收口 |
| JIT / 性能 | ❌ | 只有解释器和解释器 SMC，没有 AArch64 JIT |
| 测试矩阵 | 🟡 | target fixture、JNI、UI 和导入 APK 回归通过；大型商业 APK 矩阵缺失 |

已确认可运行基线：

- target APK 通过设备内 MCP 导入、安装、启动和首帧提交。
- 自研 arm64 ELF loader、A64 解释器、`JNI_OnLoad` 和 `RegisterNatives` 主链通过。
- JNIEnv 233 槽、JavaVM 8 槽均已安装 Guest thunk。
- `NewDirectByteBuffer` 地址/容量和 Java put/get 全链通过。
- Guest `JNI_OnUnload`、`opendir/readdir/closedir` 已通过 nativevm 回归。
- 常用 pthread/TLS/futex/signal、FD/VFS、mmap、libc/libm 和解释器 SMC 子集通过。
- `nativeHookProbe` 已完成，包含 UID/GID、Guest cmdline/status、FD/maps/
  meminfo、stat/statx、popen、IPv4 loopback、fork/waitpid 子进程。

## 1. 已解除的阻塞缺陷

| 状态 | 项目 | 当前事实 |
| --- | --- | --- |
| ✅ | Guest `memmove` 参数损坏 | A64 pre/post-index load/store 漏写回基址，导致 libc++ `std::string` 损坏并最终把错误参数传给 `memmove` |
| ✅ | Guest 栈 canary 失败 | `statvfs` 桩曾固定写 256 字节；现按 AArch64 120/112 字节布局写真实文件系统字段 |
| ✅ | native 观察面截断 | Bionic `__fread_chk` 参数顺序修正后完整 `nativeHookProbe` 已通过 |
| ✅ | 知乎证书完整性校验误判 | SIMD post-index store 漏写导致 RC4 状态表损坏；修复后真实 APK 签名摘要校验通过 |
| ✅ | 加固壳 `dlsym` 能力表为空 | RTLD_DEFAULT 只查 Guest 模块导出，未回落 capability thunk；补齐后 `g_func_map` 可由壳自身初始化 |
| ✅ | `libdexjni` 指针表错位 | `SBFIZ` 错误保留目标低位，索引 0 被写成偏移 4；修复后按 8 字节索引 |
| ✅ | `libtquic_jni` 栈指针被写为 1 | `STLR` 被误判为 `STXR`，状态寄存器 31 写入 SP；现按 store-release 语义执行 |

相关入口：

- `app/src/main/cpp/nativevm/guest_native_runtime.cc`
- `app/src/main/cpp/nativevm/a64_cpu.cc`

## 2. AArch64 CPU 与代码执行

| 状态 | 缺口 | 说明 |
| --- | --- | --- |
| ❌ | AArch64 JIT | 没有 Tier 1/Tier 2 JIT、basic-block 翻译、热点回边和翻译缓存 |
| ❌ | JIT translation cache | 没有 JIT code cache、Guest PC/source map、stack map、cache flush 和 W^X 管理 |
| ❌ | JIT/SMC 联合语义 | 当前只有解释器 code epoch 失效；没有 JIT block 失效和 entry safepoint 拒绝旧翻译 |
| ❌ | JIT fault router | 没有把 JIT 访存/非法指令故障转换为 Guest signal 的完整路径 |
| ❌ | 完整 A64 指令集 | 未覆盖任意 ARMv8-A 程序；当前是 target fixture 所需子集 |
| 🟡 | 原子与 exclusive 指令 | `LDXR/STXR/LDAXR/STLXR`、`LDAR/STLR`、pair exclusive、`LDADD/LDADDAL/CAS/SWP/SWPAL` 及核心 LSE 操作已接入；单字 RMW/CAS 在同一 GuestAddressSpace 写锁内完成；完整内存序和全部 size 变体仍需差分 |
| 🟡 | FP/SIMD | S/D/H 标量/向量算术、比较、舍入、转换、常用整数 SIMD、结构/lane load-store、reduce/widen/narrow 已接入；FZ/DN/AH/FZ16、全部 NaN 差分、SVE/SME 未完成 |
| 🟡 | FPCR/FPSR | 舍入模式、IEEE 累计标志、异常使能和部分 trap 已接入；FZ/FZ16、DN/AH、IDC/IOC 全语义及所有指令异常顺序未完成 |
| 🟡 | PAC/BTI | 只有目标库所需子集和 HINT/landing 处理，不是完整指针认证语义 |
| ❌ | x86_64 自研执行 | x86_64 Android 构建仍进入宿主同 ABI native backend，没有自研 x86 ELF loader/CPU/JIT |

未识别 A64 指令当前明确失败并路由为 Guest `SIGILL`，不会回退宿主执行；但这也意味着任意大型
native 库仍可能因未覆盖指令而停止。

代码入口：

- `app/src/main/cpp/nativevm/a64_cpu.cc`
- `app/src/main/cpp/nativevm/a64_cpu.h`
- `app/src/main/cpp/nativevm/a64_thread_context.h`

## 3. ELF 与 Guest 动态链接器

当前已经具备 ET_DYN、PT_LOAD、TLS、常用 relocation、IFUNC、RELR、Android packed
REL/RELA 和基础 unload 能力。仍未完成：

| 状态 | 缺口 | 说明 |
| --- | --- | --- |
| 🟡 | `DT_NEEDED` 依赖图 | 当前测试模块主要按显式顺序加载，尚未形成完整自动依赖图加载 |
| ❌ | 完整 namespace/RPATH/RUNPATH | 没有完整 Guest library namespace、搜索顺序和 isolation 语义 |
| 🟡 | `dlopen` flags | 当前 `ResolveDlopen` 忽略 flags，未完整实现 `RTLD_LOCAL/GLOBAL/NODELETE/NOLOAD` |
| ❌ | lazy binding | 没有完整 PLT lazy binding 和 side effect 顺序 |
| ❌ | symbol interposition | 复杂全局/局部符号覆盖和多模块冲突语义未完整实现 |
| ❌ | `dlinfo/dmopen` | Guest linker 元数据接口未完整提供 |
| ✅ | `JNI_OnUnload` | Guest 模块卸载前执行 `JNI_OnUnload(JavaVM*, nullptr)` |
| 🟡 | pending-frame 延迟卸载 | `JNI_OnUnload` 已执行；挂起帧/引用等待和延迟 unmapping 仍未完整 |
| 🟡 | same-library 并发加载 | `JNI_OnLoad` 仍为单 Guest 主执行流同步执行；并发 condition wait 未实现 |
| 🟡 | relocation 全集 | 只支持已建模的 AArch64 relocation；未知类型会加载失败 |
| 🟡 | RELRO/segment protection | 基础映射存在，但完整 Guest RELRO、segment flags 和依赖顺序仍需加强 |
| ❌ | Android public library policy | 还没有完整执行 `public.libraries.txt`、APEX/Mainline、namespace 和 API level 组合策略 |
| ❌ | 私有/版本化系统库矩阵 | 未证明任意目标 APK 引用的私有或 OEM 系统库可加载 |

代码入口：

- `app/src/main/cpp/nativevm/elf_image.cc`
- `app/src/main/cpp/nativevm/guest_native_runtime.cc`

## 4. Guest Syscall

当前 syscall dispatcher 覆盖常用文件、mmap、futex、基础 socket 和退出路径。未知 syscall
统一返回 `ENOSYS`。明确缺口如下。

### 4.1 进程与执行

- 🟡 `fork`：已转发宿主内核 fork，target child probe 通过
- ❌ `vfork`
- ❌ `clone`
- ❌ `execve`
- ❌ `posix_spawn`
- 🟡 `waitpid`：target child probe 通过；`wait4/waitid` 其余形态未完成
- ❌ `setsid/setpgid`
- ❌ 子进程独立 Guest VA、FD、TLS、signal、module registry 和 JNI 状态

### 4.2 文件、目录和 VFS

- ✅ `getdents64`
- ❌ `renameat`
- ❌ `linkat`
- 🟡 `symlink`：Java `Os.symlink` 和 target 探针通过；`symlinkat` 完整变体未完成
- ❌ `chmod/fchmodat`
- ❌ `chown/fchownat`
- ❌ `utimensat`
- ❌ `fallocate`
- ❌ `sendfile`
- ❌ `copy_file_range`
- ✅ `statfs/statvfs`：按 Android arm64 ABI 写入真实文件系统数据
- ❌ 完整 VFS 权限、mount namespace 和路径解析模型

### 4.3 网络

已实现 `socket/socketpair/shutdown`、IPv4 `bind/connect/listen/accept/get{sock}name/
sendto/recvfrom/setsockopt/getsockopt` 的核心路径，仍未完成：

- ❌ `send/recv`
- 🟡 `sendto/recvfrom`：核心缓冲路径已接入；完整边界和非阻塞语义仍需加强
- ❌ `sendmsg/recvmsg`
- 🟡 `setsockopt/getsockopt`：基础转发已接入
- ❌ 完整 IPv4/IPv6/TCP/UDP/Unix socket family 语义
- ❌ DNS/`getaddrinfo` Guest 视图
- ❌ 非阻塞、超时和完整网络错误码语义

### 4.4 进程间与事件设施

- ❌ eventfd
- ❌ timerfd
- ❌ epoll
- ❌ poll/select 的完整 Guest 语义
- ❌ inotify

代码入口：

- `app/src/main/cpp/nativevm/guest_syscall.cc`
- `app/src/main/cpp/nativevm/guest_syscall.h`

## 5. Bionic libc 桩与不完整行为

以下符号即使存在于 external symbol table，也不能视为功能完成：

| 状态 | 符号 | 当前行为 |
| --- | --- | --- |
| ✅ | `opendir` | 建立 Guest 目录句柄并打开宿主路径 |
| ✅ | `readdir` | 返回 AArch64 `struct dirent` 视图 |
| ✅ | `closedir` | 关闭宿主目录并释放 Guest 句柄 |
| ✅ | `popen/pclose` | Guest 文件句柄桥接宿主子进程；target 返回 UID `10214` |
| 🟡 | `fork/waitpid` | 已接入且 target child probe 通过；`execv/vfork/clone` 仍缺失 |
| ✅ | `bind/connect/listen/accept/getsockname` | IPv4 loopback target 探针通过 |
| ✅ | `statfs/statvfs` | 按 Android arm64 ABI 返回真实文件系统字段 |
| ❌ | `sscanf` | 固定返回 `0` |
| ❌ | `swprintf` | 固定返回 `0` |
| ❌ | `wcstod/wcstof/wcstold/wcstol/wcstoll/wcstoul/wcstoull` | 固定返回 `0` |
| 🟡 | `getxattr` | 已返回 Guest SELinux 标签；完整 xattr 集合和命名空间未完成 |
| 🟡 | `getrlimit` | 只对 `RLIMIT_NOFILE` 返回固定 1024，其余返回全零 |
| ❌ | `__register_atfork` | 空操作 |
| ❌ | `openlog/closelog` | 空操作 |
| 🟡 | `realpath/stat/statvfs` | 核心路径和虚拟路径别名已接通；完整权限/mount namespace 未完成 |

其他 libc 缺口：

- 🟡 完整 environment/property view。
- 🟡 完整 FD 生命周期和 dup/close-on-exec 组合语义。
- 🟡 完整 umask、权限、目录、文件类型和 errno 行为。
- 🟡 Android private/internal 兼容符号仍需按 target census 扩展。

代码入口：

- `app/src/main/cpp/nativevm/guest_native_runtime.cc`
- `app/src/main/cpp/nativevm/guest_string.cc`

## 6. 格式化、宽字符、字符串与 libm

### 6.1 格式化

- ❌ 位置参数，如 `%1$s`。
- ❌ 完整 `long double` 跨宿主布局语义。
- ❌ 全部 Bionic `printf` conversion、flags、width/precision 组合。
- 🟡 `sscanf` 没有实际解析器。
- 🟡 仅覆盖常见整数、字符串、字符、指针、浮点、动态宽度/精度和 `%n`。

### 6.2 宽字符与字符串

- 🟡 只有少量 `wcslen`、`wmemcmp`、`wmemchr` 和宽字符转换路径。
- ❌ 完整 `wchar_t`/UTF 宽度、locale 和 Bionic 多字节函数族。
- 🟡 字符串函数是 target 所需常用子集，不是完整 public ABI。

### 6.3 libm

- 🟡 常用 `float/double` 一元、二元和 `fma` 函数。
- ❌ 完整 `long double` ABI。
- ❌ 完整 fenv/exception flags。
- ❌ 完整 complex arithmetic。
- ❌ 完整 `remquo/ilogb/__math_*` 等 Bionic 符号。
- ❌ 全部 NaN/Inf/signed-zero/FPCR rounding mode 差分语义。

代码入口：

- `app/src/main/cpp/nativevm/guest_format.cc`
- `app/src/main/cpp/nativevm/guest_string.cc`
- `app/src/main/cpp/nativevm/guest_math.cc`

## 7. pthread、TLS 与 signal

常用 GuestThread、TLS、futex、mutex/cond/rwlock/barrier/once、cleanup 和 key destructor
已经接入。仍未完成：

- ❌ 可恢复 carrier pool。
- ❌ 真实 priority inheritance。
- ❌ 完整调度策略、优先级、affinity 和线程生命周期边界。
- ❌ `__register_atfork` 的真实 prepare/parent/child 回调。
- ❌ `fork` 后的线程、TLS、FD、JNI 和 module 状态隔离。
- ❌ 完整 dynamic TLS module generation 和极端 module unload 边界。
- ✅ A64 可启用浮点异常进入 `SIGFPE/FPE_FLTINV` 并可由 Guest handler 恢复。
- ❌ 完整宿主 signal handler 链。
- 🟡 解释器 fault 已覆盖 SIGSEGV/SIGILL/SIGTRAP/SIGBUS/SIGFPE；JIT fault 路由仍未实现。
- ❌ 全部 signal/ucontext 异步竞争和错误边界。
- 🟡 C++ exception unwinding、Guest stack frame 与 signal frame 协作。
- 🟡 Android Bionic 未公开 pthread cancellation API 的完整内部实现边界。

代码入口：

- `app/src/main/cpp/nativevm/guest_thread.cc`
- `app/src/main/cpp/nativevm/guest_signal.cc`
- `app/src/main/cpp/nativevm/guest_futex.cc`

## 8. JNI 与 JavaVM

当前 `JNINativeInterface` 233 槽和 `JNIInvokeInterface` 8 槽的 ABI 函数表已安装。
“槽位完整”不等于行为完整：

- ✅ `NewDirectByteBuffer`。
- ✅ `GetDirectBufferAddress`。
- ✅ `GetDirectBufferCapacity`。
- 🟡 `DestroyJavaVM` 当前只返回成功，没有完整销毁语义。
- 🟡 Attach/Detach 的线程注销、JNIEnv 生命周期和重复调用边界。
- 🟡 复杂 local/global/weak reference frame、跨线程 LocalRef 和 GC 交互。
- 🟡 完整 object/method/field/static/nonvirtual/varargs 边界。
- 🟡 浮点 varargs、`long double`、monitor 并发和异常传播。
- 🟡 全部 229 个 callable 槽的 Android 错误语义、FatalError 和进程会话隔离测试。

代码入口：

- `app/src/main/cpp/jni/guest_native_jni_runtime.cc`
- `app/src/main/cpp/jni/jni_env.cc`
- `app/src/main/cpp/jni/handle_table.cc`

## 9. libc++ 与 Android 平台动态库

### 9.1 libc++

- ❌ 完整 Guest `libc++_shared.so` ABI。
- ❌ operator new/delete 全族。
- ❌ `__cxa_*` exception/guard、dynamic cast、typeinfo。
- ❌ thread-safe static、`std::call_once`、mutex/condition variable/thread。
- ❌ locale、iostream 和异常展开完整语义。

### 9.2 Android public NDK 库

以下库还不能视为完整可用：

- ❌ `liblog`
- ❌ `libandroid`
- ❌ `AAssetManager/AAsset`
- ❌ `libjnigraphics`
- ❌ `libz`
- ❌ `libnativewindow`
- ❌ `libsync`
- ❌ `libEGL/GLES`
- ❌ `libvulkan`
- ❌ `libmediandk`
- ❌ `libcamera2ndk`
- ❌ `libaaudio/OpenSL ES/OpenMAX AL`
- ❌ `libamidi`
- ❌ `libneuralnetworks`
- ❌ `libbinder_ndk`
- ❌ `__system_property_find/read_callback` 等完整 Guest property API

这些库需要按“Guest ABI 自研实现 / 纯计算宿主 thunk / capability bridge”分类补齐；
不能用宿主 `.so` 替换 Guest 原生库。

## 10. Guest 身份与 `/proc`

Java/JNI/libc/syscall/raw procfs 已能形成同一 UID/GID/PID/cmdline/status 视图；
仍有宿主线程名、模块 namespace 和部分 fd/procfs 视图需要收口：

- ✅ `getuid/geteuid/getgid/getegid` 在 Java/JNI/libc/syscall 四层对照通过
- ✅ `getresuid/getresgid/getgroups`
- ✅ `getpid/gettid/getppid` 和 auxv UID/GID
- ✅ JNI `Application.getPackageName` / `ActivityThread.currentPackageName`
- ✅ Guest fd 的 `/proc/self/fd/*` 映射
- 🟡 `/proc/self/maps` 已虚拟化 Guest guest mappings；宿主 module namespace 仍需继续隔离
- ✅ `/proc/self/mountinfo` 已提供 Guest 数据根投影
- ✅ `/proc/self/task/<tid>/{comm,status}` 主线程视图
- 🟡 已加载 ELF 的宿主路径
- 🟡 线程名和线程 UID

这些观察面必须由同一个 Guest process model 生成，不能只针对 Java `FileInputStream`
或单个 API 做字符串投影。

## 11. 测试与验收缺口

- ❌ A64 instruction fuzz 和解释器/JIT differential。
- ❌ 完整 JNI conformance matrix。
- ❌ VFS/mmap/pthread/signal 竞争与 ASAN 组合。
- ❌ 大型未修改第三方 APK 的 native 库矩阵。
- ❌ `DT_NEEDED` 自动依赖图测试。
- 🟡 `fork/waitpid` child probe 已通过；`exec/posix_spawn/clone` 矩阵缺失。
- 🟡 IPv4 loopback 和 socketpair 自动化通过；TCP/UDP/Unix/DNS/非阻塞矩阵缺失。
- ❌ 长时间 GC、TLS、线程、FD、Session 重建泄漏测试。
- ❌ 不同厂商加固 native 库的纯 VM 兼容证据。

## 12. 建议实施顺序

1. 补 A64 剩余 atomic 变体、完整 FP 环境、JIT fault router 和 AArch64 JIT。
2. 补 `exec/vfork/clone/posix_spawn`、完整 VFS 权限、namespace、IPv6/UDP/DNS 和
   poll/epoll/eventfd/timerfd。
3. 做 JNI CheckJNI、跨线程引用和完整边界差分。
4. 补 libc++ 异常展开、liblog/libandroid/AAsset/libz 等 public NDK 平台库。
5. 实现 AArch64 JIT、translation cache、JIT/SMC 和性能门槛。
6. 跑大型第三方 APK 与商业加固样本矩阵，按真实 API 缺口继续扩展。

## 13. 完成标准

Guest Native / Bionic 只有在以下条件同时满足后，才能称为完整平台运行时：

- 目标 API 矩阵内的 Bionic public ABI 全部有真实行为。
- syscall、JNIEnv、JavaVM、pthread/TLS、signal 和 ELF/linker 语义可差分验证。
- Guest `.so` 和 Guest 原始机器码只进入自研执行引擎。
- Java、JNI、libc、syscall 和 `/proc` 观察面身份一致。
- 解释器和 JIT 在相同输入下结果一致，SMC 后无旧翻译复用。
- 未修改的大型 APK 和独立 native/bionic 探针通过，不依赖样本专用特判。

“VM 中运行”本身不等于自动通过所有加固检测；可观察环境、系统调用、线程、ELF、
JNI、`/proc` 和平台能力仍必须逐项实现并验证。
