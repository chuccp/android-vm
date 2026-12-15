# Guest Native 运行时：实现清单与缺口

> 基线日期：2026-12-15  
> 文档性质：当前实现的盘点与后续工作清单，不是长期稳定协议；实现变化后应同步更新。  
> 相关文档：[当前框架说明](framework.md)、[平台能力框架](platform-capabilities.md)。

## 1. 执行链与职责

Guest APK 内的 `.so` 原则上不交给宿主 linker 原样加载。AArch64 Guest ELF 的
执行链为：

```text
System.loadLibrary / dlopen
  -> native_manager
  -> NativeRuntime
  -> Guest ELF image
  -> GuestAddressSpace
  -> A64Cpu
  -> JNI_OnLoad / RegisterNatives
  -> Guest JNIEnv
```

主要职责：

- `native_manager`（[native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc)）：
  承接 `System.loadLibrary`/nativeLoad，维护按 ClassLoader 分配的 Guest 库
  注册表、库路径和命名空间搜索、`JNI_OnLoad`/`JNI_OnUnload`，并驱动
  `NativeRuntime` 的加载和卸载。
- `NativeRuntime`（[native_runtime.h](../app/src/main/cpp/nativevm/native_runtime.h)）：
  管理 Guest ELF 模块、导出符号、依赖图、TLS、pthread 身份、虚拟进程身份、
  guest `dlopen/dlsym/dlclose/dl_iterate`、外部符号 thunk 和 JNI shell。
- `GuestAddressSpace` / `A64Cpu`：Guest 代码、数据、栈、TLS 和堆内存的地址
  空间，以及 AArch64 解释执行、块缓存和宿主 JIT。
- `guest_jni`（[jni_env.h](../app/src/main/cpp/guest_jni/jni_env.h)）：
  提供与 Android `jni.h` 槽位兼容的 `JNIEnv`/`JavaVM` 函数表；JNI 调用经
  guest trampoline/thunk 回到 VM。

当前 ABI 分支：

| Guest ELF | 宿主 | 当前执行方式 |
| --- | --- | --- |
| ELF64 AArch64 | 任意宿主 | `NativeRuntime` → `GuestAddressSpace` → `A64Cpu`；aarch64 宿主另有原生 JIT |
| ELF64 x86_64 | x86_64 | [native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc) 直接转同 ABI 的宿主后端，经 `LoadNativeLibrary` 使用宿主 `dlopen`/`dlsym` |
| 其他 ELF/32 位 | 任意宿主 | 拒绝加载 |

x86_64 这一行是当前实现与“完全不交给宿主 linker”目标的例外，见第 3.1 节。

## 2. 已实现

以下内容以当前源码和测试入口为证据；测试覆盖不等同于所有 Android ABI 或所有
公共库都可运行。

### 2.1 加载、ELF 与模块管理

- `System.loadLibrary`/nativeLoad、ClassLoader 作用域、同名库幂等和冲突检测、
  搜索根目录、库名 basename 查找和根目录逃逸拒绝。
- Guest ELF64 little-endian；PT_LOAD、入口/导出符号、`DT_NEEDED` 依赖递归加载、
  SONAME、依赖循环、缺失依赖报错。
- ELF 特性：sectionless ELF、加载对齐、PT_TLS、RELA、RELR、Android packed
  RELR/RELA、IFUNC、TLSDESC、SMC 代码 epoch、`init_array`/`fini_array` 和
  `__cxa_atexit` 析构。
- guest `dlopen`/`dlsym`/`dlclose`/`dl_iterate_phdr` 语义由 `NativeRuntime`
  内部实现，不调用宿主 linker；符号查找按模块 scope/global/local 规则处理。
- `JNI_OnLoad`/`JNI_OnUnload` 和 `RegisterNatives` 链路已经接通。

对应测试：`advanced_load_smoke`、`android_packed_load_smoke`、
`sectionless_elf_smoke`、`tls_load_smoke`、`smc_load_smoke`、
`fixture_load_smoke`、`guest_native_search_smoke`。

### 2.2 地址空间

- Guest 内存的保留、映射、读写、保护属性、可执行范围跟踪和页大小配置。
- Guest 代码、栈、TLS、ELF 映射和外部调用缓冲区通过同一地址空间管理。
- `GuestAddressSpace` 并发访问有独立 smoke。

### 2.3 AArch64 CPU

- A64 标量整数、分支与控制流、PC 相对访问、状态寄存器、FP/SIMD/NEON、
  crypto、原子/独占访问、异常和缺页恢复、syscall 与 signal 注入。
- 解码块缓存；aarch64 宿主上有原生 JIT，其他宿主使用解释执行/块缓存路径。
- 设备 probe 覆盖：FP、atomic、SIMD、crypto、JNI graphics、pthread、math、
  format、libc、system、environment、block cache 和 native JIT。

aarch64 宿主上的 JIT 会在宿主暴露对应特性时原生执行 AES/PMULL/SHA-1/2/512/
SHA-3，缺失特性的宿主回退到解释器。JIT 当前并不是全 ISA 代码生成，缺口见
第 3.3 节。

### 2.4 syscall、VFS 与 Bionic

- syscall 分发按 fd、VFS、I/O、event、net 分模块；覆盖 guest fd、mmap/mprotect、
  open/read/write、目录和路径、pipe、socket/bind/listen/connect/accept、
  send/recv、poll/epoll、timerfd/eventfd/signalfd、futex、时间/睡眠、进程身份、
  信号等。
- 虚拟文件系统、环境变量、`/proc` 风格虚拟文件、fd 投影和进程 fs 状态。
- Bionic 外部调用按 I/O、内存/I/O、平台、进程、pthread、system、time 分文件
  实现，例如 libc/libm/libdl/libz 及部分平台库符号的 guest 侧 fallback。
- 已补 `stdin`/`stdout`/`stderr` 全局 `FILE` 句柄、`printf`/`vprintf`/`putchar`、
  字符串 `strnlen`/`strlcpy`/`strlcat`/`stpncpy`/`strsep`/`strtok_r`/`memmem`/
  `strndup` 和 `malloc_usable_size`；对应路径在 `guest_format_smoke` 中通过外部
  token 实调验证。
- 已补 `qsort`/`bsearch`（通过 `A64Cpu::CallNested` 调用 guest comparator）、
  `fgetc`/`getc`/`putc`/`fputc`、`getcwd`、`madvise`、`perror` 及 socket
  `getpeername`/`getsockopt`/`setsockopt`、`inet_pton`/`inet_ntop`；对应路径
  在 `guest_libc_vfs_smoke` 中实调验证。
- 已补 `getaddrinfo`/`freeaddrinfo`（按 Bionic `addrinfo`/`sockaddr` ABI 转换，
  覆盖 IPv4/IPv6）以及 `gmtime_r`/`localtime_r`/`mktime`/`timegm`；
  `inet_pton`/`inet_ntop` 同时修正了 guest `AF_INET6=10` 到宿主 family 的映射。
- 有生成的 Bionic 符号清单和 ABI 审计入口，见 [native_abi_audit.sh](../tools/native_abi_audit.sh)；
  [bionic_symbol_audit.py](../tools/bionic_symbol_audit.py) 输出逐符号注册/dispatch 矩阵
  `bionic_symbol_coverage.tsv`。

对应测试：`syscall_core_smoke`、`guest_libc_vfs_smoke`、`guest_format_smoke`、
`guest_thread_smoke`、`futex_queue_smoke`、`signal_smoke` 等。

### 2.5 线程、同步、TLS、信号与进程

- Guest 线程管理、pthread identity、TLS 模块图片与 TLSDESC、每线程 errno 和
  pthread key/destructor。
- futex wait/wake/requeue/wake-op，包含 `FUTEX_WAIT_BITSET`/`FUTEX_WAKE_BITSET`
  的逐 waiter 位掩码；mutex、condition、rwlock、barrier 和线程取消语义。
- Guest signal 处理：handler、signal mask、pending 和 JDK/Android 侧 signal
  链路的接入。
- 虚拟进程信息：PID/PPID/TID、子进程 fork/wait 的 guest/host PID 映射、进程组/
  会话和虚拟进程文件；与 `Thread`/GuestTask/Carrier 调度器协同。
- JNI 的 `AttachCurrentThread`/`DetachCurrentThread`/`GetEnv` 与 Guest 线程
  身份绑定。

### 2.6 JNI

- JNI ABI：`JNIEnv` 233 个槽位（4 reserved + 229 callable），`JavaVM` 8 个槽位
  （3 reserved + 5 callable）；`JNINativeInterface` 槽位顺序与 Android
  `jni.h` 逐槽对齐。
- JNI 槽位语义：local/global/weak 引用、Class/Field/Method ID、NewObject、
  Call/CallNonvirtual/CallStatic 全返回类型族、字符串和数组、Critical 区、
  DirectByteBuffer、反射镜像、异常、Monitor、ClassLoader override、
  `RegisterNatives`/`UnregisterNatives`、`JNI_OnLoad`、`GetJavaVM`。
- Guest Native 的 JNI 调用由 `guest_native_jni_runtime.cc` 的 guest JNI 分发
  层处理；JNI shell 和 trampoline 由 `NativeRuntime`/`guest_jni` 共同维护。
- `DefineClass` 按 AOSP ART 行为有意不支持：记录告警并返回 null，不是待补
  缺口（对照 [jni_internal.cc](../reference/art/runtime/jni/jni_internal.cc)）。

JNI 验证入口：[jni_smoke](../app/src/main/cpp/tests/core/jni_smoke.cc)、
[jni_deep_smoke](../app/src/main/cpp/tests/core/jni_deep_smoke.cc)、
[jni_shell_smoke](../app/src/main/cpp/tests/core/jni_shell_smoke.cc)、
[jni_full_smoke](../app/src/main/cpp/tests/core/jni_full_smoke.cc)；设备端还有
`jni.thread_attach`、`jni.checkjni` 和 `a64.jnigraphics` probe。

这四套主机 JNI 测试现已改为以 `runtime-lib-debug.apk` 作为 multidex boot
（与设备一致）并全部通过。`jni_full_smoke` 验证 229 个 env callable 槽位
和 5 个 VM callable 槽位全部是 Guest thunk，并覆盖 Call 族、Critical 区、
DirectByteBuffer、RegisterNatives、loadLibrary/JNI_OnLoad 等语义；测试用
`tests/core/host_bridge_stubs.cc` 和 `guest_task_hooks_stub.cc` 补齐主机链接
所需的 Android-only host bridge 符号，不代表 UI/平台服务已实现。

### 2.7 验证入口与当前审计数据

- [nativevm_tests.sh](../tools/nativevm_tests.sh)：22 个 NativeVM smoke，覆盖
  ELF/加载、A64、pthread/TLS、futex/同步、signal、syscall、VFS、地址空间并发。
- 4 个 JNI 测试脚本和 22 个 NativeVM smoke 之外，target-app 通过
  `RuntimeA64Probe` 等 completion probe 在设备上验证 Guest Native。
- 四套 JNI 主机测试当前均运行通过；`jni_full_smoke` 同时验证全部 JNIEnv/
  JavaVM callable 槽位已接到 Guest thunk。
- [native_abi_audit.sh](../tools/native_abi_audit.sh) 生成：
  - JNI 槽位和 ABI 偏移；
  - Bionic 参考符号清单（`bionic_symbols.generated.tsv`）；
  - Bionic 逐符号注册/dispatch 矩阵（`bionic_symbol_coverage.tsv`；当前
    libc 536/1434、libm 98/286、bionic-core 640/1732、capability 16/2501；
    registered 中 handler 476、guest-math 96、guest-string 57、data 5、
    registered-without-handler 27；该矩阵仍不代表调用语义覆盖）；
  - target APK 原生模块和未解析符号；
  - A64 指令 census（当前 target fixture：173 个 mnemonic、185412 条指令）。
- 当前生成的 target fixture 清单为 14 个 arm64 原生模块、未解析符号 0。这个
  结果只证明当前 fixture 的符号面，不代表所有 Android/Bionic API。
- 最近一轮验证：`nativevm_tests.sh` 全套通过（`guest_format_smoke` 覆盖 libc/
  stdio 互操作；`guest_libc_vfs_smoke` 覆盖 qsort/bsearch/stdio/getcwd/socket/
  perror/getaddrinfo/time 路径；`a64_decode_smoke`/`a64_extended_smoke` 验证宿主
  支持时 AES/PMULL/SHA-1/2/512/SHA-3 JIT 原生执行与差分语义），四套 JNI 主机
  测试通过；
  `:runtime-lib:assembleDebug`、`:app:assembleDebug` 与
  `:target-app:assembleDebug` 通过，arm64 设备 ABI 审计通过。
- 目标 probe 的显式 JIT 缺口登记在
  [RuntimeA64Probe.java](../target-app/src/main/java/com/coke/target/RuntimeA64Probe.java)。

## 3. 仍需实现或补齐

### 3.1 x86_64 宿主后端与 Guest-only 原则

- x86_64 宿主上的 x86_64 ELF 目前由 `native_manager` 直接走宿主
  `LoadNativeLibrary`/`dlopen`/`dlsym`，绕过 `GuestAddressSpace` 和 `A64Cpu`。
- 需要决定：实现 x86_64 Guest ELF 执行后端，或在架构契约中正式声明
  “x86_64 同 ABI 宿主后端”为例外并调整验收口径。
- 当前 `dlopen/dlsym` 合规扫描只检查 `nativevm/`，不检查 `native_binding/`，
  所以这条路径不会被现有脚本拦住。

### 3.2 Guest ABI 范围

- 不支持 32 位 ELF（armeabi-v7a/x86）。
- x86_64 Guest ELF 的实际执行依赖宿主后端；非 x86_64 宿主上不可执行。
- 需要一份按宿主 ABI × Guest ABI 的加载/执行支持矩阵，并让 `System.loadLibrary`
  的失败信息与文档一致。

### 3.3 A64 JIT 与解码覆盖

- JIT 当前覆盖 GPR、部分整数 NEON、非 flag FP move/ABS/NEG、控制流、PC 相对
  访问、状态寄存器、异常恢复和运行时边界；AES/PMULL/SHA-1/2/512/SHA-3 在宿主
  暴露对应 HWCAP/Apple FEAT 时进入原生 JIT，否则回退；扩展整数 NEON 仍走边界。
- 仍缺：保持 flags 的 SIMD/FP、标量 FP codegen、剩余 ISA 族、完整异常帧
  重建。解释器解码器也有显式 unsupported 出口（部分 MRS/MSR、SIMD
  load/store opc 等）。
- 需要以 target/真实 APK 的指令 census 建立“解释器覆盖 / JIT 覆盖 / 回退”
  三列矩阵，而不是只看总 mnemonic 数。

### 3.4 syscall、Bionic 与平台库

- 未识别的 syscall 默认返回 `ENOSYS`；已知缺口包括 `execv`、`openat2`/
  `renameat2` 的若干 flag、inotify 的宿主能力条件分支等。
- Bionic 符号清单已有逐符号注册/dispatch 矩阵（`bionic_symbol_coverage.tsv`），
  但注册面仍低：当前 libc 536/1434、libm 98/286、bionic-core 640/1732、
  capability 16/2501。已注册的符号中仍有 27 个没有 handler 引用（如
  `frexp`、locale/宽字符转换、`strerror_r`、`vsscanf`、fortified
  `__strcpy_chk`/`__strncpy_chk2`、`AndroidBitmap_*` 等），另有大量未注册
  符号；矩阵仍不等同于公开 API 或调用语义覆盖。
  target fixture 未解析为 0 不能覆盖真实 APK。
- 平台库白名单已按当前 arm64 模拟器的 `public.libraries` 扩展到 31 项（含
  `ld-android.so`），但设备清单会随系统版本/ABI 变化，尚未做成动态读取；
  Vulkan、MediaNDK、Camera2NDK、AAudio 等库即使能解析依赖，其 API 符号仍需要
  逐项实现 guest fallback，或明确返回不支持。
- 含 `/` 的 `DT_NEEDED` 目前直接拒绝；Android linker 的完整 namespace/
  dependency 语义还需要补齐或记录边界。

### 3.5 JNI 语义

- 四套主机测试已经覆盖槽位表、调用族、引用、字符串/数组、Critical、
  DirectByteBuffer、异常、注册和回调重入；仍需建立完整的逐槽位语义矩阵，
  包括未直接覆盖的 V/A 变体组合、weak global 清理时序和跨线程 Attach 的
  设备端回归。
- 需要分别报告两条路径的覆盖率：`A64Cpu` Guest JNI 分发与 x86_64/宿主同 ABI
  后端。设备 probe 的覆盖要扩展到完整 JNI 槽位，而不是只看 JNI graphics/
  attach 等少数场景。

### 3.6 验证数据与文档维护

- 已用 arm64 模拟器生成 Guest ABI 布局和 `/system/etc/public.libraries.txt`
  清单；需要把这些设备审计结果纳入固定回归，并覆盖不同 API/ABI。
- 需要把“已实现/未实现/已知 bug”的测试结果集中记录，避免脚本、注释和文档
  各自描述不同状态。
- 新增 syscall、JNI 槽位、平台库或 A64 指令时，应同时更新本文件、对应测试
  和 ABI audit 预期值；JNI 槽位计数以 233 env/8 VM 为准。

## 4. 建议后续顺序

1. 先确定 x86_64 Guest ELF 的架构决策，并统一合规检查范围。
2. 在真实设备上生成完整 ABI 布局和 `public.libraries` 清单；用真实 APK 收集
   未解析符号、syscall、JNI 槽位和 A64 指令命中。
3. 按命中频率补齐 syscall/Bionic/平台库覆盖，并建立逐符号矩阵。
4. 完成 JNI 逐槽位/双路径语义回归矩阵（四套主机测试现已通过，保持 ART 对
   `DefineClass` 的不支持行为）。
5. 完成 A64 JIT 的剩余 ISA/异常帧覆盖。
6. 如兼容目标包含 32 位 APK，再增加 32 位 Guest ELF 执行后端。
