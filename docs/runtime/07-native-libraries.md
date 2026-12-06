# Guest Native Library

[返回实施手册索引](../runtime-implementation.md)

> 当前实施状态（2026-12-06）：[统一状态入口](../current-status.md)。
> 逐项 Native/Bionic 缺口：[Guest Native / Bionic 缺口清单](../guest-native-bionic-gap-checklist.md)。

[上一部分](06-jni-callbacks.md) · [下一部分](08-binder.md)

> 架构更新（2026-12-06）：arm64 设备从 APK `lib/arm64-v8a` 提取 Guest `.so`，
> 由自研 ELF loader、AArch64 CPU 和 Guest JNI runtime 执行。x86_64 Android
> 构建从 `lib/x86_64` 提取，并交给同 ABI Android native backend；JNI_OnLoad
> 和 RegisterNatives 仍绑定 VM 的 JNIEnvExt/JavaVMExt。不存在跨 ABI 回退。
> 自管 ELF、AArch64 CPU、JNI/syscall 和合规边界见
> [Guest Native Machine VM 主计划](../guest-native-machine-vm-design.md)。
> 完整 ELF/CPU/JNI/ABI 细节见
> [技术规格](../guest-native-machine-vm-reference.md)。

> 本手册为行为规格：实现为全自研 libdexvm.so（不编译 ART），执行语义以
> Android/ART 原生行为为准，本地 ART 源码快照仅作对照。

## 16. Native library

### 16.1 输入

Session 向 Native Manager 传入：

```text
guest nativeLibraryDir
guest native entry -> fd/path/hash
ABI
platform resolver
platform namespace
Guest module table / ELF index
```

### 16.2 加载

当前设备实现：

```text
System.loadLibrary
  -> LibraryLoader
  -> 按设备 ABI 从 APK lib/<abi> 提取到 Guest nativeLibDir
  -> arm64: LoadGuestNativeLibrary
       -> GuestNativeRuntime::Load
       -> ElfImage -> Guest AArch64 CPU
       -> JNI_OnLoad -> RegisterNatives（Guest PC）
  -> x86_64: 同 ABI Android native backend
       -> JNI_OnLoad -> RegisterNatives（VM JNIEnvExt）
```

失败直接返回结构化错误，不调用宿主 loader。当前支持 ET_DYN AArch64、常用
relocation、PT_TLS、IFUNC、RELR、Android packed REL/RELA、init/fini、常用
libc/JNI 子集和解释器 SMC。完整 Bionic、A64 指令、`DT_NEEDED` 自动依赖图、
libc++、JIT 和全部 JNI 边界仍待扩展。

当前 target fixture、`JNI_OnLoad`、`RegisterNatives` 和完整
`nativeHookProbe` 已验证；native 身份、FD、ELF/maps、fork、socket 和 popen
等观察已形成报告。该证据仍不等价于任意加固 APK 的商业矩阵通过。

SharedLibrary 保存：

```text
path
Guest module metadata
weak class_loader
class_loader_allocator
JNI_OnLoad state
guest_native flag
```

当前 Guest native 路径在单 Guest 主执行流上同步执行 `JNI_OnLoad`。JNI_OnLoad 返回
状态写入 SharedLibrary；并发 same-library condition wait 留作后续语义。

### 16.3 RegisterNatives

```text
for each JNINativeMethod:
  require name/signature/functionPtr
  find matching native ArtMethod in class hierarchy
  Guest ELF: resolve functionPtr as Guest PC
  host ABI test / intrinsic: optional Bridge ABI thunk
  ClassLinker::RegisterNative(self, method, native_method)
```

Guest ELF 绑定写入 `VMethod.guest_native_pc` 和 module generation，解释器经
当前 `VMState` 的 native method dispatcher 进入 Guest CPU。不得把 Guest
函数指针转换成宿主任意函数地址。`@CriticalNative` 延迟设置仍按类初始化
状态处理。

### 16.4 ELF 校验

加载前由自研 ELF loader 验证：

```text
EI_MAG
EI_CLASS
EI_DATA
e_machine
e_flags
e_type
PT_LOAD / PT_DYNAMIC
DT_NEEDED
DT_SONAME
DT_RELA / DT_RELASZ / DT_RELAENT
DT_JMPREL / DT_PLTRELSZ / DT_PLTREL
DT_INIT_ARRAY / DT_INIT_ARRAYSZ
```

ABI 选择：

```text
当前设备 -> guest AArch64 ELF（arm64-v8a）
x86_64 设备 -> 同 ABI Android native backend（lib/x86_64）
跨 ABI -> 不支持
```

arm64 Guest 参数按 AAPCS64 在 Guest CPU 和 Guest JNI 表中转换。x86_64 构建
使用 Android x86_64 ABI 并继续绑定 VM 的 JNIEnvExt/JavaVMExt。不会跨 ABI
回退；未支持 machine/relocation/指令时明确失败并记录 path、machine、class
和 expected ABI。

### 16.5 Namespace 和依赖

```text
Guest library namespace
  -> Guest APK lib/<abi>
  -> DT_NEEDED dependencies
  -> Android system libraries
  -> Host platform namespace
```

Native Manager 保存：

```text
library path
namespace id
DT_NEEDED list
dependency refcount
source fd/path/hash
Guest module generation
ClassLoader allocator
```

命名空间搜索顺序由 Guest Session 的 ABI、library path 和 platform resolver
生成。Guest 库的 libc/libm/libdl 等一律解析到 Guest Bionic 版本，不落到
Host platform namespace 的同名库；Host platform namespace 仅暴露桥接库和
无冲突的宿主能力，避免 guest 库与宿主 libc 混用。

当前测试路径按显式 library 加载顺序建立 Guest symbol graph；APK 内
`DT_NEEDED` 的自动依赖图加载仍需扩展。已加载模块的跨库导出会在后续 ELF
relocation 中解析。

### 16.6 ABI 和 JNI invoker

Native method signature 决定 JNI 参数布局：

```text
receiver
primitive/object arguments
JNIEnv*
jclass/jobject
wide registers
floating-point registers
primitive return register
```

JNI signature 只包含 JNI 类型，不包含 C struct。Native library 内部的
struct/HFA 调用由该 library 自身的 native code、编译器和 linker ABI 处理；
Guest Runtime 负责 JNI 边界和动态链接。

以下是 AOSP/ART 的通用 JNI 边界参考。Guest ELF 当前不走宿主 ART quick
stub，而由 `GuestNativeJniRuntime` 把 JNI 参数编码为 Guest A64 寄存器/栈，
再进入 Guest PC：

ART generic JNI trampoline 参考（真实名称 quick generic JNI stub：汇编入口
`art_quick_generic_jni_trampoline` → `artQuickGenericJniTrampoline` →
`GenericJniMethodEnd`）负责：

```text
ArtMethod native entrypoint
  -> clinit check
  -> synchronized method MonitorEnter
  -> prepare JNI ABI arguments
  -> PushLocalReferenceFrame
  -> GuestJniEnv
  -> native function address
  -> return JValue
  -> PopLocalReferences / restore ART native/managed state
```

arm64-v8a 实现中，整数/引用参数使用 GPR，浮点参数使用 FPR，超出寄存区的
参数进入 Guest stack；返回值从 Guest CPU 寄存器解码为 `jvalue`。x86_64 构建
按 Android x86_64 ABI 进入同 ABI native backend。

### 16.7 Native thread

Guest native library 创建 thread 时：

```text
native pthread entry
  -> create GuestTask/native stack
  -> attach to Guest JavaVM
  -> create JNIEnvExt and Java Thread peer
  -> execute native entry
  -> DetachCurrentThread
  -> destroy GuestTask
```

Native thread 进入 Guest Java 前 attach，返回 native 后保留 native context；
退出时清理 JNI local frame、monitor 和 ThreadList entry。

### 16.8 Library unload

```text
class loader weak reference cleared
  -> Guest module unload
  -> find JNI_OnUnload
  -> call JNI_OnUnload(GuestJavaVM, nullptr)
  -> revoke Guest JNI refs / module generation
  -> unmap Guest address ranges
```

当前设备运行时不调用宿主 `dlclose` 卸载 Guest 模块；Guest module 在 unmap 前执行
Guest `JNI_OnUnload`。code-cache invalidation 和 pending-frame 延迟卸载仍在实施
计划中。

