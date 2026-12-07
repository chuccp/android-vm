# Guest Native Machine VM 实施设计

> 本文是详细技术参考。当前执行顺序、阶段门槛和交付边界见
> [Guest Native Machine VM 主实施计划](guest-native-machine-vm-design.md)。

> 状态：架构决策与实施规格；独立测试 APK 的设备路径已跑通。
> 日期：2026-12-06
> 当前实施与回归矩阵：[current-status.md](current-status.md)
> 完整 Bionic/JNI/signal/JIT/SMC 实施计划：[nativevm-full-runtime-implementation.md](nativevm-full-runtime-implementation.md)
> 逐项 Native/Bionic 缺口：[guest-native-bionic-gap-checklist.md](guest-native-bionic-gap-checklist.md)
> 目标：Guest APK 内的 ELF `.so` 由本项目自己的 ELF loader 装载，由自己的
> CPU 解释器/JIT 执行；不调用宿主 `dlopen/dlsym` 装载 Guest `.so`，不把 Guest
> 机器码入口交给宿主 CPU 直接执行，不借用宿主 ART 的 JNI 执行环境。
> 2026-12-06 状态：完整 `nativeHookProbe` 已通过，包含 native/Java/libc/
> syscall 身份、FD、maps、mountinfo、fork/socket/popen。`memmove` 根因是
> A64 index writeback；后续 `statvfs` ABI 越界和 `__fread_chk` 参数顺序也已修复。

## 1. 结论

路线可行，逻辑自洽：

```text
Guest DEX -> 自研 DEX 解释器
Guest ELF -> 自研 ELF loader -> 自研 AArch64 CPU -> 自研 JNI/OS ABI
```

这不是“给现有 native manager 加一个参数”，而是新增一个 Guest Native
Machine，包含 CPU、地址空间、ELF、JNI 和 Linux/Android ABI。DEX VM 与 Native
Machine 共享同一个 Guest Session、对象模型和 GC，但是否继续使用宿主内核提供服务
必须通过受控 RuntimeService，不能让 Guest 原生代码直接解析并执行宿主库。

“浏览器里的 Android 模拟器”可以作为 QEMU/TCG、WASM CPU、虚拟设备和 ELF
加载方式的架构参考，但不能把其中的宿主执行路径直接搬入本项目。关键不是代码从
哪里借鉴，而是最终运行时满足本文的合规不变量。

## 2. 强制合规边界

### 2.1 必须满足

1. Guest `.so` 文件解析、映射、重定位、符号解析和卸载全部由自研 ELF loader 完成。
2. Guest `.text`、PLT、init/fini 入口都以 Guest 虚拟地址表示。
3. Guest 原始机器码只能进入自研 CPU 引擎；解释器或 JIT 生成代码由本项目控制。
4. Guest ELF 的原始代码页不得映射为 `PROT_EXEC`。
5. `JNI_OnLoad`、`Java_*`、`RegisterNatives` 中的函数指针必须是 Guest 地址，
   不能转换为宿主函数指针。
6. `JNIEnv`、`JavaVM`、JNI 函数表、全局/局部引用和异常状态由本项目实现。
7. Guest syscall 必须进入自研 dispatcher；底层可调用宿主内核/libc，但必须经过
   参数翻译、虚拟身份和权限检查。
8. `dlopen/dlsym/dladdr/dl_iterate_phdr` 等 guest API 必须查询 Guest module
   registry，不得把宿主 linker 状态直接暴露给 Guest。
9. Guest 代码不能通过 `dlsym(RTLD_DEFAULT)`、`dl_iterate_phdr` 或 JNI
   反射取得宿主任意函数地址并执行。
10. Session 销毁必须关闭 Guest FD、释放 Guest VA、撤销 JNI 引用、清理
    translation cache 和 Binder 死通知。

### 2.2 允许的宿主交互

以下交互可以使用宿主能力，但只能通过显式 RuntimeService：

- 用宿主内核 `mmap/munmap/mprotect` 管理 Guest 内存 backing；
- 把 Guest 文件、socket、epoll、futex 等操作转发到宿主系统调用；
- 把 Guest GLES、MediaCodec、AudioTrack、Sensor 等平台能力投影为 API 服务；
- 执行本项目自己编译的 C++ JNIEnv/syscall shim；
- 使用宿主 CPU 执行本项目的解释器、JIT 代码和 RuntimeService 实现。

这些不是“借用宿主 ART 执行 Guest `.so`”。禁止的是让 Guest 原始 PC 进入宿主
动态链接器或宿主 CPU 直接执行 Guest `.text`。

### 2.3 Android 环境一致性的准确含义

“虚拟机”本身不是兼容性证明。必须区分三个不同的保证等级：

| 保证 | 含义 | 是否能由架构直接保证 |
| --- | --- | --- |
| G1 Native 执行隔离 | Guest `.so` 不进入宿主 linker/ART，原始 PC 不交给宿主 CPU 执行 | 可以，由加载器和 CPU 边界强制保证 |
| G2 Guest 环境一致性 | Java、native、syscall、`/proc`、TLS、JNIEnv、module registry 返回同一套 Guest 状态 | 可以，但必须逐项实现并测试 |
| G3 任意 APK 兼容 | 任意第三方 APK 的任意行为都成功 | 不能仅凭“使用了 VM”自动保证 |

G1 是结构保证：只要新 backend 没有 host fallback、Guest code page 不可执行、
JNIEnv 和 syscall 不暴露宿主任意入口，宿主 ART/链接器就无法参与 Guest native 执行。

G2 是完整性保证：虚拟机必须让应用通过 Java、JNI、syscall 和 `/proc` 观察到
同一套 Android 环境。任何一处继续返回宿主机值都会造成语义冲突，例如 Java
`Process.myPid()` 返回 Guest PID，而 native `getpid()` 或 `/proc/self/status`
返回宿主 PID。

G3 不是靠 VM 类型自动获得的，因为应用可能依赖：

- PID/TID/UID、`/proc/self/status`、`/proc/self/maps`；
- ELF base、SONAME、`dladdr`、`dl_iterate_phdr`；
- `JNIEnv`/`JavaVM` 地址、JNI 表项是否在合法模块；
- TLS、栈 canary、auxv、VDSO、内存权限；
- 时钟、指令计数、崩溃行为和信号；
- 代码段 CRC、动态加载顺序、跨 `.so` 调用；
- syscall 返回值与 Java `Process`/native 读数是否一致。

因此目标是让 Guest 看到一致、可解释的 Android 设备环境，而不是识别或适配
特定安全机制。Guest Java、native、syscall 三条路径必须看到同一组 pid/uid、
module、TLS 和内存语义。对已经纳入覆盖矩阵的行为，可以由 G1/G2 正确执行；
对未建模行为，不能承诺任意 APK 必然兼容。

正式验收口径：

```text
必须保证：Guest native 执行完全脱离宿主 ART 和宿主 Guest-SO 执行路径
必须保证：已建模的 Guest 环境接口在所有读数间一致
必须测试：代表性第三方 APK 与 Android API 矩阵全部通过
不承诺：未定义、未建模或依赖真实硬件身份的任意 APK 行为绝对兼容
```

## 3. 当前实现边界

设备 Guest native 路径已经切换到自研 Native Machine：

| 位置 | 当前行为 |
| --- | --- |
| `VMethod` | 以 `guest_native_pc` 和 module generation 保存 Guest 绑定 |
| `NativeManager::LoadGuestNativeLibrary` | 读取 APK 内 ELF，交 Guest loader/CPU |
| `GuestNativeJniRuntime` | 自研 JNIEnv/JavaVM，`JNI_OnLoad` 返回 Guest 可见版本 |
| `RegisterNatives` | 保存 Guest PC，不写入宿主函数地址 |
| `DeviceLibraryLoader` | 按设备 ABI 提取 `.so`；arm64 进入自研 Guest VM，x86_64 进入同 ABI Android backend |
| 解释器 native 派发 | 每个 `VMState` 持有 dispatcher，无进程级 Hook |

arm64 设备 APK 加载路径不会调用宿主 `LoadNativeLibrary`；x86_64 Android
构建使用同 ABI Android backend，但仍将 JNI_OnLoad/RegisterNatives 绑定到 VM
的 JNIEnvExt/JavaVMExt。不会进行 arm64 ↔ x86_64 跨 ABI 回退。

当前已验证范围是 target payload/fixture：arm64-v8a、A64 subset、Guest JNI
fixture 子集、基础 libc/pthread/TLS shim。任意大型商业 APK 的 native 尚未
承诺自动兼容。

x86_64 Android 构建从导入 APK 选择 `lib/x86_64`；同 ABI backend 已覆盖
JNI_OnLoad、RegisterNatives 与 native 导出调用，其他 x86_64 边界仍按实际测试
矩阵继续扩展。

## 4. 目标架构

```text
                      Guest Java VM
                            |
                 native method dispatch
                            |
                            v
                 +----------------------+
                 | GuestNativeRuntime   |
                 |  per-process/session |
                 +----------------------+
                    |      |       |
          +---------+      |       +----------------+
          |                |                        |
          v                v                        v
   GuestAddressSpace   GuestJniRuntime      GuestSyscallDispatcher
          |                |                        |
          v                |                        v
      ElfImage[]           |                 RuntimeService / host kernel
          |                |
          v                v
     AArch64CpuVm <---- Guest TLS/thread state
          |
          +---- interpreter
          +---- optional translator/JIT + translation cache
```

### 4.1 模块职责

| 模块 | 职责 |
| --- | --- |
| `nativevm/address_space` | Guest VA、区间权限、读写检查、栈/堆/TLS |
| `nativevm/elf_image` | ELF 解析、PT_LOAD、DYNAMIC、TLS、init/fini、重定位 |
| `nativevm/module_registry` | SONAME、依赖图、符号查找、Guest `dl*` 语义 |
| `nativevm/cpu_a64` | AArch64 寄存器、指令解码、执行、异常退出 |
| `nativevm/cpu_ir` | CPU 无关 IR，可选 AOT/JIT |
| `nativevm/jni_runtime` | JNIEnv/JavaVM、引用、异常、native 注册 |
| `nativevm/syscall_abi` | Guest Linux/Android ABI、虚拟身份、FD |
| `nativevm/runtime_shims` | libc/libm/libdl/liblog/libandroid/libc++ ABI |
| `nativevm/process_domain` | Guest PID/TID、TLS、线程、address space |

### 4.2 所有权

```text
GuestSession
  owns GuestProcessDomain
    owns GuestAddressSpace
    owns GuestNativeRuntime
      owns ModuleRegistry
      owns GuestJniRuntime
      owns GuestSyscallDispatcher
      owns CpuVm
```

Native 对象不能放进 C++ 文件级 static registry；所有状态跟随 Session/
ProcessDomain 生命周期。

## 5. Guest 地址空间

### 5.1 地址布局

每个 Guest ProcessDomain 保留独立虚拟地址区间：

```text
guest_va_range
  native_images
  guest_heap
  guest_stacks
  guest_tls
  mmap_anonymous
  jni_tables
  syscall_trampolines
  reserved_guard_pages
```

Guest 代码页保持 `PROT_READ|PROT_WRITE`，执行时由 CPU 引擎按虚拟 PC 取指。
JIT 缓存页独立管理，使用 W^X，不能让 Guest 直接写入。

### 5.2 内存访问

所有 Guest load/store 必须经过 `GuestAddressSpace::Read/Write`：

- 检查区间是否属于 Guest；
- 检查读写权限；
- 检查对齐和溢出；
- 对代码区写入触发 translation invalidation；
- 对 guard page 返回 Guest SIGSEGV，而不是宿主直接崩溃。

第一阶段可以复用宿主内存指针表示 Guest 数据地址，但必须登记在所有 Guest
range 中。Guest code pointer 永远不能直接作为宿主函数指针。

### 5.3 栈与 TLS

- 每个 Guest thread 有固定 Guest stack 和 guard page；
- CPU 保存 guest SP/PC/FP/SIMD 与 flags；
- `TPIDR_EL0` 指向 Guest TLS 区域；
- Bionic TLS slot、stack canary、errno 和 pthread key 由 Guest TLS 管理；
- 宿主线程 TLS 不可直接暴露给 Guest。

## 6. ELF Loader

### 6.1 输入与验证

支持 ELF64 little-endian AArch64 ET_DYN。当前验证：

- Magic/class/data/machine/type；
- program/section table 边界；
- `p_filesz <= p_memsz`；
- `p_vaddr + p_memsz` 不溢出；
- Guest VA range 不重叠；
- 依赖路径必须来自 APK native library 集合或 Guest namespace。

拒绝可执行栈、异常权限组合、未声明依赖和越界 relocation。

### 6.2 Image 装载

```text
load_bias = reserve(span)
for PT_LOAD:
  zero memsz
  copy filesz from APK
  register guest range
for PT_TLS:
  allocate TLS template
parse PT_DYNAMIC
parse section fallback metadata if PT_DYNAMIC lacks dynsym count
build guest module record
```

`GuestModuleRecord`：

```text
name
guest_path
load_bias
load_start/load_end
phdr_guest_address
phent/phnum
soname
needed[]
dynamic_symbols
gnu_hash
init/fini arrays
tls_template
image_generation
```

### 6.3 依赖图

dependency resolution 顺序：

1. 已加载 Guest module 的 SONAME；
2. 当前 APK 对应 ABI 的 native libraries；
3. Guest namespace 的 allowlist；
4. RuntimeShim registry；
5. 失败返回 `UnsatisfiedLinkError`/`dlopen` 错误。

不得在步骤 2-4 使用宿主 `dlopen`。平台库不会作为 Guest ELF 执行，而是映射为
Guest ABI shim：

```text
libc.so       -> GuestBionicShim
libm.so       -> GuestMathShim
libdl.so      -> GuestDlShim
liblog.so     -> HostLogService ABI
libandroid.so -> HostAndroidApi ABI
libc++_shared -> GuestCxxRuntime
GLES/Media    -> typed RuntimeService
```

### 6.4 Relocation

当前必须支持：

- `R_AARCH64_RELATIVE`；
- `R_AARCH64_GLOB_DAT`；
- `R_AARCH64_JUMP_SLOT`；
- `R_AARCH64_ABS64`；
- TLS relocation：`DTPMOD64`、`DTPREL64`、`TPREL64`、`TLSDESC`；

后续支持：

- `R_AARCH64_COPY`；
- `R_AARCH64_IRELATIVE`/IFUNC；
- RELR、symbol version、weak/visibility。

当前实现已经支持 IRELATIVE/IFUNC、RELR 和 symbol version；
`R_AARCH64_COPY` 与更完整的 weak/visibility 组合仍需扩展。

重定位表执行后必须保留 relocation 边界，禁止未校验写入宿主内存。

### 6.5 初始化与卸载

```text
load dependencies
relocate all dependencies
run dependency init_array
run module init_array
run JNI_OnLoad through Guest CPU
```

`JNI_OnUnload`、`fini_array` 和 dlclose 引用计数必须由 Guest module registry
管理。至少一个 JNI reference 或 native method 仍指向模块时不能卸载。

## 7. AArch64 CPU VM

### 7.1 CPU 状态

```text
A64State
  x[31]
  sp
  pc
  nzcv
  v[32] / fpcr / fpsr
  tpidr_el0
  pstate
  exclusive_monitor
  current_transaction
  signal_state
```

CPU 状态必须属于 Guest thread，不能使用宿主 CPU 的通用寄存器状态。

### 7.2 执行循环

```text
while running:
  word = fetch32(guest_pc)
  insn = decode(word)
  switch insn:
    arithmetic/load-store/branch/simd/sys
  advance pc
  check pending exception/signal/yield
```

分支、异常和 syscall 是“精确 PC”边界。解释器必须能报告当前 Guest PC、
backtrace、模块名和 module offset。

### 7.3 指令覆盖顺序

**核心 A64**

- MOVZ/MOVN/MOVK、ADD/SUB、logical、shift、compare；
- ADR/ADRP、B/BL/B.cond、CBZ/CBNZ、TBZ/TBNZ、BR/BLR/RET；
- LDR/STR/LDP/STP、signed/byte/half/word variants、pre/post-index；
- MADD/MSUB/MUL/UDIV/SDIV；
- CSEL/CSINC/CSET/CCMP；
- load/store exclusive、acquire/release；
- `SVC` trap、`MRS/TPIDR_EL0`、barrier。

**SIMD/FP**

- `movi`、`fmov`、neon load/store、常见 vector arithmetic；
- 按实际 APK 的 mnemonic census 增加，不做“全 ARM 指令”假承诺。

**AArch64 pointer authentication**

目标 fixture 出现 `PACIASP/AUTIASP`。当前可以选择：

- 提供虚拟 PAC 指令语义；
- 在明确授权范围内把 PACIA/AUTIA 作为 no-op，但必须记录兼容策略并与指针值一致。

不能把未识别指令静默 no-op；默认必须产生 Guest `SIGILL`。

### 7.4 ABI

- AAPCS64 integer argument registers x0-x7；
- FP arguments v0-v7；
- return x0/v0；
- stack 16-byte alignment；
- varargs 寄存器保存区和 vector register preservation；
- guest thread entry/exit、setjmp/longjmp、stack canary。

### 7.5 性能策略

先解释器，后 JIT：

1. interpreter 提供正确性和完整 trace；
2. 热块统计；
3. 自研 IR 与 block translation；
4. 自有可执行 cache；
5. 最后接自修改失效。

不能为了性能直接把同一 AArch64 Guest 指令拷贝到宿主执行，即使宿主也是 AArch64。
同 ISA 复制执行仍然违反“Guest 原始代码不直接执行”的边界。

## 8. JNI Runtime

### 8.1 JNI 对象

Guest native 观察到的 `JNIEnv*`、`JavaVM*`、`jclass`、`jobject` 必须位于 Guest
地址空间，或者是 Guest VA 上的 token：

```text
GuestJniEnv {
  function_table_guest_va
  reserved
  object_handle
  vm_handle
}
```

JNI 函数表项不能是宿主 C++ 函数指针；应填入 Guest thunk token。解释器执行
`blr` 到该 token 时进入自研 JNI runtime。

### 8.2 方法绑定

```text
JNI_OnLoad:
  guest JNI_OnLoad PC <- module symbol
  CPU run(JNI_OnLoad, guest JavaVM token)

RegisterNatives:
  read guest JNINativeMethod array
  fnPtr is Guest VA
  VMethod.native_binding = GuestPc(module_generation, fnPtr)

Java native call:
  push Guest frame / arguments
  CPU run(binding.pc)
  decode Guest return/result
```

`VMethod` 不再使用宿主 `void* jni_native_fn` 作为唯一真相；可以保留旧字段作为
过渡，但 Native VM mode 必须走 GuestPc。

### 8.3 JNI 语义

至少覆盖：

- FindClass/Get*ID；
- Get/Set primitive/object/static field；
- String、array、local/global/weak ref；
- Call*Method、Call*MethodV/A；
- Throw/ThrowNew/ExceptionCheck/ClearException；
- NewObject、NewString、GetStringUTFChars；
- GetJavaVM、AttachCurrentThread/DetachCurrentThread；
- RegisterNatives/UnregisterNatives。

每个 JNI 调用必须校验 Guest object token 和 session generation，防止 stale handle。

## 9. Linux/Android ABI 与系统调用

### 9.1 两类入口

Guest 可能通过：

1. libc/PLT 调用；
2. 直接 `svc #0`。

两者都必须进入 GuestSyscallDispatcher：

```text
guest libc function -> RuntimeShim -> SyscallDispatcher
guest svc -> CpuVm trap -> SyscallDispatcher
```

### 9.2 虚拟进程身份

单一 Guest ProcessDomain 提供稳定虚拟值：

```text
guest_pid
guest_tid
guest_uid
guest_package
guest_sdk
guest_process_name
```

Java `Process.myPid`、native `getpid`、`/proc/self/status`、Binder identity 必须
来自同一来源。不能 Java 返回一个值、native 返回宿主进程值、`/proc` 再返回另一个值。

### 9.3 `/proc` 与 auxv

当前至少模拟：

- `/proc/self/status`：Pid/Tgid/TracerPid/Uid；
- `/proc/self/maps`：Guest modules、Guest heap、Guest stack；
- `/proc/self/exe`、`/proc/self/cmdline`；
- `getauxval(AT_PAGESZ/AT_PHDR/AT_BASE/AT_ENTRY/AT_HWCAP)`；
- VDSO 的显式 unsupported 或 Guest synthetic image。

不能为了通过单个检查硬编码文本；所有输出必须由 ProcessDomain/ModuleRegistry 生成。

### 9.4 文件与 FD

- Guest fd 是 per-process fd table，不直接等于宿主 fd；
- `open/read/write/close/dup/pipe/socket` 经 shim 翻译；
- path 根据 Guest data/cache/external root 映射；
- fd 关闭时清理 epoll/poll/socket 引用；
- native FD 传给 JNI 时使用 Guest handle，不能泄露宿主 fd 编号。

### 9.5 线程与同步

- `pthread_create` -> GuestThread + GuestTask；
- `futex`、mutex、cond、rwlock、once、TLS destructor 由 Guest Bionic shim；
- `clone` 必须受控，不能直接创建宿主进程；
- 线程退出要清理 JNI local frame、TLS、FD、exception。

### 9.6 信号与异常

当前支持：

- Guest SIGSEGV/SIGILL/SIGBUS 的 VM trap；
- 未处理异常生成 Guest crash record；
- C++ exception 先按 unsupported 明确失败。

后续实现：

- Guest signal handler；
- DWARF/ARM EHABI 栈展开；
- C++ exception；
- backtrace、dladdr、module offset；
- vmresume 和 native thread destruction。

## 10. 自修改代码与 JIT

### 10.1 解释器模式

不需要代码缓存。Guest store 写入 code bytes 后，下一次 fetch 读取新字节，天然
保持自修改语义。仍需检查写权限和 code page 完整性。

### 10.2 JIT

```text
guest block(k) -> HostBlock(k, generation)
```

失效条件：

- Guest 对 translation block 覆盖区间写入；
- Guest `mprotect` 改变权限；
- Guest 执行 `DC/IC` cache maintenance；
- module unload；
- Session generation 变化。

实现方式：

- code page 保持不可执行；
- Guest store hook 检查 address watermark；
- 翻译缓存单独使用 W^X 可执行页；
- 失效后删除 block，下一次重新翻译；
- 所有外部函数调用通过 Runtime thunk，不直接跳入宿主任意地址。

## 11. Android 环境一致性

目标是提供真实且一致的 Guest Android 机器环境，而不是处理特定安全机制。

### 11.1 必须统一的视图

| 读取面 | 数据源 |
| --- | --- |
| Java Process | GuestProcessDomain |
| getpid/gettid syscall | GuestProcessDomain |
| `/proc/self/*` | GuestProcessDomain |
| ELF base/dladdr | ModuleRegistry |
| dl_iterate_phdr | ModuleRegistry |
| TLS/canary | GuestThread |
| JNIEnv/JavaVM | GuestJniRuntime |
| maps | GuestAddressSpace |
| clock/monotonic | GuestClock |

### 11.2 不允许的快捷方式

- 只修改 `getpid`，不修改 `/proc`；
- 让 `dladdr` 返回宿主 so 路径；
- Guest code page 映射成 `PROT_EXEC`；
- `JNI_OnLoad` 使用宿主函数指针；
- 通过宿主 `dlsym(RTLD_DEFAULT)` 暴露 libart、libc 或任意 JNI 函数地址；
- 对包名、类名、函数名或调用方写兼容性特判。

## 12. 与现有 VM 的集成

### 12.1 加载链

```text
System.loadLibrary
  -> LibraryLoader
  -> GuestNativeRuntime::Load
     -> ModuleResolver
     -> ElfImage
     -> Relocations
     -> init_array
     -> JNI_OnLoad (Guest CPU)
```

`NativeManager` 作为 JNI 适配层，设备实现由 Guest Native VM backend 提供；
宿主执行的 `LoadNativeLibrary` 只供宿主 JNI ABI 单元测试。

### 12.2 native 调用

```text
InvokeMethod(native)
  -> NativeBinding guest_pc
  -> GuestNativeRuntime::Call
  -> CpuVm::Call(guest_pc, args)
  -> convert Guest return
```

JNI 回调 Java 时：

```text
Guest JNI Env thunk
  -> GuestJniRuntime
  -> VM ClassLinker/InvokeMethod
  -> return Guest token
```

### 12.3 GC

- Guest native object 引用通过 JNI global/local ref 成为 root；
- Native CPU heap 不直接引用 Java ObjHeader，必须使用 handle；
- Guest native memory 不参与 Java GC；
- GC 可在 native call 边界暂停 CPU VM；
- `.so` 中保存的 jobject 必须按 JNI global ref 语义保活。

## 13. 推荐目录

```text
app/src/main/cpp/nativevm/
  address_space.h/.cc
  elf_image.h/.cc
  module_registry.h/.cc
  module_resolver.h/.cc
  relocator_a64.h/.cc
  cpu_a64.h/.cc
  cpu_ir.h/.cc
  thread_state.h/.cc
  jni_runtime.h/.cc
  jni_proxy_table.h/.cc
  syscall_dispatcher.h/.cc
  bionic_shim.h/.cc
  runtime_service.h/.cc
  signal_trap.h/.cc
  translation_cache.h/.cc
  process_domain.h/.cc
```

测试：

```text
app/src/main/cpp/tests/nativevm/
  a64_decode_smoke.cc
  a64_extended_smoke.cc
  a64_payload_smoke.cc
  fixture_load_smoke.cc

tools/nativevm_tests.sh
```

## 14. 分阶段实施

当前状态：

| 阶段 | 状态 |
| --- | --- |
| N0 边界与骨架 | ✅ |
| N1 ELF + AArch64 最小执行 | ✅ |
| N2 JNI_OnLoad + target fixture | ✅ |
| N3 Bionic/OS ABI | 🟡 target 所需子集 |
| N4 C++/异常 | ⏳ |
| N5 JIT/SMC | 🟡 解释器 SMC 完成；JIT 未实现 |
| N6 多进程/真实商业 APK 矩阵 | ⏳ |

### N0：边界与骨架（已完成）

1. 新增 `nativevm` 模块和 Session-owned `GuestNativeRuntime`；
2. 把旧 `NativeManager` 抽象成 `GuestLibraryBackend`；
3. 增加静态合规测试，拒绝 Guest loader 调用宿主 `dlopen/dlsym`；
4. 旧行为保留在明确的 compatibility backend，不可与新 backend 混用。

通过条件：新 backend 能拒绝加载、能报告 Guest PC，且不执行宿主 Guest 函数。

### N1：ELF + AArch64 最小执行（已完成）

1. 解析 AArch64 ET_DYN；
2. 装载 PT_LOAD、动态表和 RELATIVE relocation；
3. 支持 payload 所需整数、分支、load/store；
4. 通过自研 CPU 调用 `PayloadInitialize`、`hp_mix_7f`、`hp_alive_7f`；
5. Guest code 页保持不可执行。

通过条件：不调用宿主 `dlopen`，payload 结果与真机一致。

### N2：JNI_OnLoad + fixture（已完成）

1. Guest JNIEnv/JavaVM thunk table；
2. JNI_OnLoad、dladdr、RegisterNatives；
3. Java native 方法进入 Guest PC；
4. Guest local/global ref、异常、字符串/byte array；
5. 运行现有 hardened fixture 的 a-g 方法。

通过条件：Guest native/JNI fixture 结果由 Native VM 产生；宿主执行路径关闭后仍通过。

### N3：Bionic/OS ABI（target 子集已接入）

1. fd/open/read/write/socket/pipe；
2. getpid/gettid/uid、虚拟 `/proc`；
3. malloc/free/posix_memalign；
4. pthread/TLS/futex/once；
5. auxv、dl_iterate_phdr、dladdr；
6. 至少覆盖当前 fixture 的 undefined-symbol 集合。

通过条件：fixture 和基础第三方 SDK 不依赖宿主 Guest 执行。

### N4：C++ 与异常

1. libc++ Guest runtime；
2. stack unwinding；
3. C++ exception；
4. signal handler/backtrace；
5. TLS destructor。

通过条件：带异常和静态 C++ 的标准 native SDK 可执行。

### N5：JIT / 自修改

1. IR 和 block cache；
2. SMC invalidation；
3. `mprotect`/cache maintenance；
4. 性能门槛；
5. API/ELF 热更新边界。

通过条件：解释器与 JIT 结果逐指令/逐 API 一致，SMC 测试通过。

### N6：进程与设备

1. Guest ProcessDomain 多进程；
2. Android Process/Service/Binder；
3. GLES/Media/Audio/Sensor API bridge；
4. 进程死亡和 Binder death；
5. 真实第三方 APK 的 native 库矩阵。

## 15. 测试与验收

### 15.1 静态合规

- Guest loader 源码不得包含 `::dlopen`、`::dlsym`、`dlclose`；
- `NativeBinding` 只能保存 GuestPc/token，不保存宿主函数指针；
- Guest image mapping 不含 `PROT_EXEC`；
- JNIEnv table 不包含宿主 C++ 指针；
- syscall dispatcher 是 Guest `svc`/libc shim 的必经路径。

### 15.2 Host 测试

| 测试 | 断言 |
| --- | --- |
| ELF header/segment | 非法边界拒绝，合法 image 可映射 |
| relocation | RELATIVE/GLOB_DAT/JUMP_SLOT 结果正确 |
| 指令测试 | 寄存器、flags、内存边界逐项验证 |
| payload | `hp_mix_7f(11)=?`、alive、constructor 副作用 |
| JNI | JNI_OnLoad、native 注册、callback、异常 |
| syscall | getpid/uid/mmap/open/read/close |
| SMC | 写 code 后 translation 失效 |
| session | 多 Session 无 module/VM 状态串扰 |

### 15.3 Device 测试

1. target-app `libhardened_payload.so`；
2. target-app `libhardened_fixture.so`；
3. 不包含宿主 `dlopen` 的 log/调用证据；
4. `uiautomator`/设备报告来自 guest native 结果；
5. 真实 APK 的 native 库按 ABI/依赖/指令覆盖矩阵逐步纳入。

### 15.4 当前实测结果

```text
tools/nativevm_tests.sh                         ALL PASS
Guest ELF loader / relocation                   PASS
Guest code mapping executable                   false
init_array                                      PASS
hp_alive_7f()                                   1
hp_mix_7f(11)                                   204
fixture JNI_OnLoad                              JNI_VERSION_1_6
fixture a(7) / c()                              PASS
Guest native/JNI fixture                       22 项通过
MCP imported APK / firstFrame.present           PASS
UI / animation / Path / host Skia               PASS
```

设备日志确认 payload 与 fixture 均走 `guest native VM`。

## 16. 完成标准

Native VM 完成必须同时满足：

1. AArch64 Guest `.so` 由自研 ELF loader 装载；
2. Guest 原始 PC 只进入自研 CPU；
3. Guest JNIEnv/JavaVM/RegisterNatives 全部自管；
4. 当前 hardened fixture a-g 在关闭宿主路径后通过；
5. Guest code mapping 可证明不可执行；
6. Guest PID/UID、TLS、dladdr 和 `/proc` 视图一致；
7. Session 卸载无 Guest VA/JNI/FD 泄漏；
8. 解释器未识别指令产生明确 Guest 错误，不进入 host fallback；
9. DEX VM、UI bridge、Service 和独立 APK 回归不退化；
10. debug/release、host/device、ASAN/hygiene 通过。

## 17. 风险与不做事项

### 风险

- 任意第三方 `.so` 可能包含未覆盖的指令、异常、信号和线程语义；
- libc++ 静态代码会显著扩大指令覆盖；
- 自研 JNIEnv 的 ABI 错误会直接崩溃 Guest native；
- `dladdr`/maps/PID 不一致会造成 Android 多观察面语义冲突；
- JIT 和 SMC 的性能/正确性冲突；
- 多进程与 Android Binder/AMS 语义是另一个大阶段。

### 当前不做

- 不使用宿主 `dlopen` 执行 Guest `.so`；
- 不把同一 AArch64 指令直接复制到宿主执行；
- 不承诺未测试的 x86_64 ABI、库和运行时边界自动兼容；
- 不承诺所有 Android 平台 libGLES/MediaCodec 都能作为 Guest ELF 执行；
- 不通过包名、类名或函数名字符串增加样本特判。

当前以 AArch64、现有 payload/fixture 和显式 RuntimeService 为范围，后续按
instruction census、undefined symbol census 和设备 APK 矩阵扩展。

