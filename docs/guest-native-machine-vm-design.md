# Guest Native Machine VM 主实施计划

> 状态：独立测试 APK 的设备路径已闭环；Guest DEX、AArch64 ELF/CPU/JNI 进入
> 自研运行时，x86_64 Android 构建使用同 ABI native backend；已删除解释器全局
> Hook。
> 日期：2026-12-06
> 当前实施与回归矩阵：[current-status.md](current-status.md)
> 下一阶段完整平台实施：[nativevm-full-runtime-implementation.md](nativevm-full-runtime-implementation.md)
> Guest Native / Bionic 实际缺口：[guest-native-bionic-gap-checklist.md](guest-native-bionic-gap-checklist.md)
> 详细技术规格：[guest-native-machine-vm-reference.md](guest-native-machine-vm-reference.md)  
> 目标：Guest DEX 由自研 DEX VM 执行；arm64 Guest ELF 由自研 Native Machine
> 装载并执行；x86_64 构建选择 APK 内同 ABI ELF 并进入 Android native backend。
> 不做 arm64 ↔ x86_64 跨 ABI 回退。
> 2026-12-06 设备状态：完整 `nativeHookProbe` 已通过。原 `memmove` 根因是
> A64 pre/post-index 基址写回缺失，后续为 `statvfs` ABI 尺寸越界和
> `__fread_chk` 参数顺序错误；均已修复。完整 A64 ISA、JIT、商业 APK 矩阵仍未完成。

## 0. 当前代码基线

独立测试 APK 的设备路径已经闭环：`System.loadLibrary` 按设备 ABI 提取 APK
内 `.so`。arm64 产物进入 Guest ELF loader/AArch64 CPU；x86_64 产物进入同 ABI
Android native backend。两条路径都使用 VM 的 JNIEnvExt/JavaVMExt 完成
`JNI_OnLoad` 和 `RegisterNatives`。

| 位置 | 当前事实 |
| --- | --- |
| `core/vm_types.h::VMethod` | Guest native 入口以 `guest_native_pc` 和 module generation 保存 |
| `jni/native_manager` | arm64 进入 `LoadGuestNativeLibrary`；x86_64 进入同 ABI backend；无跨 ABI 回退 |
| `jni/guest_native_jni_runtime` | Guest JNIEnv/JavaVM、`JNI_OnLoad`、`RegisterNatives` 和方法调用 |
| `nativevm/` | Guest VA、AArch64 ELF、CPU、libc/JNI thunk 与模块图 |
| Native bridge/loader | 按设备 ABI 选择 APK `.so` 并进入对应 backend |
| DEX VM/JNI/UI/Service | 复用 Guest 对象、ClassLinker、UI bridge 和 capability bridge |

当前仓库已有自己的 DEX 解释器、JNI handle table、ClassLinker 和 Guest object
模型，这些是 Native VM 的优势。arm64 路径复用 Guest 对象和 JNI 语义；x86_64
路径复用同一 JNI 表面，但不进行跨 ABI 执行。`target` fixture、`JNI_OnLoad` 和
`RegisterNatives` 已验证；更完整的 Bionic/JNI 边界仍以缺口清单为准。

### 0.1 保证分级

| 级别 | 保证 | 验收方式 |
| --- | --- | --- |
| G1 | Guest `.so` 不经宿主 linker/ART 执行 | 符号、调用栈、mapping、sentinel 测试 |
| G2 | Guest Java/native/syscall/`/proc` 看到同一环境 | 多观察面一致性矩阵 |
| G3 | 代表性第三方 APK 矩阵按 Android 语义运行 | 业务调用、冷启动、重启回归 |
| G4 | 任意未知 APK 行为都兼容 | 不作虚假承诺 |

G1 是本路线相对 NestSpace 的结构性改进；G2 的完整度决定 Android ABI 和
Framework 兼容性；G3 必须按 APK/ABI/native 能力矩阵验收；G4 不能由用户态
虚拟机单方面保证。

## 1. 架构决定

采用完整虚拟机路线：

```text
Guest APK
  ├─ DEX -> 自研 DEX 解释器
  └─ ELF -> 自研 ELF Loader
              |
              v
         自研 AArch64 CPU
              |
              +---- Guest JNI Runtime
              +---- Guest Linux/Android ABI
              +---- RuntimeService
```

本项目不再把 Java Hook 作为 Guest 执行边界。只要 Guest `.so` 仍在宿主 ART
进程里由宿主 linker 或 CPU 执行，native 就可以通过直接 syscall、`/proc`、
JNIEnv、Binder、TLS、maps 或自身 Mini VM 绕过 Java 层状态。

### 1.1 强制不变量

1. Guest `.so` 不调用宿主 `dlopen/dlsym` 装载。
2. Guest ELF 原始代码页不映射为 `PROT_EXEC`。
3. `JNI_OnLoad`、`RegisterNatives`、`Java_*` 入口均保存为 Guest PC。
4. `JNIEnv`、`JavaVM` 和 JNI 函数表由本项目实现。
5. Guest `svc` 和 libc shim 进入统一 SyscallDispatcher。
6. 宿主能力只能通过显式 RuntimeService 访问，不暴露任意宿主函数地址。
7. Native VM 状态 per-session/per-process 持有，不使用跨 VM 的 static registry。
8. 未识别指令、未实现 syscall、未支持 ABI 必须明确失败，不自动回退宿主执行。

### 1.2 允许的宿主交互

- 宿主内核提供内存、FD、socket、futex 等底层能力；
- 本项目自己的 RuntimeService 提供 GLES、Media、Audio、Sensor 等设备能力；
- 宿主 CPU 执行本项目自己的解释器、JIT 和 RuntimeService；
- 运行时可在受控 ABI 下调用宿主 libc 实现系统服务。

禁止的是把 Guest `.so` 交给宿主动态链接器，或把 Guest 原始 PC 交给宿主执行。

### 1.3 Hook 策略

完整 VM 路线下，Guest DEX、ELF、JNI 和 native 方法派发不再需要 Hook：

| 边界 | 是否需要 Hook | 当前实现 |
| --- | --- | --- |
| Guest DEX 执行 | 否 | 自研 ClassLinker + 解释器直接执行 |
| Guest ELF / `.so` | 否 | 自研 ELF loader + AArch64 CPU |
| `JNI_OnLoad` / `RegisterNatives` | 否 | 保存 Guest PC，经 Guest JNI 表派发 |
| Guest Android Framework 语义 | 否 | runtime-libs、builtins 和 RuntimeService |
| Host UI 物化与输入回灌 | 否 | 显式 UI bridge 协议 |
| TLS、字体、通知、弹层、传感器等 | 否 | 显式 capability bridge |
| Host JNI ABI 单元测试 | 仅测试 | 不作为设备 Guest native 后端，不回退到 APK 加载路径 |

这里的 UI bridge 和 capability bridge 是**显式 ABI 边界**，不是对宿主 ART
方法、GOT/PLT 或 native 指令做运行时篡改。内部解释器到 JNI 的调用也不再注册
进程级 Hook，而由每个 `VMState` 持有自己的 native method dispatcher。

因此依赖以下手段的旧代码不再保留：

- Java 方法替换或 ArtMethod 改写；
- GOT/PLT、inline hook、syscall gateway 注入；
- Hook 宿主 linker 以执行 Guest `.so`；
- 用 Hook 补齐 native/JNI/进程身份事实。

只有未来选择“在宿主 ART 内运行第三方应用”这一不同产品路线时，才可能需要
Hook；那不属于当前 Guest Native Machine 的执行模型。

## 2. NestSpace 失败复盘

NestSpace 的经验决定本方案不能采用“先运行，再逐步补 Hook”的路线。

### 2.1 应用级容器无法提供进程级事实

NestSpace 运行在宿主 ART 进程内，Java、PackageManager 和部分 native 视图可以
伪装，但真实 UID、SELinux、Binder caller、namespace 和系统服务身份仍属于宿主。
普通免 Root APK 无法改变这些内核事实。

### 2.2 应用可能在 native 层嵌入自己的运行时

部分 APK 会在 native 层建立自己的类表、方法表、字段表、引用表、虚拟 PC 和
指令处理器。项目不专门理解这些私有结构，而是让 Guest Java、JNI、ELF、
syscall 和 Framework 保持一致的 Android 语义。

NestSpace 最终观察到：

- 直装与容器的运行期机器码一致；
- 方法头、代码项和操作码表一致；
- 但两边进入不同的 Mini VM 指令处理器；
- 后续出现非法虚拟寄存器索引和 `SIGSEGV`。

这说明只补 DEX、JNI 字段和 Activity 生命周期无法恢复这条执行链。

### 2.3 Hook 时序无法提供完整进程语义

- syscall gateway 安装过早：应用可以观察到额外 seccomp/filter；
- gateway 安装过晚：native runtime 已经读取并缓存了不一致的进程状态。

完整 VM 的优势是环境从第一条 Guest 指令开始就存在，而不是等 Application
启动后再修改。

### 2.4 Hook 覆盖无法形成证明

GOT/PLT Hook 无法保证覆盖：

- 内联 `svc`；
- 直接 Binder ioctl；
- 目标自建线程和 native 子进程；
- 后续动态加载模块；
- 静态缓存和应用自建运行期表。

每修一个接口就暴露下一个接口，不能形成“宿主不可观察 Guest”的结构性保证。

### 2.5 单个探针通过不等于整体语义一致

NestSpace 的 UID、syscall、`/proc`、maps、pthread 和 property 探针可以全部
通过，但仍可能缺少其它 Android 行为。测试探针只能覆盖已知观察面，不能代表
完整 Framework/ABI。

### 2.6 硬件和远程边界仍需单独声明

完整 VM 可以控制 Guest 用户态世界，但不能凭空创造：

- TEE/StrongBox 私钥；
- 硬件证明链；
- 厂商设备证书；
- 真实 SIM/特权系统服务权限；
- 服务器侧历史风险与账号状态。

这些必须作为 capability 边界单独处理，不能伪装成已支持。

## 3. 目标架构

```text
Guest Java VM
     |
NativeInvoker
     |
     v
GuestNativeRuntime
  ├─ GuestProcessDomain
  │   ├─ GuestAddressSpace
  │   ├─ GuestThread/TLS
  │   └─ GuestModuleRegistry
  ├─ AArch64Cpu
  │   ├─ Interpreter
  │   └─ optional JIT/TranslationCache
  ├─ GuestJniRuntime
  ├─ SyscallDispatcher
  └─ RuntimeService
```

### 3.1 模块边界

| 模块 | 单一职责 |
| --- | --- |
| `nativevm/address_space` | Guest VA、权限、读写校验、代码写监测 |
| `nativevm/elf_image` | ELF、LOAD、DYNAMIC、TLS、init/fini |
| `nativevm/module_registry` | 依赖图、Guest symbol、`dl*` 语义 |
| `nativevm/cpu_a64` | AArch64 寄存器、解码、执行 |
| `nativevm/jni_runtime` | JNIEnv/JavaVM、native 注册、引用和异常 |
| `nativevm/syscall_abi` | syscall 入口、虚拟身份、FD |
| `nativevm/bionic_shim` | Guest libc/libm/libdl/liblog/libc++ ABI |
| `nativevm/process_domain` | PID/TID、线程、TLS、进程级状态 |
| `nativevm/translation_cache` | JIT 缓存、generation、SMC 失效 |

### 3.2 Session 所有权

```text
Session
  owns GuestProcessDomain
    owns GuestAddressSpace
    owns GuestNativeRuntime
      owns ModuleRegistry
      owns GuestJniRuntime
      owns SyscallDispatcher
      owns AArch64Cpu
```

Session 结束时统一撤销 JNI global ref、FD、Binder death、翻译缓存、Guest VA
和 CPU 线程状态。

## 4. 核心运行路径

### 4.1 加载

```text
System.loadLibrary
  -> LibraryLoader
  -> GuestNativeRuntime.Load
  -> resolve Guest dependencies
  -> map Guest ELF
  -> apply relocations
  -> run init_array
  -> call JNI_OnLoad on Guest CPU
```

### 4.2 native 方法

```text
Java native method
  -> NativeBinding.guest_pc
  -> AArch64Cpu.Call
  -> Guest instructions
  -> return ABI conversion
```

`NativeBinding` 的权威字段必须是 Guest PC；宿主 `void*` 只能存在于旧兼容后端。

### 4.3 JNI 回调 Java

```text
Guest JNIEnv thunk
  -> GuestJniRuntime
  -> DEX VM ClassLinker/InvokeMethod
  -> Guest handle
  -> Guest CPU return
```

### 4.4 syscall

```text
Guest libc shim or SVC
  -> SyscallDispatcher
  -> virtualize identity/path/memory
  -> RuntimeService or host kernel
  -> translate result
```

## 5. 第一阶段范围

当前范围承诺 AArch64 Guest VM 和 x86_64 同 ABI backend 上的现有 fixture，
不承诺所有商业 APK。

| 能力 | 当前范围 |
| --- | --- |
| ABI | arm64-v8a Guest VM；x86_64 同 ABI Android backend |
| ELF | ET_DYN、PT_LOAD、RELATIVE/GLOB_DAT/JUMP_SLOT/ABS64 |
| CPU | 核心整数、分支、load/store、常用 SIMD/atomic |
| JNI | JNI_OnLoad、RegisterNatives、当前 fixture a-g 所需 API |
| libc | fixture 的 undefined symbol 集合 |
| 线程 | 单 Guest 主线程优先，随后补 pthread/TLS |
| 进程 | 单 Guest ProcessDomain |
| JIT | 解释器通过后再实现 |
| 平台 | 文件、日志、JNI、基础网络；GPU/Media 后续 |

### 5.1 不做的兼容捷径

- 不按目标包名、类名、哈希或来源写分支；
- 不固定 patch native 偏移；
- 不把 OOB 读取归零；
- 不用字段猜填或异常吞噬推进；
- 不允许“Native VM 失败后自动回退宿主 dlopen”；
- 不把首次页面出现作为验收。

### 5.2 二进制契约

当前测试 APK 同时包含 arm64-v8a 和 x86_64。当前 Guest Native VM 取 arm64-v8a：

```text
lib/arm64-v8a/libhardened_payload.so
lib/arm64-v8a/libhardened_fixture.so
```

测试输入直接从构建出的 target APK 读取，不从宿主安装目录或宿主 linker 获取：

```bash
./gradlew :target-app:assembleDebug
TARGET_APK=target-app/build/outputs/apk/debug/target-app-debug.apk
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_payload.so \
  > /tmp/libhardened_payload.so
unzip -p "$TARGET_APK" lib/arm64-v8a/libhardened_fixture.so \
  > /tmp/libhardened_fixture.so
```

测试报告同时记录 APK SHA-256、两个 ELF SHA-256、ABI 和构建 commit，避免测试
对象漂移。

#### Payload

`libhardened_payload.so` 是第一个 Native VM 校验样本：

- ELF64 little-endian AArch64 ET_DYN；
- NEEDED：`libdl.so`、`libm.so`、`libc.so`；
- 一个 `.init_array`；
- 导出 `PayloadInitialize`、`hp_mix_7f`、`hp_alive_7f`；
- 不需要 JNI。

当前实现期望：

```text
PayloadInitialize writes 0x517a30bc at image+0x4950
hp_alive_7f() == 1
hp_mix_7f(11) == 204
```

#### Hardened fixture

`libhardened_fixture.so` 是第二个样本：

- NEEDED：payload、liblog、libdl、libm、libc；
- 有 `.init_array`、`JNI_OnLoad`、`RegisterNatives`；
- 使用 `dladdr`、`getpid`、`fopen/fgets/strtol/fclose`；
- 使用 Guest TLS/canary、JNIEnv、JNI byte array、ThrowNew 和 Java callback；
- 导出 `a-g` 的 JNI 入口与 `register`。

现有 Java 测试方法：

```text
probeMixed       -> 581
probeDecrypted   -> 582
probeSelfIntegrity -> 583
probeArray       -> 584
probeThrow       -> 585
probeIntegrity   -> 586
probeCallback    -> 587
```

Native VM 的最终目标是这七个结果由 Guest CPU/JNI 执行产生，而不是宿主
`dlopen` 产生。

### 5.3 A64 指令范围

优先覆盖 payload：

- ADR/ADRP、MOVZ/MOVK；
- ADD/SUB/EOR；
- LDR/STR；
- B；
- RET。

第二优先覆盖 fixture 的公共入口：

- CMP/CMN/CCMP、B.cond、CBZ/CBNZ、TBZ/TBNZ；
- LDP/STP、load/store pre/post-index、byte/half/word；
- CSET/CSEL/CSINC；
- MADD/UDIV/SDIV；
- BL/BLR/BR；
- `MRS TPIDR_EL0`、`SVC`、barrier；
- 当前 fixture 实际使用的 NEON store/zero/load 子集。

每次新增指令必须由 `a64_decode_smoke` 覆盖寄存器、NZCV、内存边界和 PC 推进。

## 6. 实施阶段与门槛

### P0：边界、模块和合规检查

交付：

- 新建 `nativevm` CMake target；
- `GuestNativeRuntime` 挂到 Session；
- `GuestLibraryBackend` 接口；
- compliance test 检查 Guest loader 不包含宿主 `dlopen/dlsym`；
- Old backend 只能显式选择，且标记 `host-execution`。

文件级任务：

```text
app/src/main/cpp/CMakeLists.txt
  + dexvm_nativevm static target

app/src/main/cpp/nativevm/
  guest_native_runtime.h/.cc
  guest_library_backend.h
  guest_native_errors.h

app/src/main/cpp/jni/native_manager.h/.cc
  Load/Resolve/Call 通过 backend 接口

app/src/main/cpp/tests/core/nativevm_compliance_smoke.cc
tools/nativevm_tests.sh
```

接口草案：

```cpp
struct GuestPc {
  uint32_t module_generation;
  uint64_t address;
};

struct GuestNativeBinding {
  GuestPc entry;
  std::string descriptor;
};

class GuestLibraryBackend {
 public:
  virtual bool Load(const std::string& path, std::string* error) = 0;
  virtual bool Resolve(const std::string& symbol, GuestPc* out) = 0;
  virtual bool Call(const GuestNativeBinding& binding, JNIEnvExt* env,
                    ObjHeader* self, const Value* args, size_t argc,
                    Value* result, std::string* error) = 0;
  virtual void Unload(const std::string& path) = 0;
};
```

`HostArtLibraryBackend` 只能在显式 legacy 配置中注册。Strict mode 如果 backend
未安装，必须返回结构化 `nativevm.backend_unavailable`，不能自动选择宿主 backend。

通过：

- 新 backend 可以拒绝加载并输出结构化原因；
- 静态检查证明新路径没有宿主 Guest-SO loader；
- 现有 DEX/UI/Service 构建不回归。

停止条件：

- 任何新路径仍需要依赖宿主 `dlsym` 执行 Guest 函数，停止，不进入 P1。

### P1：Guest ELF + AArch64 payload（已完成）

交付：

- ELF64 AArch64 parser；
- Guest address space；
- PT_LOAD/RELATIVE relocation；
- AArch64 interpreter 基础指令；
- init_array；
- 加载 `libhardened_payload.so`；
- 执行 `PayloadInitialize`、`hp_mix_7f`、`hp_alive_7f`。

通过：

- payload 由自研 CPU 执行；
- constructor 副作用正确；
- `hp_alive_7f() == 1`；
- `hp_mix_7f(11) == 204`；
- Guest code mapping 无 `PROT_EXEC`；
- 测试期间目标 `.so` 未出现在宿主 `dlopen`。

当前实现结果：

```text
tools/nativevm_tests.sh                          PASS
Guest ELF Loader                                 PASS
RELATIVE/GLOB_DAT/JUMP_SLOT/ABS64 relocation      PASS
Guest code mapping executable                    false
init_array                                       PASS
hp_alive_7f()                                    1
hp_mix_7f(11)                                    204
direct dlopen/dlsym import in smoke              none
```

实现文件：

```text
nativevm/guest_address_space.{h,cc}
nativevm/elf_image.{h,cc}
nativevm/a64_cpu.{h,cc}
nativevm/guest_native_runtime.{h,cc}
tests/nativevm/a64_payload_smoke.cc
tools/nativevm_tests.sh
```

当前限制：

- arm64-v8a 使用自研 Guest ELF loader/AArch64 CPU；x86_64 使用同 ABI Android
  native backend；
- Bionic、pthread、TLS 已接入常用面，但不是完整 Bionic；
- 未识别 A64 指令会明确失败，尚不能覆盖任意商业 native；
- Guest JNI 表覆盖 target fixture 所需子集，不是完整 JNI API；
- 非导出 `init_array` 和复杂 SIMD/JIT/SMC 路径仍需继续扩展。

文件级任务：

```text
nativevm/guest_address_space.h/.cc
nativevm/guest_module.h/.cc
nativevm/elf_image.h/.cc
nativevm/relocator_a64.h/.cc
nativevm/cpu_a64.h/.cc
tests/nativevm/elf_loader_smoke.cc
tests/nativevm/a64_decode_smoke.cc
tests/nativevm/a64_extended_smoke.cc
tests/nativevm/a64_payload_smoke.cc
```

建议实现顺序：

1. 解析 ELF header/PT_LOAD，先拒绝所有不支持输入；
2. 建立 Guest VA 区间并复制文件内容；
3. 处理 BSS 和 alignment；
4. 解析 PT_DYNAMIC；
5. 处理 `R_AARCH64_RELATIVE`；
6. 执行 init_array 的最小入口；
7. 实现 payload 所需指令；
8. 调用三个导出并打印 Guest PC。

不在 P1 做：

- 完整 JNIEnv；
- pthread；
- C++ 异常；
- JIT；
- 商业 APK 加载；
- 动态 `dlopen` 的完整 namespace。

最小 C++ 接口：

```cpp
struct GuestModuleId {
  uint32_t value;
};

struct GuestSymbol {
  GuestModuleId module;
  uint64_t address;
  std::string name;
};

class ElfImage {
 public:
  static std::unique_ptr<ElfImage> Load(
      GuestAddressSpace& memory,
      const std::vector<uint8_t>& bytes,
      const std::string& guest_path,
      std::string* error);

  GuestSymbol FindSymbol(const std::string& name) const;
};

class A64Cpu {
 public:
  CallResult Call(uint64_t guest_pc, const std::vector<uint64_t>& args);
};
```

停止条件：

- 需要直接复制同 ISA 指令到宿主任意地址执行；
- 需要通过宿主 `dlsym` 取得 Guest 函数。

### P2：JNI + hardened fixture（已完成）

交付：

- Guest JNIEnv/JavaVM function table；
- `JNI_OnLoad`；
- `RegisterNatives`；
- Guest symbol resolution；
- local/global refs；
- 字符串、byte array、异常；
- fixture `a-g` 全部通过。

已通过：

- JNI 入口全部为 Guest PC；
- fixture 的 JNI callback 可回调 DEX VM；
- `RegisterNatives` 绑定不保存宿主函数指针；
- 关闭宿主 native backend 后 hardened fixture 通过。

设备结果：

```text
libhardened_payload.so   guest native VM ok, no JNI_OnLoad
libhardened_fixture.so   guest native VM ok, JNI_OnLoad version=65542 ok
Guest native/JNI fixture  22 项通过
```

P2 必须新增的真实接口：

```cpp
class GuestJniRuntime {
 public:
  uint64_t CreateJniEnvThunk(JNIEnvExt* host_state);
  bool DispatchThunk(uint64_t table_slot, A64CallFrame* frame);
  jobject EncodeGuestReference(ObjHeader* object);
  ObjHeader* DecodeGuestReference(jobject token);
};
```

Guest 看到的 `JNIEnv*` 是 Guest VA。Guest 加载 function table 中的 thunk 后，
解释器拦截 `BLR/BR` 并进入 `DispatchThunk`。绝不能把 `JNIEnvExt*` 或宿主
C++ 函数地址直接写入 Guest 可见槽位。

`RegisterNatives` 需要把 `JNINativeMethod.fnPtr` 保存为 Guest PC。任何从
`const void*` 到可执行宿主地址的重新解释都必须被禁止。

停止条件：

- JNI 语义依赖宿主 ART 或宿主 JNIEnv；
- 只能通过固定 native 偏移补充应用内部表。

### P3：Bionic / syscall / TLS

交付：

- UID/PID/TID/GID；
- 虚拟 `/proc/self/{status,maps,cmdline}`；
- fd 表、open/read/write/close、stat/readlink；
- malloc/free/realloc；
- pthread key、TLS、once、mutex；
- `dladdr`、`dl_iterate_phdr` 的 Guest module registry；
- property API shim。

通过：

- Java/Process、native、syscall 和 `/proc` 的进程事实一致；
- guest fd 和 host fd 分离；
- TLS/canary 不读取宿主线程状态；
- 未实现 syscall 返回明确 unsupported，不执行宿主 fallback。

### P4：C++ ABI、异常和信号

交付：

- Guest libc++ ABI；
- DWARF/ARM EHABI 栈展开；
- C++ exception；
- Guest signal 和 crash backtrace；
- static/thread-local destructor。

通过：

- 抛异常、catch、finally 和 stack unwind 正常；
- crash report 的 PC/模块/offset 可归因到 Guest image；
- 不调用宿主 Guest signal handler。

### P5：JIT 与自修改代码

交付：

- 自研 IR；
- block cache；
- Guest code write detection；
- `mprotect`、cache maintenance；
- translation generation 失效。

通过：

- interpreter/JIT 结果一致；
- SMC 测试通过；
- JIT 缓存不接收 Guest 直接写入；
- Guest 原始代码页仍不可执行。

### P6：真实应用覆盖

交付：

- 真实 APK native 库矩阵；
- instruction/undefined-symbol census；
- GLES/Media/Audio/Sensor RuntimeService；
- Guest ProcessDomain 和多进程 Service/Binder；
- capability diagnostics。

通过：

- 每个支持 App 有完整 native 启动、业务调用和退出回归；
- 未支持能力明确标注，不静默返回假成功；
- 冷启动、重启、Activity 切换和进程回收稳定。

### 6.1 P0/P1 依赖关系

```text
P0 合规边界
  -> ElfImage
  -> GuestAddressSpace
  -> Relocator
  -> A64 interpreter
  -> payload smoke
  -> P2 JNI
```

禁止跳过 P0 直接接真实 `System.loadLibrary`。否则调试阶段会自然滑回宿主
`dlopen`，最终无法证明行为来自 Native VM。

## 7. 现有代码改造清单

### 7.1 VMethod

当前 `VMethod::jni_native_fn` 只保存宿主地址。建议新增：

```cpp
struct GuestNativeBinding {
  uint32_t module_generation = 0;
  uint64_t guest_pc = 0;
  std::string descriptor;
};

struct VMethod {
  // existing ...
  void* jni_native_fn = nullptr;   // intrinsic / host ABI test only
  uint64_t guest_native_pc = 0;    // Guest ELF entry
  uint32_t guest_native_generation = 0;
};
```

当前 dispatch 路径：

```text
jni_native_fn（能力 intrinsic / host ABI 测试）
  -> native method dispatcher
  -> GuestNativeJniRuntime
  -> guest_native_pc + Guest CPU
  -> Guest JNI / error
```

设备 Guest `.so` 不得把 `guest_native_pc` 填入 `jni_native_fn`，也不得把
宿主函数地址写入 Guest JNI 方法。

### 7.2 NativeManager

`NativeManager` 当前保留两类入口：

- 设备 Guest：`LoadGuestNativeLibrary`、`ResolveGuestNative`、
  `InvokeGuestNative`；
- 宿主 JNI ABI 测试：`LoadNativeLibrary`、`UnloadNativeLibrary`。

设备 contract 只调用 Guest 入口；Guest 失败不回退宿主测试入口。
`RegisterNatives` 在 Guest JNI 表中保存 Guest PC。

### 7.3 Device loader

`DeviceLibraryLoader` 已删除以下宿主语义：

- `dlopen(RTLD_NOW | RTLD_GLOBAL)`
- `dlsym`
- 宿主 linker namespace
- 将 Guest 函数指针直接传给 native trampoline

保留：

- APK 内 `lib/<abi>` 枚举
- 错误报告
- JNI_OnLoad 结果记录

APK 内 `DT_NEEDED` 自动 Guest 依赖图加载尚未实现；当前 target 通过显式
payload -> fixture 加载顺序建立模块图。

### 7.4 测试夹具

当前测试通过独立 APK 导入，不增加宿主编译期专用入口：

```text
tools/nativevm_tests.sh
  extract payload/fixture from built target APK
  run elf_loader_smoke
  run a64_decode_smoke
  run a64_payload_smoke
  run jni_native_smoke
```

`DeviceLibraryLoader` 已直接指向 Guest Native VM backend。

## 8. 合规证据

P0/P1 每次测试必须产出以下证据：

1. Guest image 的 guest base、size、load bias 和映射权限；
2. Guest code page 的 `PROT_READ|PROT_WRITE`，确认无 `PROT_EXEC`；
3. `NativeBinding.guest_pc` 对应的 module generation；
4. Host `dlopen/dlsym` sentinel 计数为 0；
5. Guest CPU instruction trace 首尾 PC；
6. payload 执行结果；
7. session 清理后 Guest mapping 和 module registry 计数为 0。

建议在测试构建中把 `dlopen`/`dlsym` 包装为失败 sentinel：

```text
--wrap=dlopen
--wrap=dlsym
```

这能捕获间接调用，因为只扫描源码无法证明第三方 helper 没有 loader 依赖。
设备构建还需要检查 Guest module 不出现于宿主 `dl_iterate_phdr`。

### 8.1 每次 Native VM smoke 的报告字段

```text
commit
host_abi
target_apk_sha256
payload_sha256
fixture_sha256
guest_module
guest_base
guest_size
load_bias
segment_permissions
init_array_count
jni_onload_result
host_dlopen_count (must be 0)
host_dlsym_count (must be 0)
first_guest_pc
last_guest_pc
return_values
error_code
```

任一字段缺失都不能标记该阶段 PASS。

## 9. 测试设计

### 9.1 合规测试

```text
test:
  no guest dlopen
  no guest dlsym
  no guest code PROT_EXEC
  no host pointer in NativeBinding
  no host pointer in JNIEnv table
  all guest svc paths enter SyscallDispatcher
```

### 9.2 ELF/CPU 测试

- ELF header、PT_LOAD、BSS、alignment；
- RELATIVE/GLOB_DAT/JUMP_SLOT/ABS64；
- init/fini order；
- integer/flags/load-store/branch；
- memory boundary/guard page；
- unsupported instruction -> Guest SIGILL；
- code write -> generation invalidation。

### 9.3 JNI 测试

- JNI_OnLoad version；
- RegisterNatives；
- direct `Java_*` symbol；
- static/instance native call；
- jobject/jclass/string/byte array；
- callback/exception/global ref；
- stale handle and session generation。

### 9.4 环境一致性测试

| 事实 | 观察面 |
| --- | --- |
| PID/TID/UID | Java、native、syscall、`/proc` |
| module/base | dladdr、dl_iterate_phdr、maps |
| TLS | pthread、canary、errno |
| path | open/stat/readlink |
| fd | syscall、readlink、`/proc/self/fd` |
| JNI identity | Guest JNIEnv、JavaVM、ClassLoader |

### 9.5 Device 验收

```text
payload-only
  -> hardened_fixture
  -> Guest native/JNI fixture
  -> 页面交互与动画回归
  -> 真实商业 APK
```

每一层必须同时满足：

- 目标 native 函数确实进入自研 CPU；
- 没有宿主 Guest `.so` 执行；
- 结果与直装对照；
- 不是只显示首屏。

## 10. NestSpace 经验的落地约束

| NestSpace 问题 | 本项目约束 |
| --- | --- |
| 宿主进程内运行目标 | Guest ProcessDomain 自管地址空间/身份 |
| Java Hook 补 native 事实 | Guest syscall/JNI 从源头生成 |
| Hook 覆盖无边界 | Native VM 一次定义完整执行边界 |
| seccomp 早晚都失败 | VM 不额外安装宿主 seccomp 伪装 |
| ptrace/Frida 改变行为 | 使用自管 CPU trace 和 Guest crash record |
| 修一个接口暴露下一个 | 以能力矩阵而非单探针验收 |
| 字段/偏移补丁链 | unsupported 明确失败 |
| 首屏截图假成功 | 要求业务调用、重启和一致性通过 |

## 11. 能力分级

| 级别 | 能力 | 承诺 |
| --- | --- | --- |
| N0 | Guest ELF + A64 + JNI + syscall | 结构隔离 |
| N1 | Bionic/C++/pthread/TLS | 通用 native SDK |
| N2 | GLES/Media/Audio/Sensor RuntimeService | 设备能力 |
| N3 | Guest ProcessDomain/Service/Binder | 多进程语义 |
| N4 | TEE/硬件 attestation/特权系统服务 | 依赖真实设备或平台，默认 unsupported |

N0/N1 是本项目必须完成的核心；N2/N3 按 APK 矩阵扩展；N4 不得用伪造值宣称支持。

## 12. 当前进度与下一步

P1/P2 的常用路径均已落地，但不等于完整平台：

1. `dexvm_nativevm` 支持 Guest VA、AArch64 ELF 和 CPU 解释执行；
2. target APK 从 APK 内提取 payload/fixture，并由 Guest loader 加载；
3. Guest JNIEnv/JavaVM、`JNI_OnLoad`、`RegisterNatives`、异常和回调已接通；
4. 设备路径不再 `dlopen(RTLD_GLOBAL)`，失败不切回宿主 native backend；
5. 解释器全局 Hook 已删除，native method dispatcher 归 `VMState` 所有；
6. 独立测试 APK 在当前 arm64 API 36 可见模拟器通过 MCP 导入、首帧、
   UI/动画/Skia 和 Guest native/JNI fixture 回归；`HookProbeActivity` 的
   native 综合探针已通过，剩余缺口转为完整 ISA/JIT、VFS/namespace 和平台库矩阵。

下一阶段：

1. 扩展 A64/SIMD/atomic/SMC 和完整 Bionic/pthread/TLS；
2. 实现 Guest module 的 APK 内 DT_NEEDED 自动解析与加载；
3. 扩大 JNI 函数表，覆盖真实商业库；
4. 用未修改的第三方 APK、不同 ABI 和冷启动矩阵继续验收。

### 12.1 当前硬边界

后续扩展必须持续满足：

- payload 三个 exported function 完全由 Guest CPU 执行；
- 设备 Guest native 路径无宿主 `dlopen/dlsym`；
- Guest code page 非 executable；
- Guest module 不出现在宿主 linker module 列表；
- UI/capability bridge 之外不新增 Hook；
- session 清理后无 Guest VA、JNI ref 或模块状态泄漏。

### 12.2 P1 不通过时的处理

- ELF 解析错误：修 loader，不绕过；
- 未识别指令：明确记录 mnemonic，不 no-op；
- 内存错误：修 GuestAddressSpace，不直接 memcpy 越过边界；
- relocation 错误：修 relocation，不写死地址；
- 需要宿主执行才能通过：停止，回到架构评审。

## 13. 决策与开放问题

### 已决定

- 当前 AArch64；
- 解释器优先，JIT 后置；
- Guest 原始代码不可执行；
- Guest native PC 类型化保存；
- host backend 不可作为 strict fallback；
- 先 payload，后 JNI fixture，最后真实 APK；
- 环境事实由 GuestProcessDomain 统一提供。

### 待下一阶段决定

- Guest VA 是否使用独立保留区还是宿主 mmap 直接地址；
- Guest heap allocator 的回收策略；
- Guest pthread 与现有 GuestTask 的绑定方式；
- JNI handle 在 Guest 侧的 token 编码；
- libc++ 是源码移植、ABI shim 还是 Guest native library；
- 解释器 trace 的默认采样率；
- x86_64 更多 native 边界和 libc/JNI 覆盖。

### 暂不支持

- arm64 设备跨 ABI 执行 x86_64 Guest ELF；
- 真实 TEE/attestation；
- 未实现 Android 系统服务；
- 任意 `fork/exec`；
- C++ EHABI 全量异常；
- 自修改 JIT；
- 商业 APK 全量兼容承诺。

## 14. 完成标准

项目可称为“Guest Native Machine 可用”的最低条件：

1. Guest `.so` 不经宿主 linker/ART；
2. Guest 原始 PC 不直接由宿主 CPU 执行；
3. JNIEnv/JavaVM/RegisterNatives 全部自管；
4. Guest syscall 和环境事实由 VM 产生；
5. payload 与 hardened fixture 通过；
6. 宿主执行路径关闭后测试仍通过；
7. Guest code page 可证明不可执行；
8. 未支持能力明确失败，不静默 fallback；
9. DEX VM、UI Bridge、Service 和独立 APK 回归不退化；
10. 真实 APK 的 native 库按 capability matrix 纳入。

