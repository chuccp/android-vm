# Guest Native 直执行：现状与迁移方案

> 状态：部分实现；本文记录最新代码状态与剩余工作  
> 日期：2026-12-30  
> 基线：`528f7160`、`a5774175`、`ae7ede4f` 及当前工作树  
> 范围：AArch64 Guest ELF（Guest Native）的执行后端  
> 宿主：AArch64（arm64）；不涉及其他宿主  
> 安全边界：不要求防范不可信 APK 破坏宿主；加固模块只要求能运行  
> 语言：**简体中文** ·
> [English](direct-execution-plan.en.md) ·
> [日本語](direct-execution-plan.ja.md) ·
> [繁體中文](direct-execution-plan.zh-TW.md)
>
> 相关文档：[Guest Native 运行时](native-runtime.md)、
> [框架说明](framework.md)、[Guest 运行时实施文档](runtime-implementation.md)

本文所说的“直执行”，是指 Guest AArch64 `.so` 的机器码直接在 AArch64 宿主
CPU 上执行，不再经过 `A64Cpu` 的解释或 A64 块 JIT 翻译。DEX/Java 的执行路径
（包括新加入的 Java JIT）不在本方案的迁移范围内。

## 0. 摘要

- 最新代码已经不只是“直执行试点”：Android arm64 上默认开启模块级直执行
  （`debug.nestvm.moduledirect`）和热点函数自动直执行
  （`debug.nestvm.autodirect`）。能通过能力分析的普通模块会直接以原生代码
  执行；不满足条件的模块保持 A64 JIT。
- 直执行与 JIT 已经是**混合执行**关系，而不是二选一：
  - JIT/JIT-only 模块可以调用直执行函数；
  - 直执行代码可以调用仍留在 JIT 的模块，经 guest-call stub 进入嵌套的
    `A64Cpu` 执行；
  - 普通模块内部的函数调用直接使用原生 `bl`/新调用约定，不再经过 A64 JIT
    的块分派。
- **产品目标不变**：普通 APK 尽量直执行；加固、自修改、运行期生成代码或
  无法静态覆盖的模块回退 JIT，保证能运行即可。不做进程隔离、独立 UID、
  自研或内核 seccomp 安全层，也不为防恶意 APK 改造架构。
- 剩余工作的重心已经从“能不能直执行”转成了正确性/稳定性：
  1. 直执行代码发生同步故障时如何转成 Guest fault/signal；
  2. GC STW、session suspend、取消如何作用于正在直执行的长循环；
  3. C++ 异常、`setjmp`/`longjmp`、TLS 边界和混合原子语义的验证；
  4. 模块卸载、fork、初始化和加固识别等生命周期问题；
  5. 参数可测的模块级直执行回归。

## 1. 范围与边界

- 只讨论 Guest Native（ELF64 AArch64）的执行后端。DEX 解释器、Java 对象/GC、
  Android Framework 语义不在范围内。
- 当前仓库另有 DEX 级 Java JIT（[java_jit.cc](../app/src/main/cpp/core/java_jit.cc)，
  默认在 arm64 上开启，阈值 200 次调用，`debug.nestvm.javajit` 可关）。它生成
  的是 Java 方法代码，与本文的 Guest Native ELF 直执行是两条路径，只共享
  线程/GC 体系。
- 安全隔离不作为目标。直执行后的 Guest Native 可以访问宿主进程的地址空间；
  APK 的内存破坏可能影响宿主或其他 Guest，这是已接受的产品风险（见第 8 节）。
- 加固模块不要求直执行。识别到运行时解密、自修改、运行期生成代码、无
  `.eh_frame`、无法确认的导入/系统指令等情况时，整模块保留在现有 JIT 路径。
- 系统调用拦截仍然需要，但目的只是保持 Android/Bionic 语义兼容，不是为了
  防恶意代码。当前不依赖 Linux seccomp；直执行模块内的 `svc` 由模块扫描阶段
  处理或该模块回退 JIT（见 2.2）。

## 2. 最新代码已实现的能力

### 2.1 开关与默认值

| 能力 | 入口 | 默认值 |
| --- | --- | --- |
| 模块级整模块直执行 | `TryEnableModuleDirect` | Android 上 `debug.nestvm.moduledirect` 默认开启 |
| 热点函数自动直执行 | `DirectGuestAutoOptimizer` | Android 上 `debug.nestvm.autodirect` 默认开启 |
| 显式模块/函数/地址/页入口 | `EnableDirectNativeModule`、`EnableDirectGuestFunction`、`EnableDirectGuestAddress(es)`、`EnableDirectGuestPage` | 需显式调用 |
| 批量入口与调用桥 | `EnableDirectGuestModule`、`EnsureDirectGuestCallStub`、`EnableDirectGuestCallImport` | 内部模块使用 |
| 调试输出 | `debug.nestvm.autodirect.verbose` | 关闭 |

Android 上两个自动开关默认都开启；主机测试环境默认关闭，测试通过显式 API
或设置属性开启。任何模块直执行失败都应回退到 JIT，并保留可回退路径。

### 2.2 模块级直执行的流程

[direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc) 当前做的事：

1. 模块加载并完成重定位后，`RegisterDirectGuestModule` 由 loader 调用
   （默认在 initializer 之前；`NativeRuntime::Load` 提供
   `defer_direct_registration` 参数供需要延迟分析的路径使用）。
2. 解析模块导入：
   - 有 section table 时从 `.rela.plt`/`.dynsym` 等解析；
   - section table 被破坏或不存在时，退回到 `PT_DYNAMIC` 的
     `DT_JMPREL`/`DT_SYMTAB`/`DT_STRTAB` 并扫描标准 AArch64 PLT 序列；
   - 不依赖库名、包名或特定加固壳特判。
3. 解析 `.eh_frame` 得到 FDE 函数范围；没有有效 `.eh_frame` 的模块不做
   整模块直执行，继续走 JIT。
4. 忽略不能直执行的模块：
   - 可执行段自身带 W+X；
   - 段范围非法；
   - 依赖运行期代码生成：导入 `mmap`/`mprotect` 且具备
     `__clear_cache`/`__aarch64_sync_cache_range` 或 `memfd_create`，或模块
     自己定义了缓存失效 helper；
   - 存在无法处理的指令（当前如 `msr tpidr_el0`、`mrs tpidrro_el0`）；
   - token/导入改写或页快照失败。
5. 扫描 FDE 函数内的指令。当前对加固库死代码里的以下指令做就地净化：
   - `svc`、`smc` → `movn x0, #37`（返回 `-ENOSYS`）；
   - `hlt` → `nop`；
   仅改写 FDE 函数范围内的指令槽，不扫描数据/字面量池。
6. 只有在通过可直执行性检查后，才改写模块的 PLT/GOT：
   - 纯内存/字符串导入走宿主 libc 或 compat stub；
   - 其余 bionic/libm/liblog/JNI/GL/pthread 导入经统一 compat bridge；
   - 目标为 Guest 模块函数的 PLT 保留原生调用；目标为 JIT-only 模块时改写成
     guest-call stub，让直执行代码进入嵌套 JIT 执行。
7. 把 Guest 数据段中指向外部符号 token 的值替换为 Guest 可执行 stub；
   指向 JIT-only 模块代码的函数指针替换为 guest-call stub。
8. 通过 `EnableDirectGuestModule` 快照所有纯可执行页为 RX，并登记 FDE 函数
   入口和 PLT stub；失败的模块保持原有 JIT 路径，不改写其代码页。

补充：

- 模块扫描之后仍然保留热点函数自动提升路径，作为整模块路径之外的兜底。
- JIT-only 模块的记录在 [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc)
  的 `NoteNonDirectGuestModule`/`NonDirectCodeRange` 中，便于在直执行入口处
  改写传给 Guest 的函数指针。
- 直执行入口还继续支持按地址/页的细粒度启用 API；这些 API 主要用于调试和
  测试，不再需要承担默认路径的全部能力。

### 2.3 调用、JNI 和符号

- **调用 ABI**：直执行入口仍以 `A64ThreadContext` 为边界事实源，跳板保存
  宿主 callee-saved/FP 状态，切换 Guest 寄存器、SP、TP、FPCR/FPSR，返回时
  写回上下文。JIT 分派循环在进入已登记直执行 PC 前会检查取消，并改写参数
  中指向 JIT-only 模块的函数指针。
- **JNIEnv/JavaVM 函数表**：最新代码在
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc)
  初始化时，把各槽位 token 替换成 Guest 地址空间内的可执行 stub。这样 JIT
  和直执行都能通过真实函数指针调用 JNI；JIT 在宿主桥接地址处拦截进入兼容
  分派，直执行则直接执行 stub 进入同一桥接。
- **外部符号**：`EnsureExternalGuestStubs` 为 token 生成 Guest 可执行 stub；
  模块数据里的已知 token 在直执行启用前批量替换。`DispatchDirectExternal`
  返回外部函数指针（如 `dlsym`/GL 过程地址）后，也会替换成 stub。
- **JIT-only 互调**：`EnsureDirectGuestCallStub` 生成一个保存 Guest 参数栈
  并进入 `NestVmDirectGuestCallBridge` 的宿主 stub；直执行代码调用 JIT-only
  模块、或 JIT-only 代码指针经参数传入时，都不需要让 Guest 跳到不可执行页。
- **`CallExportDirect` API**：仍是调试/测试用的窄接口（最多 8 个整数参数）；
  常规 Java→native、JNI 和 Guest 内部调用走上下文入口，不依赖这个接口。
- **Guest TLS（已覆盖的基础路径）**：入口跳板把 `TPIDR_EL0` 切到 Guest
  TLS；[direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)
  验证了直执行函数读取 `TPIDR_EL0` 得到 Guest TLS、返回后宿主 TP 恢复。
  模块扫描仍拒绝写 `TPIDR_EL0`/读 `TPIDRRO_EL0` 的函数，复杂的动态 TLS、
  TLSDESC 和 TLS destructor 路径还需要专门的回归。
- **RWX/运行期生成代码**：当前工作树对 guest `mprotect` 的 RWX 请求保留
  Guest 语义兼容：宿主页仍只映射 RX，`GuestAddressSpace` 记录 guest 写权限，
  Guest 写入时临时切 RW 写完恢复 RX。这条路径服务于 JIT/运行期生成代码；
  需要运行期写代码的加固模块仍留在 JIT。

### 2.4 加固模块与已知回退

当前识别规则完全基于模块能力，不按 APK/库名写特例。下列情况不会做整模块
直执行，模块继续使用现有 JIT：

- 没有可用 `.eh_frame`，无法得到可靠的函数边界；
- 含运行期代码生成特征（可执行 mmap + 缓存刷新/可执行 memfd）；
- ELF 自身带 W+X 段或非法段；
- 含当前无法直执行的系统寄存器指令；
- 导入/token 改写、页快照或入口登记失败。

在这套规则下，加固 APK 的普通 native 模块也可能直执行；只有其运行期行为
真正打破静态假设时才回退。当前已有设备运行日志覆盖真实加固库，但还没有
专门的模块级直执行测试用例（见第 4 节）。

## 3. 目标策略

1. **普通模块优先直执行**：能通过能力分析的模块按 `kDirect` 处理，内部
   `bl`/函数指针调用原生执行，JIT 只做外部兜底。
2. **加固/不支持模块保留 JIT**：不要求加固包直执行；JIT 是长期保留的兼容
   路径，不删除，不因为“以后要直执行”而破坏现有加固流程。
3. **保留可回退开关**：任何模块在直执行失败或不满足条件时可以回到 JIT；
   不新增按包名/类名/APK hash 的特判。
4. **安全隔离不做**：不拆多进程、不做独立 UID/namespace、不做 seccomp 安全
   层；syscall 处理只服务 Android/Bionic 兼容语义。
5. **不为淘汰 JIT 而淘汰 JIT**：JIT 继续作为加固模块、运行期生成代码和
   不支持特性的执行后端；只有覆盖率、稳定性和性能都达标后，才评估关闭
   热点 JIT 或缩减代码预算（见第 5 节）。

## 4. 尚未完成

以下按正确性风险从高到低排列。

### 4.1 直执行故障与 Guest 信号

当前 [vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc) 的 Guest fault
路径主要服务于 A64Cpu 模拟执行；直执行代码直接访问宿主 VA，缺页、空指针、
非法指令、除零会进入宿主信号处理器，现有路径没有把直执行 PC 范围内的同步
故障转换为 Guest 信号。

需要完成：

- 统一的宿主信号仲裁：区分 JIT 块、直执行代码、宿主/Android 自身故障；
- 直执行故障的寄存器快照、Guest fault 分类和 Guest signal frame；
- Guest signal handler 的交付与 `sigreturn`/恢复路径，成功/失败均不能直接
  杀死宿主进程；
- 直执行会话的异常终止路径。

### 4.2 GC、session suspend 与取消

直执行入口在 JIT 分派点检查取消；进入直执行函数后，长循环不经过 A64 块
边界，也不经过 `GuestSafepointPoll`，因此无法响应 GC STW、session suspend
或取消。这个风险与是否有 JNI 调用无关。

需要完成：

- 给直执行帧登记 native 状态，和
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc) 的
  `BeginGcStw`/`VmStackProvider`/`GuestSafepointPoll` 约定对齐；
- 直执行长循环的抢占机制（信号、固定检查点或模块准入限制），以及
  `fork`、模块卸载、会话结束时的退出路径；
- session suspend/cancel 在直执行中的可观察行为与 JIT 一致。

### 4.3 异常与非局部控制流

- C++ 异常、`setjmp`/`longjmp`、`pthread_exit`、`exit`/`abort` 在当前直执行
  入口没有专门协议；模块扫描也没有排除可能抛异常的 C++ 模块。
- 需要明确直执行函数中 Guest unwinder 的栈展开、`jmp_buf`/返回地址保存和
  宿主桥边界；不能证明支持的模块先回退 JIT。
- 直执行代码调用 JIT-only 模块再异常返回的组合也要覆盖。

### 4.4 TLS 与运行期特性覆盖

- 已验证 `MRS TPIDR_EL0` 的直接路径；`MSR TPIDR_EL0`、`MRS TPIDRRO_EL0`
  被模块扫描拒绝。
- 需要验证 PT_TLS 模块直接执行、动态 TLS 模块、TLSDESC resolver、TLS
  destructor、pthread identity、每线程 errno/stack guard 的完整组合。
- 需要确认运行期 `mmap`/`mprotect` 生成代码的模块不会误入整模块直执行。

### 4.5 原子、内存模型与模块准入

- 直执行代码使用真实硬件原子/普通访存；JIT 侧仍有软件独占监视器与
  `GuestAddressSpace` 的 memory epoch。直执行写入不会经过 VM 写路径，混跑
  同一共享状态时可能破坏 `ldxr/stxr`、SMC 和代码版本语义。
- 当前整模块准入没有区分所有原子/SMC 组合，需要建立模块/执行域准入和
  direct↔JIT 并发测试；无法证明时模块回退 JIT。
- 模块卸载、`fork`、`dlclose` 和活跃直执行帧之间还缺引用计数/延迟释放协议。

### 4.6 初始化顺序与测试缺口

- 默认路径在 initializer 前登记直执行；对会在 `init_array` 中解密/改写代码
  的模块，需要有足够保守的识别或使用 `defer_direct_registration` 延后分析。
  目前该参数已存在，但调用方接入和回归仍需确认。
- 现有 smoke 主要覆盖显式直执行 API、JIT/直执行结果一致、调用计数和
  `TPIDR_EL0`；**模块级自动直执行没有独立的主机/设备 Python smoke**，需要
  补充：普通模块命中、加固模块回退、JNIEnv stub、数据 token 改写、
  JIT-only 互调、页净化、RWX/JIT 回退等。
- `NativeRuntime`/`A64Cpu` 的日志字段目前足够定位失败原因，但缺少稳定、
  可聚合的直执行/回退计数器。

## 5. 建议的后续顺序

### P0：固定现状并补齐测试

- 增加模块级直执行 fixture：普通模块自动直执行；无 `.eh_frame`、运行期
  代码生成、W+X、系统寄存器、token 改写失败等回退 JIT。
- 覆盖 JNIEnv/JavaVM 可执行 stub、JIT-only 模块互调、数据段 token 改写、
  JIT 入口到直执行的调用。
- 把模块级直执行统计纳入设备日志/回归报告。
- 验收不改变默认行为，所有现有 smoke 和真实 APK 回归通过。

### P1：故障与 Guest 信号

- 实现宿主信号仲裁和直执行故障到 Guest fault 的转换。
- 覆盖空指针、非法指令、缺页、除零、信号 handler 返回和未处理故障。
- 验收直执行模式和 JIT 模式下的 Guest 故障行为一致，宿主进程不因普通
  Guest 故障直接崩溃。

### P2：GC/safepoint/session 生命周期

- 给直执行帧增加 native 状态、safepoint/暂停/取消协议。
- 覆盖长循环、STW、session suspend、会话销毁、fork、模块卸载。
- 验收不会因直执行长循环导致 STW 超时、会话无法退出或卸载崩溃。

### P3：异常、TLS、内存模型与加固边界

- 明确 C++ 异常/`setjmp`/`longjmp` 的直执行支持或强制回退规则。
- 补齐动态 TLS、TLSDESC 和 TLS destructor 回归。
- 统一/隔离直执行与 JIT 的原子和 memory epoch 语义。
- 验证加固模块在 `init_array` 代码解密、运行期 RWX、SMC 等场景下的分类；
  无法保证时优先回退 JIT。

### P4：性能与 JIT 保留策略

- 比较 Host 侧直接调用、JIT 块分派、JIT-only 互调和 JNI 路径的开销。
- 评估是否关闭热点 JIT、调整 A64 JIT 代码预算；JIT 仍必须保留为加固/
  不支持模块的后端。
- 只有在直执行覆盖率、故障/GC/异常回归和真实 APK 性能/内存数据都达标后，
  才讨论删除 JIT 代码预算或 memfd 路径。

## 6. 验证

- 既有测试：
  - [nativevm_tests.sh](../tools/nativevm_tests.sh)：A64 解释/JIT、装载、
    TLS、SMC、信号、线程、nativevm smoke；
  - [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc)
    和 [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)：
    显式直执行、JIT/直执行差分、调用开销、TLS `TPIDR_EL0`；
  - JNI 套件、Java JIT smoke 和 target-app/真实 APK 设备验收。
- 需要新增的验证维度：
  - 模块级自动直执行和回退原因；
  - 直执行故障/信号、GC STW、session suspend、取消；
  - C++ 异常、`longjmp`、动态 TLS/TLSDESC；
  - direct↔JIT 互调、函数指针改写、数据 token 改写；
  - 加固模块（无 FDE、代码解密、RWX、SMC）走 JIT 且不回归；
  - fork、dlclose、活跃帧卸载。
- 设备至少覆盖 arm64 API 35 模拟器（shell/run-as 域）和一台 arm64 实体设备；
  加固真机行为需在真实 APK 上记录 fallback 原因。
- 性能只看相对回归：启动、调用密集路径、帧间隔、Native Heap、memfd、
  JIT code、直执行页 RSS；代码页匿名快照会失去文件页共享，必须比较 PSS。

## 7. 开关、回退与观测

- `debug.nestvm.moduledirect=0` 关闭整模块直执行；
- `debug.nestvm.autodirect=0` 关闭自动直执行优化器（热点提升及模块注册时
  的自动直执行路径）；
- `debug.nestvm.autodirect.verbose=1` 输出模块导入/直执行细节；
- 显式 API（`EnableDirectNativeModule` 等）仍可供诊断和测试使用；
- JIT 自身保留 `debug.nestvm.jit*` 开关。任何直执行失败最终必须回到 JIT，
  且回退原因可观察。

## 8. 风险（均已接受或可回退）

| 风险 | 影响 | 处理 |
| --- | --- | --- |
| Guest Native 破坏宿主内存/代码 | 宿主或其他 Guest 进程崩溃 | 已接受；不做安全隔离；保留 JIT 回退 |
| 直执行同步故障未转换 | 宿主进程收到 SIGSEGV/SIGILL | P1 未完成前避免启用无法回退的模块；后续实现故障路径 |
| 长循环不响应 safepoint | GC/挂起/取消超时 | P2 实现 native 状态与抢占 |
| C++ 异常/`longjmp` 越界 | 栈破坏、崩溃 | 验证前回退 JIT |
| 直执行与 JIT 原子/代码版本失配 | 偶发数据损坏 | 模块执行域准入与并发回归 |
| 加固模块被误分类 | 启动失败 | 能力识别；整模块 JIT；不写包名特判 |
| 模块级直执行缺测试 | 失败原因靠设备日志 | P0 补回归 |
| JIT code 被错误删除 | 加固/不支持模块无法运行 | JIT 长期保留，待覆盖率与稳定性达标才评估缩减 |

## 9. 关键文件

- 直执行策略与扫描：
  [direct_guest_auto.cc](../app/src/main/cpp/nativevm/direct_guest_auto.cc)、
  [direct_guest_auto.h](../app/src/main/cpp/nativevm/direct_guest_auto.h)
- 装载、导入、stub、调用桥：
  [module_loader.cc](../app/src/main/cpp/nativevm/module_loader.cc)、
  [native_runtime.h](../app/src/main/cpp/nativevm/native_runtime.h)
- A64 CPU/JIT/入口跳板：
  [a64_cpu.cc](../app/src/main/cpp/nativevm/a64_cpu.cc)、
  [a64_cpu.h](../app/src/main/cpp/nativevm/a64_cpu.h)、
  [a64_cpu_jit_run.cc](../app/src/main/cpp/nativevm/a64_cpu_jit_run.cc)
- 线程/TLS/信号/GC：
  [vm_thread.cc](../app/src/main/cpp/nativevm/vm_thread.cc)、
  [vm_signal.cc](../app/src/main/cpp/nativevm/vm_signal.cc)、
  [builtins_thread.cc](../app/src/main/cpp/core/builtins_thread.cc)
- JNI 表与 native 绑定：
  [native_jni_runtime.cc](../app/src/main/cpp/native_binding/native_jni_runtime.cc)、
  [native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc)
- 直执行回归：
  [direct_exec_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_exec_smoke.cc)、
  [direct_native_runtime_smoke.cc](../app/src/main/cpp/tests/nativevm/direct_native_runtime_smoke.cc)

## 10. 结论

最新代码已经把“普通模块直执行 + 加固/不支持模块 JIT”的混合路径做成了
默认能力，并实现了模块扫描、导入/JNI stub、混合调用和数据 token 改写。当前
不能算完成的部分主要是运行期正确性：直执行故障/信号、GC/挂起/取消、
C++ 非局部控制流、TLS 边界、原子内存模型和生命周期；这些正是后续 P0–P4
要补齐的内容。安全隔离和进程模型不在计划内；JIT 继续作为加固与兼容兜底
长期保留。
