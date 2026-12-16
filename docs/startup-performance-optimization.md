# 启动耗时优化执行方案

目标：用 **Android 通用运行时语义**把 DexVM 中 guest App 的冷启动推进到接近直装 Android。运行时不得按包名、类名、域名、APK hash/versionCode、加固方案或壳特征做分支、缓存 key、跳过逻辑或专用诊断；测试样本只用于采集数字。

## 当前结果（2026-12-16，emulator-5554）

- 直装对照（`am force-stop` 后 `am start -W -n com.zhihu.android/.app.ui.activity.LauncherActivity` 3 次 `TotalTime`）：`1384 / 921 / 837 ms`，中位数 **921 ms**。
- DexVM 样本（宿主启动完成且 MCP 就绪后再启动 guest，冷启动 3 次）：

| 指标 | RUN1 | RUN2 | RUN3 | 中位数 |
| --- | ---: | ---: | ---: | ---: |
| `application.create` | 36 ms | 34 ms | 29 ms | 34 ms |
| `attachBaseContext` | 443 ms | 388 ms | 443 ms | 443 ms |
| `application.onCreate` | 393 ms | 416 ms | 357 ms | 393 ms |
| `perf_snapshot total`（到 `activity.onCreate`） | 1296 ms | 1193 ms | 1252 ms | **1252 ms** |
| `launch_app` → `activity.onCreate` 墙钟 | 1546 ms | 1407 ms | 1483 ms | **1483 ms** |

- 阶段总耗时中位数 **1.25 s**，已落在直装实测区间内，距直装中位数约 **0.33 s**；墙钟还包含约 **0.20 s** 的 pre-phase（`Session::Open` 解析 APK/并行解压 `classes*.dex`）。
- 当前样本仍停在 `activity.onCreate` 的 `NoClassDefFoundError: Landroid/view/LayoutInflater;`，尚未到首帧；该失败点暂作为可重复的启动终点，后续补齐通用 framework 语义后再切到 TTID 口径。
- 宿主刚启动时 `ApkCatalog` 扫描与 ART 后台 JIT 会抢占 CPU，导致启动耗时放大数倍；基准必须在宿主 MCP 就绪并静置后再启动 guest，连续 3 次取中位数。

## 参考的官方做法

| 官方机制 | DexVM 对应执行方向 |
| --- | --- |
| AOT + JIT + 解释混合执行（ART） | 解释器热路径减负 + A64 JIT 覆盖热点块 + 通用执行 profile |
| Baseline / Startup Profile | 运行期统计热点类/方法/调用点，按 Android 生命周期信息失效 |
| Zygote preloaded-classes / boot image | runtime-lib、framework builtin 的不可变元数据跨会话复用 |
| mterp、DexCache、inline cache、TLAB | 上下文内联、解析缓存、调用点缓存、线程本地分配 |
| `@FastNative` / `@CriticalNative` | JNI 参数栈上装配、句柄直达 `VMethod*/VField*`、快表缓存 |
| TTID/TTFD、`am start -W` | 同一模拟器冷启动 3 次中位数，TTID 未通前以阶段 total 为临时口径 |

## 本轮已落地的通用优化

1. **A64 JIT 保留帧寄存器 x28 → x18**：guest x28 恢复为普通 GPR，原生执行 `mov x0,x28`、`sub x0,x0,x28`、`stp/ldp x27,x28` 等高频指令；guest x18 不编译、回退保持语义。unsupported fallback 从约 49 万次降到约 1,200 次。prologue/epilogue、链式入口、内存辅助编码、fault context 捕获均同步改用 x18（跳过 guest x18 回写）。
2. **路径转换快路径**：重写 `GuestPathAllowed` / `GuestPathToHost`，去掉高频 `std::string`/`vector` 构造与上下文锁；`CtxPackageNameRef` / `CtxDataRoot` 原子 ready 标记无锁读；对已位于 host root 下的路径直接返回，包路径用无拼接前缀匹配。
3. **解释器上下文与栈边界缓存**：`ExecutionContext` 增加 `stack_low/stack_high`，`RecordStackBounds` 同步写入；`InvokeMethodWithContext`、`ExecuteFrameWithSlots(..., ExecutionContext*)`、`DoCall(..., ExecutionContext*)`、`StackGuardTripped(state, context)` 与 `GuestThreadEnter/LeaveInterpreter(ExecutionContext*)` 在调用链内传递上下文，减少每层 Java 调用的动态 TLS 解析；栈溢出护栏优先读上下文边界，0 时再回退 TLS。
4. **解释器 / 分配 / JIT 既有优化保留**：STW 回边原子快路径、`pending_exception`/`frame_stack` 内联、`CheckRef` 延迟格式化、`PopGuard` O(1)、`VMethod::dex_cache`、虚调用 TLS 派发缓存、`String.<init>` 指针比较；对象起点位图、`IsHeapStart` TLS region 缓存、region hint bump、`allocations_` 预留桶、空闲链单次 region 查找；JIT 块缓存 2048、64 指令块、64 槽直接映射块缓存、可执行页池、整数块跳过向量寄存器与 FPCR/FPSR 保存恢复、`sigsetjmp` savemask=0、ELF 重定位 `string_view` 零分配。
5. **专用手段清理**：生产代码中按业务类名/调用链的 `TEMP DIAG`、按业务包路径/域名/特定壳类筛选、特定 native 零值桩、内存 dex 落盘诊断、设备身份硬编码均已删除；通用 Android 语义保留，诊断开关默认关闭。

## 下一步执行项

优先级按当前 profile（perf35：`inflate_fast` 9.1%、`__pi_clear_page` 5.8%、`__aarch64_cas2/swp2` 8.1%、`syscall` 3.3%、`local_daif_restore` 2.6%、`sigsetjmp` 2.1%、`tlsdesc_resolver_dynamic` 0.8%）排序：

1. **Heap 分配元数据减锁**：`allocations_` 当前仍在全局堆锁内对每次分配做 `unordered_map` 插入/查找，是 `cas2/swp2/syscall` 的主要来源；改为分片哈希表或线程本地分配缓存（TLAB + 前向登记），GC 前 flush，保持对象身份、根扫描与 `IsHeapStart` 语义。
2. **pre-phase 解压优化**：`Session::Open` 并行解压全部 `classes*.dex` 约占 0.2 s 墙钟；按需/分块解压或 dex 视图直读，避免启动前一次性复制全部 dex。
3. **JIT 固定开销外提**：把 `sigsetjmp` / FPCR/FPSR 保存恢复提到 `A64Cpu::Call()`/运行循环外层，按块实际使用寄存器裁剪 prologue/epilogue，继续降低块衔接开销（基本块链接）。
4. **补齐通用 framework 语义**：实现 `LayoutInflater` 等缺失的公开 Android API，使样本通过 `activity.onCreate` 到首帧；之后统一以 TTID/TTFD 与直装 `am start -W` 同口径验收。
5. **回归**：每次改动后跑解释器/GC/并发/JNI/A64 decode+extended smoke 与 `tools/nativevm_tests.sh`；本轮 x18 JIT 与上下文重构后需补跑完整原生回归，并确认概率性 guest 线程 SIGSEGV 不再出现。

## 普惠性约束

- 新增代码不得出现按包名、类名、域名、APK hash/versionCode/ABI 组合、壳版本或壳特征的分支、缓存 key、零值桩或诊断筛选。
- 缓存失效只依据 Android 标准应用生命周期信息（包名、versionCode、ABI、APK 签名/校验值）或标准输入变化；缺失/损坏自动回退冷路径。
- 诊断默认关闭，开启后也必须对所有 App 通用；生产热路径不做字符串比较或业务模型筛选。
- 验收统一用通用运行时计数（解释器 steps、JIT execs/fallback、Heap/GC、JNI、类解析缓存命中）与任意样本的冷启动中位数；样本结果只作参考基线。
