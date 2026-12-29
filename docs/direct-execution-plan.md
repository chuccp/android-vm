# Guest Native 执行后端：从 A64 JIT 迁移到直执行方案

> 状态：方案稿（未实施）  
> 日期：2026-12-28  
> 范围：AArch64 Guest ELF（Guest Native）的执行后端。DEX 解释器、Guest Java
> 对象/GC 模型、Framework 语义不在本方案内。  
> 宿主：AArch64（arm64）；其他宿主不在本方案内。  
> 边界：不要求防范不可信 APK 破坏宿主；Guest Native 按可信输入处理。
> 加固模块只要求能运行，允许保留在 JIT 路径。  
> 相关文档：[Guest Native 运行时实现清单与缺口](native-runtime.md)、
> [框架说明](framework.md)、[Guest 运行时实施文档](runtime-implementation.md)

本文所说的“直执行”，是指 Guest AArch64 `.so` 的机器码在 AArch64 宿主 CPU
上以宿主进程内原生代码的方式执行，不再经过 `A64Cpu` 的解释或块 JIT 翻译。
它不是把 DEX 字节码交给 ART 执行；DEX 侧当前的解释器和对象模型保持不变。

## 0. 结论

1. **目标形态是“宿主直执行优先、JIT/解释器兜底”**。当前宿主按 arm64
   处理，其他宿主不在本方案内。迁移期不立即删除 A64 JIT；待直执行覆盖率
   和稳定性达标后，JIT 可以只保留为不支持特性的兜底，或退出默认路径。
2. 现有仓库已经具备直执行的原型和一整套局部加速设施（见 1.2），但距离
   “所有 Guest Native 默认不再走 JIT”还缺模块级执行模式、JNI 表跳板、
   TLS、系统调用/故障/信号、非局部控制流、GC 与生命周期等能力（见 1.3）。
3. 迁移应按能力分阶段推进：先把“调用约定、装载与保护、导入符号、线程上下文”
   做完整，再补 JNI/TLS，再补系统调用/信号/异常，最后处理并发、GC 与默认
   切换。每一阶段都必须保留可一键回退到 JIT 的路径。
4. **安全隔离不在本方案目标内。** 产品已明确接受直执行后 Host/Guest 不再有
   解释器级访存隔离；不建设独立 Guest 进程、独立 UID、自研 syscall 沙箱或
   Android seccomp 安全层。加固模块不要求直执行，能运行即可；识别到加固/
   自修改/未知特性时整模块回退现有 JIT。系统调用拦截仍然需要，但目的是
   Android/Bionic 语义兼容，不是防恶意代码。

## 1. 现状

### 1.1 当前主路径

```text
System.loadLibrary / dlopen
  -> native_manager
  -> NativeRuntime
  -> ElfImage（装载、重定位、initializer）
  -> A64Cpu
       aarch64 宿主：解释执行 + 热块 JIT（A64 JIT）
  -> JNIEnv / JavaVM / 外部符号
```

- `nativevm/native_runtime.{h,cc}` 和 `nativevm/module_loader.cc` 负责模块、
  符号、JNI shell、外部符号 token 与调用入口。
- `aarch64` 宿主上的 JIT 由
  [a64_cpu_jit.cc](../app/src/main/cpp/nativevm/a64_cpu_jit.cc)、
  [a64_cpu_jit_compile.cc](../app/src/main/cpp/nativevm/a64_cpu_jit_compile.cc)、
  [a64_cpu_jit_run.cc](../app/src/main/cpp/nativevm/a64_cpu_jit_run.cc) 等实现，
  默认按热度编译，代码预算 256 MB（`debug.nestvm.jitbudget` 可调）。
- Java → native、`JNI_OnLoad`、IFUNC resolver 等落到
  `NativeRuntime::CallInternal` / `CallInternalAbi` →
  `A64Cpu::CallTypedNested`；compat 层中的 `qsort`/`bsearch` comparator、
  pthread 回调等直接使用 `A64Cpu::CallNested`。
- 解释器/JIT 的外部调用通过 `HandleExternal` 按 token 分派；访存通过
  `GuestAddressSpace::Read/Write` 校验；块边界会处理取消、Guest 信号、GC
  安全点和故障。

### 1.2 已有的直执行基础

最近两个提交和 `docs/native-runtime.md` 的 3.8 节已经建立了一套“宿主侧
边界试点”，这部分可以直接作为迁移的底座，不应推倒重来：

- **按模块/函数/地址/页的直执行开关**
  （[native_runtime.h](../app/src/main/cpp/nativevm/native_runtime.h)）：
  `EnableDirectNativeModule`、`CallExportDirect`、
  `EnableDirectGuestFunction`、`EnableDirectGuestAddress`、
  `EnableDirectGuestPage`。页启用使用
  `ElfImage::ApplyFinalProtections` /
  `ApplyExecutablePages`，把可执行页快照成同地址匿名 RX；遇到 Android
  SELinux 的 execmod 拒绝时会复制到匿名页。
- **入口跳板与寄存器切换**
  （[a64_cpu.cc](../app/src/main/cpp/nativevm/a64_cpu.cc)）：
  `NestVmDirectGuestCall` 保存宿主 callee-saved/FP 状态，装载 Guest
  寄存器、SP、TP、FPCR/FPSR 后 `blr` 进入直执行函数，返回时把 Guest
  寄存器写回 `A64ThreadContext`。JIT 分派循环遇到已登记入口时也会转入该跳板。
- **外部符号直连**：`EnableDirectGuestImports` 把 Guest PLT stub 改写成
  16 字节宿主跳转；`EnableDirectGuestExternalImports` 为 compat 符号生成
  宿主可执行 stub，经 `NestVmDirectCompatBridge` 回到
  `NativeRuntime::HandleExternal`。纯内存/字符串函数另有直连宿主 libc 的
  白名单。
- **热点函数自动提升**
  （[direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc)）：
  模块加载后解析 PLT 导入；JIT 分派循环采样热点 PC，用 `.eh_frame` FDE
  定位函数，以保守的 AArch64 静态白名单（禁止 trap/svc、未知系统寄存器、
  独占/原子、间接分支、未知外部调用等）验证闭包后逐页启用直执行。
  在 Android 上，该优化器由 `debug.nestvm.autodirect` 控制，未设置时默认
  开启。因此**当前实际形态已经是“JIT 主路径 + 受限直执行混合”**，只是
  直执行入口被严格限制在纯函数闭包内。
- **测试**：
  [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc)、
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)
  覆盖匿名/文件映射、W^X、大量纯计算、JIT 与直执行结果一致、未 opt-in
  拒绝等；已进入 [nativevm_tests.sh](../tools/nativevm_tests.sh)。

### 1.3 从“试点”到“默认全量直执行”的差距

| 维度 | 现状 | 全量直执行要求 |
| --- | --- | --- |
| 执行模式 | 以 JIT 为主，直执行靠逐个地址/页 opt-in 和热点提升 | 模块级执行模式，入口统一解析，JIT 明确作为回退 |
| 调用 ABI | `CallExportDirect` 只支持最多 8 个整数寄存器参数；JNI 路径仍主要经 `A64Cpu::CallTypedNested` | GP/FP/栈参数、可变参数、返回值和嵌套调用的完整 AAPCS64 适配 |
| JNI | `JNIEnv`/`JavaVM` 函数表放的是 token，直执行代码不能把 token 当函数指针调用 | 真实可调用的 JNI 跳板表，支持所有 JNI 槽位、回调重入和异常状态 |
| 外部符号 | 只改写了 PLT 函数导入；数据符号、GOT 间接调用、TLSDESC、IFUNC、弱符号和版本化符号未统一 | 基于重定位表的完整导入模型：函数跳板、数据影子、TLS 符号、解析时机 |
| TLS | Guest 线程 TLS 框架已存在，但直执行入口、动态模块、TLSDESC、每线程 errno/stack guard 尚未作为正式契约验证 | PT_TLS 模块可直执行；TP/TLS 在宿主↔Guest 每次切换可嵌套保存 |
| 系统调用 | 自动提升器的静态扫描拒绝 `svc` 等 trap；显式直执行 API 当前未强制扫描，直执行代码含 `svc` 会真实进入宿主内核 | 对 `svc` 做内核级或代码改写级拦截，复用 `GuestSyscallDispatcher` |
| 故障与信号 | 只有 JIT 生成的块有宿主信号恢复路径；直执行代码缺页/非法指令会变成宿主崩溃 | 识别直执行 PC 范围，把同步故障转为 Guest fault；支持 Guest signal handler 与返回 |
| 异常/非局部跳转 | C++ 异常、`setjmp/longjmp`、`exit` 等仍按 `A64Cpu` 寄存器语义在 compat 层模拟 | Guest unwinder 能处理直执行帧；跨越宿主桥的非局部跳转有明确协议 |
| GC/挂起/取消 | 只在 JIT 块边界和解释器检查点响应 | 直执行线程可被 GC/session suspend/cancel 安全中断或证明其处于 native 安全区 |
| 原子与内存模型 | 静态扫描拒绝独占/原子指令；混合模式下 JIT 的独占监视器依赖 VM 内存 epoch | 明确模块/线程执行域，避免 JIT 软件独占监视器与直执行硬件原子互相失配 |
| 生命周期 | 未处理直执行帧持有期间的 `dlclose`、fork、SMC、原地提升竞争 | 活跃帧引用计数、延迟卸载、fork 后线程状态重建、代码页写保护与失效 |
| 安全隔离 | 非目标；单进程直执行允许 Guest Native 访问宿主 VA | 不做进程/UID/沙箱隔离，保留 JIT 兼容回退；风险由产品接受 |

## 2. 目标架构

### 2.1 调用与执行模型

```text
Java / DEX 解释器
  │  JNI native method
  ▼
NativeRuntime::InvokeGuest(function, typed frame)
  │
  ├─ DirectExecutionPolicy::Resolve(pc)
  │     ├─ 模块 = Direct  ──► NestVmDirectGuestCall ──► Guest AArch64 代码
  │     │                                      ├─ 普通 bl/blr → 同模块直执行函数
  │     │                                      ├─ PLT/GOT → 宿主 stub（只保留受控入口）
  │     │                                      ├─ JNIEnv 表 → JNI 跳板
  │     │                                      ├─ svc/trap → GuestSyscallDispatcher
  │     │                                      └─ 同步故障 → Guest fault/signal
  │     └─ 模块 = JIT    ──► A64Cpu JIT 块 / 解释器
  │
  └─ 每个宿主↔Guest 穿越都有显式 adapter：不直接让 Guest 代码调用宿主 C++
```

核心约束：

1. **边界处以 `A64ThreadContext` 为唯一事实源**。在直执行区间内寄存器可以在
   宿主寄存器中“活”着；每次跨越到宿主（compat、JNI、syscall、fault、GC）
   都必须先快照，返回前恢复。
2. **Guest 到宿主的每次调用都必须经过受控 stub**。不能允许 Guest 直接跳到
   宿主 C++ 函数或直接执行宿主 syscall；宿主也只通过受控入口跳入 Guest。
3. **执行模式按模块声明，按地址解析**。模块级直执行是最终目标；按函数的
   直执行只作为过渡和纯叶函数优化，不能在没有证明的情况下把一个模块拆成
   “半个直执行、半个 JIT”并仍声称原子/异常/信号语义完整。
4. **每次解析都有可记录的失败原因**。不能执行 → 回退 JIT；不能安全回退 →
   不允许进入该模块的直执行模式。

### 2.2 模块状态与回退

建议用显式状态替代目前分散的开关：

| 状态 | 含义 | 现状对应 |
| --- | --- | --- |
| `kJit` | 模块只走 `A64Cpu`/JIT；入口仍可被外部显式直执行 API 指定时拒绝 | 默认模块 |
| `kHot` | 保留 JIT 主路径，只把静态验证通过的纯函数/导入入口提升为直执行 | 当前自动优化器 |
| `kDirect` | 模块的代码页整体按 ELF 权限启用；入口默认直执行，失败回退 JIT | 本方案目标 |
| `kUnavailable` | 模块含当前无法直执行的特性（SMC、加固代码解密、未知 syscall/ISA 等），保持 JIT | 未来引入 |

`NativeRuntime::CallInternal` / `CallInternalAbi` / `CallExportDirect` /
`CallExport`/`JNI_OnLoad`/JNI 回调不应各自判断直执行，应统一走一个
`DirectExecutionPolicy` 解析入口。当前 `a64_cpu_jit_run.cc` 中的入口表检查和
`CallExportDirect` 的宿主函数指针直调只是过渡实现。

最终默认策略：

- 当前宿主固定为 arm64：`kDirect` 优先，`kJit` 回退；不设计其他宿主的
  执行分支。
- 对无法直执行的模块，显式选择 `kJit`，而不是偷偷保持页可执行又走 JIT。
- JIT 代码预算、直执行页和 JIT 代码页分别记账，便于比较内存收益。

### 2.3 运行期改写/加固行为与回退边界

“加固的只要能运行”意味着**加固模块不需要直执行**，现有 JIT/解释器路径就是
它的兜底，而不是迁移要消灭的对象。

但“加固 APK”不是另一种 APK/ELF/ARM64 ABI，APK 的 DEX/资源加固也不直接影响
Guest Native。某个加固 APK 的 native 模块如果代码是静态完整的、没有在运行期
改写代码或绕过常规符号/系统调用路径，它和普通 APK 一样可以直执行。只有
下面这些**运行期行为**才影响直执行：

- `init_array` 解密/改写代码、代码页自修改
  （SMC）、`mprotect`/`__clear_cache` 改代码、动态生成代码、异常 PLT/GOT、
  未知重定位、未知 `svc`/系统指令、反调试/自校验行为等。不得按包名、库名、
  APK hash、versionCode 或签名写特例。
- 加固模块按**模块级**回退：一旦需要 JIT，就整个模块保持 `kJit`，不对它的
  代码页做 PLT/GOT/`svc` 改写，避免破坏加固库的代码完整性检查或解密流程。
- 装载顺序应先保守运行 initializer（现有 JIT 路径），完成后再分析最终代码
  和符号状态；发现代码在初始化期间被改写、存在不可静态覆盖的入口时，标记
  `kJit`。不要为了直执行而修改加固库的初始化顺序。
- 正常运行期间才暴露的 SMC/动态代码/非法指令，至少要有“放弃该模块直执行、
  回退 JIT”的路径；初始实现宁可更保守地选 `kJit`，不追求加固包也直执行。
- `kJit` 模块继续使用现有加载、重定位、initializer、JNI 注册和 syscall
  路径；直执行的接入不得改变加固路径的外部行为。

## 3. 关键设计

### 3.1 装载、页保护与代码修改

**需要改动**：[elf_image.{h,cc}](../app/src/main/cpp/nativevm/elf_image.h)、
[module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc)、
`GuestAddressSpace` 相关实现。

- 装载时完成全部重定位、initializer 需要的 GOT 填充、IFUNC/TLSDESC 解析，
  然后再做最终页保护；直执行模式下最终状态必须是 R/RX/RW，禁止 W+X。
- **执行链接与初始化顺序**：当前 `Load` 在 `run_initializers` 之后才调用
  `RegisterDirectGuestModule`；加固库还可能在 `init_array` 中解密代码/符号，
  随后由 `RefreshSymbolsFromMemory` 重读导出。`kDirect` 必须明确：
  - 全部代码改写（PLT/GOT、JNI 表、syscall 改写）在 initializer 之前还是
    之后完成；
  - initializer 缓存到全局数据、闭包或函数指针表里的导入地址必须已经是
    最终可执行 stub，而不是 JIT token。
  可选策略：initializer 之前生成最终地址并让 initializer 本身走直执行；
  或 initializer 仍走 JIT，但 JIT 视图从加载开始就使用最终 stub 地址
  （需要 JIT 识别 stub），不能只允许“init 后改 PLT”。在 `init_array` 中做
  代码解密或自修改的模块，在 SMC 协议和地址语义统一前优先保持 `kJit`。
  必须有“init_array 缓存导入函数指针”的独立测试。
- 建立模块元数据：PT_LOAD 页表、`.eh_frame` FDE 函数范围、符号导入/导出表、
  TLS segment、代码版本号、直执行状态和活跃帧计数。元数据应由 loader
  统一产出，不能再由优化器反复解析 ELF 文件；`direct_guest_auto.cc` 当前的
  轻量 ELF/PLT 解析可以并入这一层。
- 纯内存导入、PLT stub、JNI 表、syscall 改写等所有会修改代码的操作必须在
  最终 RX 之前完成；若必须运行时改写（热点提升、动态解析），使用
  RW 临时映射 + `__clear_cache`，并且发布新入口表时做并发安全替换。
- **SMC（自修改代码）**：解释器/JIT 依靠 `GuestAddressSpace` 的 memory epoch
  和代码版本处理。直执行代码的普通 store 不会经过 VM 的写路径，也不能写
  已是 RX 的代码页。目标语义应至少覆盖：
  - Guest 通过 `mprotect`/`__clear_cache` 主动改代码：由 compat 处理；
  - Guest 直接向代码页 store：页保护触发 fault，进入 SMC 协议（允许写入、
    标记 code epoch、在下次执行前重建页权限），或明确把该模块标为 `kJit`；
  - 在 SMC 协议完成前，含自修改行为的模块不允许进入 `kDirect`。
- BTI/PAC：如果 Guest ELF 带 GNU property 或实际指令使用 BTI/PAC，需要按
  宿主内核和 libnestvm 自身属性决定是否支持；不能假设宿主的 PAC key/SCS
  状态与 Guest 相同。`A64ThreadContext` 已有 `nzcv/fpcr/fpsr/tpidr*`，需要
  补充 `x18`/SCS、PAC key（若使用）及这些状态的保存恢复测试。
- `dlclose`、`fork()`、进程退出期间的模块生命周期需要活跃直执行帧引用计数
  和延迟释放；不能在还有线程在模块内运行时 unmap。JIT 路径现有的
  `fork` 代码页私有化逻辑需重审：直执行页不需要 memfd 复制，但宿主线程
  TLS/直执行帧状态必须重建。

### 3.2 导入符号、JNI 表与 ABI

这是迁移中工作量最大、也最容易被漏掉的部分，目标是把“符号地址”在直执行
模块中统一成**真实可调用的 AArch64 函数地址**：

- **函数导入**：
  - 纯计算/字符串等确实与 Android ABI 等价的函数可直连宿主实现，但要维护
    显式白名单并验证 errno、对齐、指针/内存语义；不能因为名字相同就直连。
  - 其余导入生成 32 字节级别的宿主 stub，进入 compat 分派；stub 必须保留
    callee-saved、FPCR/FPSR、x18、TP 和 Guest 参数。
  - 直接执行与 JIT 对同一符号的地址语义必须一致。建议最终以模块级模式
    隔离两种符号视图；`kHot` 过渡期对 PLT 入口和函数指针调用要同时登记到
    两套分派入口，并统一测试。
- **数据导入**：`stdin/stdout/stderr`、`environ`、locale 等普通数据符号
  不能“劫持调用”，必须在 Guest 地址空间创建影子对象，并和 compat 路径同步；
  `errno`、`__stack_chk_guard` 等 TLS 数据符号走 3.3 的 TLS 解析。
- **JNI 函数表**：当前 `GuestNativeJniRuntime::InstallFunction` 把 token 写进
  `JNIEnv` 函数表。JNI 规范要求表项是函数指针，直执行代码通过 `blr` 进入
  表项；因此需要生成**每个 JNI 槽位（以及 JavaVM 槽位）可执行的跳板**，
  而不是 token 地址。跳板保存调用参数（x0-x7、v0-v7、栈参数）并进入
  `GuestNativeJniRuntime` 的分发表；返回时恢复 Guest 上下文。应同时覆盖
  `GetEnv` 的 JavaVM vtable、`RegisterNatives`/`UnregisterNatives` 和
  JNI 回调重入。
  `Call*`/`New*` 等 JNI 槽位是可变参数接口，跳板还必须按 jmethodID 对应的
  descriptor 决定 FP/栈参数布局，并从保存的 Guest SP 读取超出寄存器区的
  实参，不能只固定搬 x0-x7。
- **泛化的调用 ABI**：当前 `CallExportDirect` 只支持 0..8 个整数参数；
  JNI native 与 `CallInternalAbi` 已有 GP/FP/栈参数雏形，但直执行入口需要
  正式支持：
  - x0-x7 / v0-v7 / 后续栈槽的 AAPCS64 传参；
  - 返回值（含 FP、HFA 内部调用）；
  - `JNIEnv*`/`jobject`、`@CriticalNative`；
  - 宿主 compat 回调到 Guest（`qsort` comparator、`pthread_create` start
    routine、`atexit`、信号 handler、JNI 回调）的统一回调入口。
  建议把 `NativeRuntime::CallInternalAbi` 直接升级为统一“typed guest call”，
  直执行/JIT 都通过它。
- **`dlsym`/`dlopen`/`dladdr`/`dl_iterate_phdr`**：`dlsym` 返回给 Guest 的
  函数地址也必须是跳板/直执行地址；`dl_iterate_phdr` 必须暴露 Guest 模块
  而非宿主模块，供 Guest libc++ 的 unwinder、崩溃报告库使用。
- **惰性绑定**：直执行模式建议在模块装载时完成全部 PLT/GOT 绑定，禁止
  guest 自己走 lazy resolver；运行时改写的页面必须在保护切换前完成并刷
  I-cache。

### 3.3 线程上下文与 TLS

**需要改动**：[vm_thread.{h,cc}](../app/src/main/cpp/nativevm/vm_thread.h)、
`a64_thread_context.h`、入口/桥接汇编，必要时新增 per-thread direct state。

- 每个宿主 OS 线程会嵌套多次进出 Guest：Java→native、native→JNI→Java→
  native、compat 回调等。当前入口跳板把宿主的 TP、栈顶、`A64ThreadContext*`
  存在 Guest TLS 负偏移位置；需要改成**每线程可嵌套的帧栈**（保存宿主 SP、
  TP、x18/SCS、FP state、宿主信号状态和返回恢复信息），并明确这些位置不被
  Guest Bionic TLS 使用。不能只支持单层调用。
- Guest TP（`TPIDR_EL0`）指向 Guest TLS 块；宿主 C++ 必须使用宿主 TP。
  每次跨界切换 TP/TPIDRRO_EL0，返回时恢复；不能把宿主 TP 留在 Guest
  执行的线程上。
- 复用现有 Guest TLS 状态：
  - PT_TLS 模块的 `tls_offset`、filesz/memsz 初始化；
  - 现有 `__tls_get_addr` 和 TLSDESC 解析（当前 TLSDESC 被改写到
    `__tlsdesc_resolve` token，直执行模式需要可执行解析 stub）；
  - 每线程 errno、stack guard、pthread identity、TLS 模块 destructor；
  - 动态 `dlopen` 新 TLS 模块后，已有线程的 TLS 补齐（当前
    `GuestThreadManager::RegisterTlsModule` 已有遍历线程的基础）。
- TLS 模块的 access mode 必须与 linker 重定位一致：初始执行/局部执行是 TP
  相对访问，直执行是最容易验证的一类；动态访问经 `__tls_get_addr`
  stub；TLSDESC 经可执行 resolver。
- 线程创建/退出（`pthread_create`、clone、Java Thread 绑定）时要初始化
  直执行帧栈；阻塞在 futex/read 等原语时标记 native 安全状态，见 3.7。

### 3.4 系统调用、系统指令与 ABI 特性

- Guest 直执行代码中的 `svc` 不能真实进入宿主内核。采用**代码改写**：
  装载时扫描全部可执行段，把 `svc` 改成同长度跳转到一个可执行 syscall
  stub；stub 保存 Guest 寄存器、调用 `GuestSyscallDispatcher`、写回 x0
  并返回原 PC 之后。需要为模块预留跳转岛（±128 MB 分支范围）。
- 不把 Linux `seccomp`、`PR_SET_SYSCALL_USER_DISPATCH` 或 ptrace 作为必需
  机制：本方案不承担恶意 Guest 隔离目标，也没有必要增加内核/设备支持矩阵
  和一整套 SIGSYS 依赖。无法静态覆盖全部 `svc` 或运行期才生成代码的模块
  直接保持 `kJit`，由现有 JIT/解释器路径处理。
- syscall 语义必须保持：返回约定（x0 返回值/负 errno）、NZCV 不被意外
  改写、x8 系统调用号与参数完整、阻塞 syscall 可被取消。
- 扫描 `svc` 时必须按 FDE/可达控制流识别指令，不能对 `.text` 做线性字面量
  扫描而把字面量池或数据错误改写成跳转。无法确认覆盖完整性的模块回退
  `kJit`。
- 其它指令：
  - `brk/hlt` 按 Guest trap/fault 语义处理；
  - 系统寄存器只放行有明确 Guest 语义的集合（如 TPIDR_EL0/TPIDRRO_EL0、
    NZCV、FPCR/FPSR）；`CNTVCT` 等时钟类寄存器若使用要决定是否虚拟化；
  - `DC/IC` 缓存维护、`CLREX`、被禁用的扩展指令等应走 trap/fallback，
    不能依赖宿主上是空操作；
  - 原子/独占访问单独见 3.6；
  - SVE/SME、PAuth 等特性以宿主 HWCAP 和 Guest ELF 属性求交集，无法满足时
    该模块保持 JIT。
- 现有 `A64Cpu` 的 JIT/解释器对类似指令已有分类（`IsNativeRuntimeBoundary`、
  `IsNativeSystemRegisterInstruction` 等），可以复用分类逻辑，但直执行必须
  有独立的“可直执行指令”判定和失败回退，而不能默认 JIT 能编就一定能直执行。

### 3.5 故障、Guest 信号与非局部控制流

- **同步故障**：直执行代码的空指针、非法指令、缺页、整数除零等落入宿主
  SIGSEGV/SIGBUS/SIGILL/SIGFPE。需要一个统一的宿主信号仲裁器：
  1. PC 在 JIT 代码范围 → 现有 JIT fault 恢复路径；
  2. PC 在已登记直执行代码/跳板范围 → 构造 `A64ThreadContext`，转
     `GuestSignalDispatcher`，按 Guest handler/未处理语义处理；
  3. 其余 → 交回 ART/宿主原有处理器或正常崩溃。
  绝不能把“直执行 Guest 内存故障”误判成宿主崩溃，也不能把宿主自身故障
  误送给 Guest。
- **Guest signal handler**：Guest 通过 compat `sigaction` 安装的 handler
  可能是直执行函数。同步故障要能构造 Guest 信号帧、把 PC/SP/寄存器切到
  handler，并提供一个 Guest 可执行的 `sigreturn` 恢复入口。异步信号
  （`pthread_kill`、`kill`、timer）在直执行区间需要停止目标线程并交付；
  JIT 目前只在块边界检查，直执行必须用宿主实时信号或等价的抢占机制。
  信号处理器应只在 Guest PC 上执行，进入宿主 bridge 期间收到的 Guest
  signal 先挂起，在返回 Guest 时交付。
- **未处理故障**：应终止 Guest 线程/会话并走现有 Guest 崩溃/诊断路径，
  不能直接杀掉宿主进程。需要定义“终止 Guest 会话”从信号上下文返回的
  协议。
- **C++ 异常与 unwind**：Guest libc++/libc++abi 可能以 Guest 模块形式
  装载。其 unwinder 需要看到 Guest 模块的 `.eh_frame`/`PT_GNU_EH_FRAME`
  和 Guest `dl_iterate_phdr` 数据。直执行应允许 Guest unwinder 在同一条
  Guest 栈上展开 Guest 帧；不允许异常穿越宿主 compat 桥（宿主帧没有 Guest
  personality）。若无法保证，含异常传播路径的函数/模块先保留 JIT。
- **`setjmp/longjmp`**：当前 compat 实现是把寄存器存入 jmp_buf，并通过
  `A64Cpu` 的返回机制跳回保存点
  （[external_call_time.cc](../app/src/main/cpp/nativevm/external_call_time.cc)）。直执行下
  `longjmp` 必须能丢弃已经进入的宿主 compat 栈帧并恢复 Guest SP/PC；建议
  在每次直执行进入时记录宿主恢复点，longjmp 走“放弃宿主帧、恢复 Guest
  上下文”的专用协议。不能直接调用宿主 `longjmp` 越过 Guest 帧。
- **`exit`/`abort`/pthread_exit**：同理需要线程/会话级退出协议，且要跑到
  Guest atexit/TLS destructor；不能只杀宿主线程而留下活跃模块引用。

### 3.6 内存模型、原子与 SMC

- 直执行代码的普通访存是真实硬件访存；解释器/JIT 访存经过
  `GuestAddressSpace`，独占监视器还依赖 `MemoryEpoch`。两者混跑时存在
  三类不一致：
  1. Guest `ldxr/stxr` 由 JIT 软件监视器模拟，直执行的写入不会推进
     epoch，JIT 方可能错误保留“独占成功”；
  2. JIT 编译的原子指令与直执行硬件原子在跨线程可见性上需要同一模型；
  3. SMC 的代码 epoch 只在 VM 写路径上推进。
- 因此不要一开始就做“同一共享状态上直执行函数和 JIT 函数并发”的混合。
  建议：
  - 先让模块级 `kDirect` 完整覆盖一个执行域；
  - 对含独占/原子指令、SMC、锁状态的模块，只有整个执行域可直执行时才启用；
    否则模块保持 `kJit`；
  - 中期把 JIT 的独占实现改为与硬件 LL/SC/原子一致的机制，或为直执行写路径
    维护同一 epoch，再开放更细粒度混合；
  - 把“CPU 内存模型一致性”作为单独测试维度（多线程原子计数器、compare-
    exchange、屏障、DMA 模拟、SMC 后执行）。

### 3.7 GC、挂起、取消与生命周期

- GC 的 stop-the-world 目前依赖 `interpreter_depth` 和 JIT 块边界的
  `NestVmGuestSafepointPollIfNeeded`
  （[builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)）。
  直执行线程在没有 block 边界的长循环里无法响应。
- 这部分不是只改 `nativevm`：STW 等待条件、栈提供者
  （`VmStackProvider`）、`GuestSafepointPoll`、session suspend
  （`GuestSessionMaybeSuspend`）以及 `core/gc.cc` 的 STW hooks 都在
  `core` 侧。需要新增“直执行 native 状态/深度”，并明确它在 Java 调用
  native 后仍处于 Java 帧栈上时如何影响等待条件；只给线程加标记但不改
  `BeginGcStw` 的等待判定，仍然会等满超时或出现漏扫/误扫。
- 推荐的边界模型：
  - 直执行代码视为 **native 状态**；GC 不要求暂停纯 native 计算，线程的
    Guest 对象根只能通过 JNI handle/显式 root 表存在；进入 JNI/Java 回调前
    必须回到 managed 状态并检查 STW。
  - session suspend、GC 若必须停止 native 线程（或需要停止才能 unload/
    fork），使用宿主信号把线程抢占到 safepoint；信号处理器保存
    `A64ThreadContext`、标注 native/blocked 状态，等待后再恢复。
  - 普通 pthread cancellation 的取消点仍是 compat 系统调用/futex 包装；
    ASYNC cancellation 或 `Thread` 生命周期操作需要上述抢占机制。
  - 不能在宿主信号处理器里做复杂分配/加锁；等待实现应基于无锁状态 +
    futex，并和现有 GC STW 协议合并，避免两套停止逻辑互相等待。
- 活跃直执行帧要登记到模块和线程；`dlclose`、`fork`、会话销毁、JIT 回退
  切换都先走 quiescence（等待活跃帧退出或标记新进入被拒绝），再修改/卸载。
- Guest 持有 `GetPrimitiveArrayCritical`/DirectByteBuffer 指针时，GC 仍按
  现有 non-moving 语义运行；若未来移动 GC，需要重新定义 critical 区。

### 3.8 非目标：安全隔离与进程模型

本方案的产品边界不允许把“防不可信 APK”当成设计目标：

- 不建设独立 Guest 进程、每 App 独立进程/UID、Linux namespace/SELinux
  沙箱或 Android `isolatedProcess`；
- 不实现自研或内核 seccomp 安全策略，不把 seccomp 作为架构依赖；syscall
  拦截只用于兼容 Guest 期望的 Android/Bionic 语义；
- 不为“防恶意 Guest”改造 JNI、GC 或宿主平台桥。

已知风险保留为风险：直执行后的 Guest Native 可以访问宿主进程 VA、破坏 VM
结构或其他 Guest App，违反平台沙箱语义也可能导致兼容失败。这是产品选择，
不是本方案的实施门禁。

加固模块的处理见 2.3：不要求直执行，整模块回退 JIT；普通模块能否直执行按
ELF/指令/导入/运行期能力和兼容性决定。

## 4. 代码修改点

| 位置 | 需要的修改 |
| --- | --- |
| 新增 `nativevm/direct_execution.{h,cc}` | 引入模块执行状态、入口解析、typed guest call、活跃帧登记、回退原因统计；作为 `NativeRuntime` 的单一策略对象 |
| 新增 `nativevm/direct_frame.{h,cc}`（或并入上项） | 每线程可嵌套宿主↔Guest 帧栈；切换 SP/TP/x18/FP/信号状态；提供进入/退出/恢复原语 |
| 修改 `nativevm/direct_guest_auto.{h,cc}` | 从“独立解析 ELF/PLT + 采样提升”改为复用 loader 的重定位/函数元数据；先完成模块能力分类再决定是否 patch；`kJit`/加固模块的代码页不做任何直执行改写；保留热点采样作为 `kHot` 过渡 |
| 修改 `nativevm/native_runtime.{h,cc}`、`nativevm/module_loader.cc` | 在模块装载/initializer 完成后生成直执行元数据并选定 `kDirect`/`kJit` 状态；实现 2.3 的通用加固分类与整模块回退；统一 `CallInternal`、`CallInternalAbi`、`CallExport`、`CallJniOnLoad`、JNI 回调入口；活跃帧引用计数、延迟卸载、fork 后重建 |
| 修改 `nativevm/elf_image.{h,cc}` | 输出完整导入/重定位/TLS/函数范围/段权限元数据；把最终保护、可执行页启用和 SMC 版本纳入统一模型；支持 BTI/PAC 属性检查 |
| 修改 `nativevm/a64_cpu.{h,cc}`、`a64_cpu_jit_*.cc`、`a64_cpu_jit_internal.h` | 保留 JIT 作为回退；把直执行入口检查从 JIT 分派循环中抽离；增加 JIT→直执行/直执行→JIT 的受控切换；统一故障仲裁与 safepoint 路径 |
| 修改 `nativevm/a64_thread_context.h` | 补足直执行所需的线程状态（x18/SCS、PAC、嵌套帧、恢复标记）；明确边界处寄存器快照契约 |
| 修改 `nativevm/vm_thread.{h,cc}` | 每线程直执行帧/TLS 初始化与清理；TP 切换；native/blocked 状态；GC/suspend/cancel 的抢占钩子；线程退出清理 |
| 修改 `core/builtins_thread.cc`、`core/gc.cc` | 新增直执行 native 状态/深度；调整 `BeginGcStw` 等待条件、`VmStackProvider` 扫描范围、safepoint/session suspend 检查和 STW hooks；与 JNI 回调的 managed/native 状态转换对齐 |
| 修改 `nativevm/vm_signal.cc` | 直执行同步故障识别、Guest 信号帧构造/交付/返回、信号与宿主信号仲裁、未处理故障的 Guest 会话终止 |
| 修改 `nativevm/syscall_dispatch.cc` 及 syscall_* | 直执行 `svc` 改写 stub 的分派适配；保留阻塞、errno、取消语义；不引入 seccomp 依赖 |
| 修改 `nativevm/external_call_*.cc` | 所有 `cpu.CallNested` 的 compat 回调改走统一 host→Guest typed call；数据符号/TLS/errno/stdio 同步；`setjmp/longjmp` 直执行协议 |
| 修改 `native_binding/native_jni_runtime.{h,cc}`、`native_binding/native_manager.cc`、`vm_jni/*` | `JNIEnv`/`JavaVM` 表项由 token 换成可执行跳板；`RegisterNatives`/JNI native/回调统一经 typed guest call；保留 `native_shield.S` 的 callee-saved 约束和诊断 |
| 修改 `nativevm/module_loader.cc` 关联的 CMake 源列表 | 新源文件、aarch64 专属汇编/跳板、测试 target |

清理原则：

- 不再保留两套互相竞争的能力判断：以 loader 产出的模块元数据 + 显式状态
  为准，`docs/native-runtime.md` 的 3.8 节随实现同步更新。
- 不新增按包名、类名、APK hash、versionCode 或特定库名的分支；直执行资格
  只由 ELF 结构、指令/重定位/符号需求、宿主能力和兼容性决定。调试属性只做
  整体开关和统计。
- 不在生产热路径保留重复日志；每个模块输出一次摘要，失败原因做聚合计数。

## 5. 分阶段实施

以下阶段可以部分并行，但前一阶段的验收不通过时不能把默认执行模式切到
下一阶段。工作量只是相对量级，最终排期需结合实际设备与真实 APK 反馈。

### P0：基线、决策与观测（约 1–2 周）

- 固化为产品边界：安全隔离、进程隔离、自研/内核 seccomp 安全层均不做；
  目标是单进程内让普通模块直执行，加固模块继续在 JIT 上运行。
- 先做四个最小技术验证，失败时必须能明确回退到 JIT：
  - JNIEnv 表至少一个可变参数槽位能作为真实函数指针调用，并完成 Java 回调
    重入；
  - `svc` 拦截（先验证代码改写路径）能复用 `GuestSyscallDispatcher`；
  - 直执行长循环线程能响应 GC STW 与 session suspend；
  - Guest libc++ 的 `setjmp/longjmp` 或异常路径有一个可运行的最小样例。
- 把现有能力状态变成可生成报告：
  - 每个 Guest 模块：段权限、PLT/GOT 导入分类（函数/数据/TLS/IFUNC/弱符号）、
    `.eh_frame` 函数数、`svc`/trap/系统寄存器/独占指令清单；
  - JIT 与直执行结果差分工具；
  - 直执行调用数、回退地址、回退原因、启用页、活跃帧计数。
- 固定 ABI/信号/TLS/异常/GC 的“直执行语义契约”测试清单。
- 固化 2.3 的加固模块识别规则与整模块 `kJit` 回退。
- 能力报表以实际代码为准，不再手工维护文档与实现不一致的空白。

**验收**：不改变默认行为；四个技术验证给出可行/不可行结论及退路；对
target-app 与一个真实 APK 产出可重复的直执行能力报表；现有
nativevm/native 测试全部通过；加固 fixture 仍走原 JIT 路径并能运行。

### P1：直执行基础设施与模块级模式

- 实现 `DirectExecutionPolicy` 与模块状态；统一 typed guest call；完成
  GP/FP/栈参数、返回值、嵌套进入/退出的入口跳板。
- 用重定位表替换优化器的 PLT 模式匹配，完成函数导入 stub（不含 JNI 表）、
  数据导入影子模型的最小集合、`dlsym`/`dl_iterate_phdr` 的 Guest 视图。
- 完成模块级页保护、入口表并发发布、活跃帧计数和 dlclose 保守处理。
- 先让“无 TLS、无 svc、无异常、无 SMC、无未知间接调用”的纯计算模块
  `kDirect`，其它模块自动保持 `kJit`。

**验收**：新增模块级 fixture；同一函数在 JIT/直执行下结果、栈参数、FP 参数、
返回值一致；宿主→Guest→宿主→Guest 嵌套调用不破坏 callee-saved/TP；
`init_array` 期间缓存导入函数地址、init 后启用直执行的结果与 JIT 一致；
加固/自修改模块分类为 `kJit` 且代码页未被改写；`tools/nativevm_tests.sh`
与设备 `direct_exec_smoke` 通过；默认仍不切换 `kDirect`。

### P2：JNI、JNIEnv 表、线程与 TLS

- `JNIEnv`/`JavaVM` 函数表改成真实可执行跳板；JNI native、`RegisterNatives`、
  JNI 回调、`GetEnv` 直执行。
- 泛化 host→Guest typed call：JNI 签名、FP/栈参数、`@CriticalNative`、
  `qsort`/pthread/atexit 等 compat 回调统一走该入口。
- 移除直执行对 TLS 模块的隐含限制；实现 PT_TLS、TLSDESC、动态 TLS 模块、
  per-thread errno/stack guard，并验证 `pthread_create`/线程退出。
- 测试 Java 线程与 Guest native 线程并发交替调用。

**验收**：`jni_deep/jni_full/jni_shell` 对应的 Guest 调用在直执行模式下通过；
JNI 表所有槽位调用、回调重入、异常读取/清理；TLS fixture（主线程/子线程/
动态加载）与 JIT 结果一致；无未解析符号挂起或线程身份串线。

### P3：syscall、故障、Guest 信号与非局部控制流

- 完成 `svc` 拦截（改写或 syscall user dispatch），支持阻塞 syscall、
  errno 与取消；`brk`/未知系统寄存器/缓存维护的 fallback 策略。
- 建立宿主信号仲裁器和直执行 CPU 上下文快照；同步故障转 Guest fault；
  Guest 信号 handler 的构造/返回（含信号栈、掩码、嵌套）。
- `setjmp/longjmp`、`exit`、pthread 退出等非局部路径改用直执行恢复协议。
- Guest libc++/libc++abi 的直执行与 unwinder 验证；C++ 异常不得穿越宿主
  compat 桥。

**验收**：target-app 的 native signal/TLS/C++/syscall fixture 在直执行模式
通过；故障注入（空指针、非法指令、缺页、栈溢出）能进入 Guest handler/
会话终止路径且宿主进程不崩；`setjmp/longjmp` 多级嵌套通过；与 JIT 输出
逐步差分一致。

### P4：内存模型、GC、挂起、取消与生命周期

- 模块级 `kDirect` 对原子/独占/SMC 的准入规则；统一 JIT 软件独占监视器与
  直执行真实内存语义，或明确隔离执行域。
- 直执行线程的 native/blocked/safepoint 状态、GC STW 交互、session suspend、
  async cancel 和 guest signal 抢占；处理信号处理器里的 futex/锁顺序。
- fork 后线程状态重建、`dlclose` 活跃帧延迟卸载、模块卸载与入口表回收。
- 把 `kHot` 自动提升作为残余 JIT 的过渡优化保留；评估直接关闭热点 JIT
  后对帧率/启动/内存的影响。

**验收**：并发矩阵、GC 压力、session 挂起/恢复/销毁、fork、dlclose、
长循环线程取消在直执行模式下通过；活跃帧退出后卸载不崩溃；JIT/直执行
混合并发用例有明确通过/拒绝策略；无 STW 超时或死锁。

### P5：默认切换与 JIT 去默认化

- AArch64 宿主默认 `kDirect`（不可直执行模块回退 `kJit`）；保留一键回退。
- 按真实 APK 的直执行覆盖率、回退率、启动/帧率/内存数据决定是否关闭
  A64 JIT 热编译，以及是否进入“JIT 只作兜底”的最终形态。
- 只有在直执行覆盖率和稳定性达到门禁后，才讨论删除 JIT 代码、代码预算和
  memfd 路径；不能先删后补，否则会失去安全回退。

**验收**：target-app、真实 APK 启动与帧率不劣于 JIT 基线；Native Heap/
memfd、JIT code 记账按预期下降；开关切回 JIT 后行为与迁移前一致。

## 6. 开关、回退与观测

- 建议保留一个明确的运行模式开关（属性名可按现有 `debug.nestvm.*` 风格
  确定），至少支持：
  - `off`：禁止自动直执行，只保留显式 API（迁移前的严格行为）；
  - `hot`：当前 `DirectGuestAutoOptimizer` 的受限热点提升；
  - `module`：模块级直执行优先（P1 之后只有通过阶段验收的模块生效）；
  - 最终默认模式，以及一键回退到 `hot/JIT`。
  迁移期 `debug.nestvm.autodirect` 与新模式做明确映射，避免两个属性互相
  覆盖。
- `directmode` 只做全局/整机策略；单个模块的资格由能力报表决定，不引入
  包名特判。测试可提供 CMake 选项或进程内 API，但生产构建不应依赖
  per-app 配置。
- 统计至少包含：模块直执行状态、启用函数/页数、成功直调用数、JIT 回退
  调用数与原因（无 FDE、未知导入、TLS、svc、异常、SMC、原子、信号、
  GC/取消等）、活跃帧数、JIT code/memfd 字节数。
- JIT 保留原有 `debug.nestvm.jit*` 开关；直执行失败不应导致“悄悄回 JIT
  但状态仍显示直执行”。回退必须改变状态并可由统计观察。

## 7. 验证与门禁

### 7.1 既有测试的扩展

- `direct_exec_smoke`、`direct_native_runtime_smoke`：扩展 FP/栈参数、
  嵌套调用、线程、宿主回调、TLS、JNI、syscall、故障、初始化顺序和回退。
- [nativevm_tests.sh](../tools/nativevm_tests.sh)：新增模块级直执行 fixture；
  继续跑全量 smoke。
- JNI 四件套（`jni_shell_smoke`、`jni_deep_smoke`、`jni_full_smoke`、
  `jni_smoke`）增加“native 方法入口走直执行”的变体。
- `target-app` 的 `RuntimeA64Probe`、`HardenedNativeFixture`、TLS/SMC/信号/
  C++ 探针在直执行模式与 JIT 模式各跑一遍。
- [native_abi_audit.sh](../tools/native_abi_audit.sh)：增加直执行能力报表
  （模块、导入分类、指令风险、回退原因），并把结果纳入回归。

### 7.2 差分与设备矩阵

- 同一 Guest fixture 在 JIT 与直执行下比较返回值、退出状态、syscall 记录、
  Guest 内存内容、信号记录和性能；差异必须解释。
- 设备矩阵至少覆盖：arm64 API 35 模拟器（shell/run-as 两种域）、至少一台
  arm64 实体设备；不同 SELinux、内核是否支持 syscall user dispatch、
  BTI/PAC 属性的设备。
- 真实 APK 验收时记录每个 Guest `.so` 的直执行资格与回退原因；不把
  “整个 APK 跑通”当作单一模块级验证。

### 7.3 性能与内存

- 现有试点的观测是：长循环稳健后 JIT 生成质量接近宿主编译器，直执行主要
  收益来自跳过 JIT 编译/解释和调用分派；所以预期收益要按“启动/调用密集/
  代码预算”衡量，不能承诺所有热点循环都显著快。
- 关注指标：首帧、启动总耗时、`overNms` 帧间隔、Native Heap、memfd、
  JIT code 字节、直执行页 RSS、回退率。
- 直执行页如果复制为匿名 RX，会失去文件页共享；必须比较 PSS，避免代码
  内存从 JIT 预算转移到匿名映射后总量不降反升。

### 7.4 默认切换门禁

以下任一不满足，就保持 `kHot` 或按模块回退，不许把 `kDirect` 设为默认：

- 直执行模式下 `nativevm_tests.sh`、JNI 套件、设备探针和既有验收全通过；
- 加固/自修改模块固定回退 JIT，现有加固验收不回归；
- 无已知可复现的 GC/suspend 死锁、漏改写 `svc` 导致的兼容偏差；
- 真实 APK 直执行覆盖率、回退率、性能/内存数据达标；
- 默认切换开关可一键回退，回退后行为与迁移前一致。

## 8. 风险与应对

| 风险 | 影响 | 应对 |
| --- | --- | --- |
| Guest Native 破坏宿主进程 | 已接受的产品风险，可能崩溃或破坏其他 Guest 数据 | 不设安全门禁；保留 JIT/直执行切换；需要稳定运行时仍可回退 |
| 漏改写 `svc` | Guest 进入宿主内核，行为偏离 Android 语义 | 可达控制流扫描、stub 改写、覆盖测试；无法证明时整模块回退 JIT |
| 加固模块识别错误 | 改写破坏加固自校验/解密，应用无法启动 | 以能力识别，整模块保守回退 JIT，不对其代码页做直执行改写；加固 fixture 回归 |
| ABI/TP/FP/PAC 状态错 | 随机崩溃、难复现 | 统一 typed call/frame；每次跨界保存恢复；差分测试；ASAN/诊断构建 |
| JNI 表与回调遗漏 | 应用只在真实 JNI 路径崩溃 | 按 JNI 槽位生成跳板；覆盖全部 callable 槽位和重入；保留 native shield |
| 异常/longjmp 跨宿主桥 | 栈破坏、崩溃 | 禁止跨桥异常；专用恢复协议；异常模块先保持 JIT |
| GC/挂起饥饿 | 卡顿、STW 超时、生命周期挂死 | native 状态 + 信号抢占设计；合并 STW 协议；压力测试 |
| 原子/独占/SMC 不一致 | 偶发数据损坏 | 执行域准入；统一内存 epoch/硬件原子；单独并发测试 |
| SMC/代码页修改 | 旧指令执行、崩溃 | 写保护协议或模块回退 JIT；I-cache 刷新 |
| execmod/SELinux | 设备上无法启用可执行页 | 保持现有匿名复制策略；per-device 验证；失败回退 |
| 两套执行路径长期维护 | 缺陷和性能回归 | 复用 loader/上下文/分发；JIT 最终只作不支持特性兜底或退出默认路径；持续 diff |
| 直执行页内存收益不达预期 | 改造收益不成立 | 按 PSS 对比；优先比较 JIT 编译/调用开销收益；保留预算开关 |

## 9. 待决定事项

1. **默认切换时点**：达到哪些覆盖率和回归门禁后，把默认模式从 `kHot`/
   `kJit` 切到 `kDirect`？
2. **加固模块分类边界**：哪些运行期迹象必须让整模块回退 JIT，识别规则要多
   保守？
3. **C++/异常范围**：是否承诺 Guest libc++/libc++abi 直执行，还是将带
   异常/复杂 C++ 的模块一律保留 JIT？
4. **JIT 去留**：最终保留 JIT 作为不支持特性兜底，还是在 AArch64 上完全
   删除 JIT 代码预算/memfd 路径？

安全隔离不再是前置条件，本方案可按 P0–P5 的完整路径推进；P0–P1 先把
单进程模块级直执行落地，P2–P4 补齐一般 APK 常见语义，P5 再切默认。
加固模块始终保留 JIT 路径，不要求直执行。
