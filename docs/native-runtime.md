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
- `guest_jni`（[jni_env.h](../app/src/main/cpp/vm_jni/jni_env.h)）：
  提供与 Android `jni.h` 槽位兼容的 `JNIEnv`/`JavaVM` 函数表；JNI 调用经
  guest trampoline/thunk 回到 VM。

当前 ABI 分支：

| Guest ELF | 宿主 | 当前执行方式 |
| --- | --- | --- |
| ELF64 AArch64 | 任意宿主 | `NativeRuntime` → `GuestAddressSpace` → `A64Cpu`；aarch64 宿主另有原生 JIT |
| ELF64 x86_64 | x86_64 | 默认拒绝；仅当显式开启 `DEXVM_ALLOW_HOST_ABI_GUEST` 时经 [native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc) 转宿主后端，使用 `LoadNativeLibrary`/`dlopen`/`dlsym`（兼容例外，不在 Guest Native 隔离内） |
| ELF64 x86_64 | 非 x86_64 | 拒绝加载 |
| 其他 ELF（含 32 位） | 任意宿主 | 拒绝加载 |

`Build.SUPPORTED_ABIS`/`CPU_ABI` 只声明 Guest Native 实际支持的 ABI：arm64 宿主
与默认构建的 x86_64 宿主只报告 `arm64-v8a`；只有显式开启 x86_64 宿主兼容后端
时才加入 `x86_64`。32 位 Guest ABI 不再被声明，详见第 3.1/3.2 节。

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
`fixture_load_smoke`、`vm_native_search_smoke`。

### 2.2 地址空间

- Guest 内存的保留、映射、读写、保护属性、可执行范围跟踪和页大小配置。
- Guest 代码、栈、TLS、ELF 映射和外部调用缓冲区通过同一地址空间管理。
- `GuestAddressSpace` 并发访问有独立 smoke。

### 2.3 AArch64 CPU

- A64 标量整数、分支与控制流、PC 相对访问、状态寄存器、FP/SIMD/NEON、
  crypto、原子/独占访问、异常和缺页恢复、syscall 与 signal 注入。
- 解码块缓存；aarch64 宿主上有原生 JIT，其他宿主使用解释执行/块缓存路径。
- 原生 JIT 覆盖扩展整数 NEON（TBL/TBX、全宽度 UZP/ZIP/TRN、XTN/XTN2、
  比较与归约族）、SIMD/FP load/store（含单寄存器、成对与 LD1/LD2 结构访问）、
  BFM/EXTR/寄存器移位、标量 FP（FP-to-GPR 转换保留解释器语义）及白名单内的
  向量 FP（FPCR trap 时回退解释器）；AES/PMULL/SHA-1/2/512/SHA-3 在宿主暴露
  对应特性时原生执行。
- JIT 保留 x28 作为帧指针；只有实际以 x28 作为 GPR 操作数的指令才回退，
  立即数或向量字段的原始位值等于 28 时不再误判。
- JIT 故障路径显式保存并恢复宿主 FPCR/FPSR，`siglongjmp` 不会把 Guest FP
  陷阱位留在宿主线程。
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
  `strndup` 和 `malloc_usable_size`；对应路径在 `vm_format_smoke` 中通过外部
  token 实调验证。
- 已补 `qsort`/`bsearch`（通过 `A64Cpu::CallNested` 调用 guest comparator）、
  `fgetc`/`getc`/`putc`/`fputc`、`getcwd`、`madvise`、`perror` 及 socket
  `getpeername`/`getsockopt`/`setsockopt`、`inet_pton`/`inet_ntop`；对应路径
  在 `vm_libc_vfs_smoke` 中实调验证。
- 已补 `getaddrinfo`/`freeaddrinfo`（按 Bionic `addrinfo`/`sockaddr` ABI 转换，
  覆盖 IPv4/IPv6）以及 `gmtime_r`/`localtime_r`/`mktime`/`timegm`；
  `inet_pton`/`inet_ntop` 同时修正了 guest `AF_INET6=10` 到宿主 family 的映射。
- 有生成的 Bionic 符号清单和 ABI 审计入口，见 [native_abi_audit.sh](../tools/native_abi_audit.sh)；
  [bionic_symbol_audit.py](../tools/bionic_symbol_audit.py) 输出逐符号注册/dispatch 矩阵
  `bionic_symbol_coverage.tsv`。

对应测试：`syscall_core_smoke`、`vm_libc_vfs_smoke`、`vm_format_smoke`、
`vm_thread_smoke`、`futex_queue_smoke`、`signal_smoke` 等。

### 2.5 线程、同步、TLS、信号与进程

- Guest 线程管理、pthread identity、TLS 模块图片与 TLSDESC、每线程 errno 和
  pthread key/destructor。
- futex wait/wake/requeue/wake-op，包含 `FUTEX_WAIT_BITSET`/`FUTEX_WAKE_BITSET`
  的逐 waiter 位掩码；mutex、condition、rwlock、barrier 和线程取消语义。
- Guest signal 处理：handler、signal mask、pending 和 JDK/Android 侧 signal
  链路的接入。
- 虚拟进程信息：PID/PPID/TID、子进程 fork/wait 的 guest/host PID 映射、进程组/
  会话和虚拟进程文件；与 `Thread`/Looper 线程模型协同。
- JNI 的 `AttachCurrentThread`/`DetachCurrentThread`/`GetEnv` 与 Guest 线程
  身份绑定。
- Guest Java 线程调用 guest native 时统一经过 `NativeRuntime::CallInternal`：
  当前已在某个 `GuestThread` 内则走该线程 CPU 的 `CallNested`，否则回落到
  共享 `main_thread_` 的顶层调用；该顶层路径用递归互斥量串行化，避免 Apm
  这类并发 native 调用互相破坏 SP/TLS/上下文。真正的 per-Java-thread native
  栈/TLS 仍未实现（见 3.5）。
- `NativeRuntime` 析构先 `GuestThreadManager::StopAll()` 再释放线程管理器；
  每个 `GuestThread` 携带 cancellable wake pipe，`Shutdown()` 取消等待在
  `select`/`pselect`/`poll` 的 guest native 线程，避免进程/会话释放与阻塞
  syscall 互相卡死。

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
- 宿主 linker 边界：默认 `DEXVM_ALLOW_HOST_ABI_GUEST=OFF`；生产代码中的
  `dlopen`/`dlsym`/`dlclose` 只允许出现在
  `native_binding/native_manager.cc`，且 x86_64 Guest ELF 分支受该宏保护。
  `native_abi_audit.sh` 会检查该合规约束；只有显式
  `-PdexvmAllowHostAbiGuest=true` 才启用兼容后端。
- 最近一轮验证：`nativevm_tests.sh` 全套通过（`vm_format_smoke` 覆盖 libc/
  stdio 互操作；`vm_libc_vfs_smoke` 覆盖 qsort/bsearch/stdio/getcwd/socket/
  perror/getaddrinfo/time 路径；`a64_decode_smoke`/`a64_extended_smoke` 验证宿主
  支持时 AES/PMULL/SHA-1/2/512/SHA-3、扩展整数 NEON、SIMD load/store 与
  LD1/LD2 结构访问、BFM/EXTR/寄存器移位的 JIT 原生执行、x28 真/假操作数分类、
  标量 FP 原生执行/FPCR 陷阱回退、JIT 故障后的宿主 FPCR 恢复与差分语义），
  四套 JNI 主机测试通过；
  `:runtime-lib:assembleDebug`、`:app:assembleDebug` 在默认 OFF 与
  `-PdexvmAllowHostAbiGuest=true` 两种配置下通过，
  `:target-app:assembleDebug` 通过，arm64 设备 ABI 审计通过。
- 2026-12-16 arm64 API 35 模拟器实跑知乎 11.14.0：修复 guest Java 线程并发
  guest native 调用和会话收尾阻塞后，结构化设备考卷已通过
  `frameworkState`、`application.create`、`application.attachBaseContext`
  （约 157 s）以及 provider[0]–provider[5] 的 create/attachInfo/onCreate，
  当前停在 `provider[6].attachInfo`：`androidx.core.content.FileProvider`
  报 `Missing android.support.FILE_PROVIDER_PATHS meta-data`；同时 host Kotlin
  stdlib 已不再随 boot classpath 下发，`org.json`、`android.util.Pair`、
  `android.preference.PreferenceManager` 补入 guest boot 库。本轮
  `nativevm_tests.sh` 全套及四套 JNI 主机测试通过；剩余缺口见 3.6。
- 目标 probe 的显式 JIT 缺口登记在
  [RuntimeA64Probe.java](../target-app/src/main/java/com/coke/target/RuntimeA64Probe.java)。

## 3. 支持边界与仍需补齐

本节先记录已决定的 x86_64 宿主支持边界，其余小节仍为待补齐缺口。

### 3.1 x86_64 宿主后端支持边界（已决定）

- x86_64 宿主上的 x86_64 Guest ELF 是当前唯一会绕过 Guest Native 隔离的路径。
  默认构建直接拒绝；只有显式打开 CMake `DEXVM_ALLOW_HOST_ABI_GUEST=ON`
  （Gradle：`-PdexvmAllowHostAbiGuest=true`）才进入
  `LoadNativeLibrary` 的宿主 `dlopen`/`dlsym` 兼容后端。该模式是显式 opt-in，
  明确不提供 Guest Native 隔离保证。
- 默认 OFF 时，`native_manager` 在 ELF machine 分支返回
  `host-ABI compatibility backend is disabled (DEXVM_ALLOW_HOST_ABI_GUEST=OFF)`，
  不调用宿主 linker。
- 合规扫描已覆盖 `app/src/main/cpp` 的生产代码（不含测试）：宿主
  `dlopen`/`dlsym`/`dlclose` 调用只允许出现在
  `native_binding/native_manager.cc`，且 x86_64 分支必须受
  `DEXVM_ALLOW_HOST_ABI_GUEST` 保护；`native_abi_audit.sh` 同时校验 CMake
  默认值为 OFF。
- `Build.SUPPORTED_ABIS`/`CPU_ABI` 与边界一致：默认构建的 x86_64 宿主只报告
  `arm64-v8a`；开启兼容后端才加入 `x86_64`。arm64 宿主不再声明未实现的
  `armeabi-v7a`/`armeabi`。

宿主 ABI × Guest ELF 支持矩阵：

| 宿主 ABI | Guest arm64-v8a | Guest x86_64 | 32 位 Guest ELF |
| --- | --- | --- | --- |
| arm64-v8a | Guest Native（A64Cpu；aarch64 宿主有 A64 JIT） | 拒绝 | 不支持 |
| x86_64 | Guest Native（A64Cpu 解释器） | 默认拒绝；显式开启兼容后端时走宿主 linker（不属于 Guest Native 隔离） | 不支持 |

### 3.2 Guest ABI 范围

- 32 位 Guest ELF（armeabi-v7a/x86）仍没有 CPU 后端；`Build.SUPPORTED_ABIS`
  已不再虚假声明这些 ABI，当前明确为不支持。
- x86_64 Guest ELF 的执行边界见 3.1；非 x86_64 宿主始终拒绝。
- 宿主 ABI × Guest ABI 的加载/执行支持矩阵已固定在 3.1；`System.loadLibrary`
  的失败信息需继续与该矩阵保持一致。

### 3.3 A64 JIT 与解码覆盖

- JIT 当前覆盖 GPR、扩展整数 NEON（TBL/TBX、全宽度 permute、XTN/XTN2、
  比较与归约族）、SIMD/FP load/store（含单寄存器、成对与 LD1/LD2 结构访问）、
  标量 FP 及白名单向量 FP（FPCR trap 时回退；FP-to-GPR 转换保留解释器语义）、
  BFM/EXTR/寄存器移位、控制流、PC 相对访问、状态寄存器、异常恢复和运行时
  边界；AES/PMULL/SHA-1/2/512/SHA-3 在宿主暴露对应 HWCAP/Apple FEAT 时进入
  原生 JIT，否则回退。
- 仍缺：实际以 Guest x28 作为 GPR 操作数的指令会因保留寄存器冲突而回退（非
  寄存器字段的 28 位误解已排除）、FP-to-GPR 转换、部分系统寄存器/非白名单
  向量 FP 解码族、完整异常帧重建，以及保留在共享运行时边界的原子/独占操作。
  解释器解码器也有显式 unsupported 出口（部分 MRS/MSR、SIMD load/store opc
  等）。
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
- Guest Java 线程调用 guest native 仍共享 `main_thread_` 的 native context；
  当前的递归互斥量只保证串行化、避免并发破坏 SP/TLS，尚未实现每 Java 线程
  独立 native 栈/TLS/CPU context。依赖 native 线程身份的 Apm/packer 运行时
  还需要这一面才能做到语义等价。

### 3.6 验证数据与文档维护

- 已用 arm64 模拟器生成 Guest ABI 布局和 `/system/etc/public.libraries.txt`
  清单；需要把这些设备审计结果纳入固定回归，并覆盖不同 API/ABI。
- 需要把“已实现/未实现/已知 bug”的测试结果集中记录，避免脚本、注释和文档
  各自描述不同状态。
- 新增 syscall、JNI 槽位、平台库或 A64 指令时，应同时更新本文件、对应测试
  和 ABI audit 预期值；JNI 槽位计数以 233 env/8 VM 为准。

### 3.7 真实 APK 设备化运行缺口（知乎 11.14.0）

- 在 arm64 API 35 AVD 上通过窗口模式实跑知乎 11.14.0：`frameworkState`、
  `application.create` 通过；修复并发 guest native 调用与会话收尾后，
  `application.attachBaseContext` 通过（约 157 s），随后 provider[0]–[5]
  的 create/attachInfo/onCreate 通过，当前停在 `provider[6].attachInfo`：
  `androidx.core.content.FileProvider` 抛
  `Missing android.support.FILE_PROVIDER_PATHS meta-data`。这说明真实
  APK 的 provider meta-data / 资源 XML 解析链仍有设备保真缺口。
- 该次启动还暴露并修补了三类基础问题：guest Java 线程共享主 native context
  造成的并发 SIGSEGV、`NativeRuntime` 析构与阻塞 syscall 线程互相卡死，以及
  boot classpath 意外携带 host Kotlin stdlib 遮蔽 APK 自身（混淆）Kotlin
  类的阴影；`org.json`、`android.util.Pair`、
  `android.preference.PreferenceManager` 已补入 guest boot 库。
- 已有静态需求报告仍给出 `android.*` 1253 个引用类中 979 个缺口、11522 个
  引用成员中 9478 个缺口；真实 APK 的设备化运行要在这份需求面上继续逐项
  补齐，当前第一阻塞点是 provider 资源/meta-data 语义，而非缺失少量类。
- 线程模型决策（2026-12-16）：不再在协程调度上补 per-Java-thread native
  context，改为移除 guest Java 协程调度、采用 OS 线程模型；当前未关闭的
  运行/兼容性缺口也一并记录在
  [Guest 运行时实施文档](runtime-implementation.md)。

### 3.8 原生热点库直执行试点（2026-12-28）

- 目标：在 Android/Linux arm64 上复用同 ISA 优势，让纯计算热点库不再经过
  A64 JIT/解释器，直接以宿主 AArch64 ABI 执行；不替代现有 JIT，只做显式
  opt-in。
- 已实现接口：
  - `ElfImage::ApplyFinalProtections`：按 PT_LOAD 的 PF_R/W/X 把镜像页设为
    R / RX / RW，拒绝同页 W+X；若 Android SELinux 拒绝对 app 数据目录的
    MAP_PRIVATE 文件映射 `mprotect(PROT_EXEC)`（execmod），自动把该段复制到
    同地址匿名页（appdomain JIT execmem）后再设 RX，保留已重定位/初始化字节。
  - `NativeRuntime::EnableDirectNativeModule(module_base, error)`：模块重定位与
    initializer 完成后开启直执行；当前拒绝带 PT_TLS 的模块（试点边界）。
  - `NativeRuntime::CallExportDirect(name, args)`：校验导出地址处于 EXEC 范围后
    以原生函数指针直接调用，支持最多 8 个整数（x0-x7）参数、x0 返回值；
    未 opt-in 的导出会被拒绝。
  - `GuestAddressSpace::IsExecutable` 用于校验直执行地址。
- 设备验证（emulator-5554，arm64 user 版，Enforcing）：`direct_exec_smoke`
  在 shell 域与 `run-as com.nestvm.host` 的 app 域均通过，覆盖匿名映射与
  `host_image_path` 文件映射两条加载路径、W^X 写拒绝、50M 迭代纯计算热点
  （约 120ms）；`direct_native_runtime_smoke` 验证 JIT 与直执行结果一致、
  未 opt-in 拒绝、两者共存于同一模块；短函数 `direct_mix` 2 万次调用
  直执行约 1ms，JIT 约 5.3ms（边界调用开销约 5 倍收益）；长循环稳态 JIT
  生成质量接近 clang -O2（约 52ms vs 51ms），直执行主要收益在跳过 JIT 编译/
  解释与调用分发、以及可预测的启动/内存开销。
- 已知边界（后续推进）：尚不支持 FP/SIMD 参数与返回值、TLS（TPIDR_EL0）、
  外部符号（bionic/libm/liblog/JNI/GL）直接调用；真实热点库（如 libamapr）
  需要补齐 compat libc/libm/TLS/JNI/GL 间接表与 per-module 白名单后，才能把
  guest 内调用点替换为直执行入口。当前 API 适合 host 侧边界的热点纯计算库/
  回调函数试点。
- 从试点扩展到模块级默认直执行的完整改造范围、关键设计、分阶段门禁与信任
  边界决策见 [直执行迁移方案](direct-execution-plan.md)。

## 4. 建议后续顺序

1. 在真实设备上生成完整 ABI 布局和 `public.libraries` 清单；用真实 APK 收集
   未解析符号、syscall、JNI 槽位和 A64 指令命中。
2. 按命中频率补齐 syscall/Bionic/平台库覆盖，并建立逐符号矩阵。
3. 完成 JNI 逐槽位/双路径语义回归矩阵（四套主机测试现已通过，保持 ART 对
   `DefineClass` 的不支持行为）。
4. 完成 A64 JIT 的剩余 ISA/异常帧覆盖。
5. 如兼容目标包含 32 位 APK，再增加 32 位 Guest ELF 执行后端；当前支持矩阵
   明确不含 32 位。
6. 真实 APK 设备化考卷当前停在 provider[6].attachInfo：先补 `FileProvider`
   meta-data / 资源 XML 解析链，再消除 guest Java 线程共享 `main_thread_`
   native context 的长期限制（线程模型已决定改为 OS 线程，见上述设计稿）。
