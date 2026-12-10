# APK 启动性能优化与兼容能力补齐清单（对照 Android/AOSP 官方逻辑）

> 生成日期：2026-12-10
>
> 适用范围：`com.dexvm.host`（宿主应用）、`libdexvm.so`（DEX VM / Guest Native Machine / Android Framework 语义层 / UI Bridge）及 APK 安装与会话启动全链路。
>
> 对照基准：Android 官方（AOSP Framework、ART 运行时、Bionic、Zygote、PackageManagerService、AssetManager2、Choreographer/ViewRootImpl、Binder）标准逻辑，与当前项目源码（[README.md](../README.md)、[runtime-capability-completion.md](runtime-capability-completion.md)、[demand_report/report.txt](../tools/demand_report/report.txt) 及 C++/Java 源码）逐项比对。

---

## 目录

- [1. APK 启动慢：对照 Android 官方机制的差距分析与优化方案](#1-apk-启动慢对照-android-官方机制的差距分析与优化方案)
  - [1.1 启动关键路径总览（官方 vs 当前 VM）](#11-启动关键路径总览官方-vs-当前-vm)
  - [1.2 五大核心层逐项对标与优化方案](#12-五大核心层逐项对标与优化方案)
  - [1.3 优化优先级路线图（P0 / P1 / P2）](#13-优化优先级路线图p0--p1--p2)
- [2. 部分 APK 无法启动：对照 Android 官方契约的能力缺口清单](#2-部分-apk-无法启动对照-android-官方契约的能力缺口清单)
  - [2.1 安装与包管理契约（PMS / ApkAssets / SplitCompat）](#21-安装与包管理契约pms--apkassets--splitcompat)
  - [2.2 运行时与语言模型（ART / ClassLoader / Concurrency / GC）](#22-运行时与语言模型art--classloader--concurrency--gc)
  - [2.3 组件生命周期、路由与 Binder IPC（ActivityThread / AMS）](#23-组件生命周期路由与-binder-ipcactivitythread--ams)
  - [2.4 Android Framework、持久化存储与系统服务](#24-android-framework持久化存储与系统服务)
  - [2.5 Guest Native（AArch64 / ELF / NDK / Bionic / JNI）](#25-guest-nativeaarch64--elf--ndk--bionic--jni)
  - [2.6 图形渲染管线、WebView 与窗口交互（Surface / Choreographer / IME）](#26-图形渲染管线webview-与窗口交互surface--choreographer--ime)
- [3. 诊断与量化观测建议](#3-诊断与量化观测建议)

---

## 1. APK 启动慢：对照 Android 官方机制的差距分析与优化方案

### 1.1 启动关键路径总览（官方 vs 当前 VM）

Android 官方能够做到秒级甚至数百毫秒冷启动，核心依靠 **“安装期预处理 + Zygote 预热孵化 + 汇编解释器/分层编译 + 硬件 VSync 按需重绘”**；而当前 `android-vm` 在每次点击启动时几乎将整套流程**同步冷启动重跑一遍**：

| 启动阶段 | Android 官方逻辑（AOSP / ART） | 当前 `android-vm` 现状 | 耗时差距根源 |
| --- | --- | --- | --- |
| **1. 进程与运行时底座** | `Zygote` 系统启动时已加载 `bootclasspath`、初始化基础类与只读共享页，App 启动直接 `fork()` + `COW` 复用。 | [RunApkLifecycleImpl](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L335-L395) 每次启动全新构造 `RuntimeContext`，重复执行 `RegisterBuiltins`、`RegisterFrameworkBuiltins`、重开并校验 `runtime.dex`。 | 每个 App 都要白白重做一次完整的 Boot 运行时装配。 |
| **2. APK / DEX / `.so` 加载** | `.vdex`/未压缩 `zipalign` DEX 直接 `mmap`；安装期 `installd` 已完成 `DexFileVerifier` 校验、生成 `TypeLookupTable` 与 `.art` App Image，并提前解压 `.so`（或页对齐直映）。 | [Session::Open](../app/src/main/cpp/apk_resources/session.cc#L263-L284) 整包 `ReadFile` 进内存、每次冷启重解压全部 `classes*.dex`，`DexFile::Open` 触发 [VerifyDexFile](../app/src/main/cpp/dex/dex_verify.cc#L347-L443) + [ParseTables](../app/src/main/cpp/dex/dex_file.cc#L204-L278) 双重全表扫描；`.so` 现场按需解压并用 `istreambuf_iterator` 逐字节读取。 | 多 DEX 商业包（如 18 个 DEX、100~200MB）冷启动 I/O、解压与全表扫描消耗数秒。 |
| **3. DEX 字节码执行** | `Nterp`/`mterp` 汇编解释器（寄存器直映、栈帧线性切分）+ `vtable` $O(1)$ 派发 + 热点方法 Baseline/Optimizing JIT；发布路径无全堆对象指针哈希校验。 | [ExecuteFrame](../app/src/main/cpp/core/interpreter.cc#L2714-L4006) 为 C++ 大 `switch` 解释器，每次调用堆分配 `std::vector frame.regs`，热路径执行 `CheckRef -> IsHeapStart` 哈希查堆与无条件 `snprintf`，虚调用线性扫 `dispatch_cache`，启动期默认开采样。 | 解释执行吞吐量比 ART `nterp`/JIT 低 1~2 个数量级，高频调用下 CPU 成为绝对瓶颈。 |
| **4. Guest Native（.so）** | 目标 ABI 原生直跑（或按页/模块共享代码页）。 | 虽默认启用 AArch64 JIT（[a64_cpu.h](../app/src/main/cpp/nativevm/a64_cpu.h#L50-L53)），但每 `A64Cpu` 仅限 512 个块（FIFO 淘汰）、无块链接（Block Chaining），`A64BlockCacheEnabled()` 默认 `false`，遇未覆盖指令退回 boundary/单步。 | 加固/大型 `.so` 初始化出现大量 code cache 抖动与退回开销（商业 APK 复核曾高达 ~107 秒）。 |
| **5. UI 测量布局与出画** | `Choreographer` 监听硬件 VSync，仅当 `requestLayout()`/`invalidate()` 置脏时执行一次 `performTraversals`（`DisplayList` 仅重录脏节点），静止时零轮询。 | [device_exam.cc](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc#L2719-L2768) 每 50ms tick 多次整树 `BuildSnapshotFromGuest` + `DiffSnapshots` + 双次 `PerformTraversals` + `exporter()`；[GuestSessionPump.java](../app/src/main/java/com/dexvm/host/runtime/GuestSessionPump.java#L32-L51) 每 200ms 轮询拉帧；字段读取反复线性查表。 | 首帧多出 0~200ms 轮询延迟，动画/滚动时重复遍历与线性查字段严重吃 CPU。 |

---

### 1.2 五大核心层逐项对标与优化方案

#### 一、DEX 解释器与调用派发层（对照 ART `Nterp` / `ArtMethod` / `DexCache`）

| 差距点 | Android 官方逻辑（ART） | 当前 `android-vm` 源码位置与影响 | 优化改造方案 |
| --- | --- | --- | --- |
| **热路径对象指针合法性校验** | Release/常规 ART 不在每条字节码做全堆指针登记表查找（依赖硬件 `SIGSEGV` 空指针信号与强类型校验器）。 | [interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L193-L200)、[heap.cc](../app/src/main/cpp/memory/heap.cc#L195-L197) 中每次虚调用、`iget`/`iput`、`aget`/`aput`、`sget-object`、`check-cast` 都调 `CheckRef -> Heap::IsHeapStart(obj)` 做 `std::unordered_map` 哈希查找。 | 仅在调试/CheckJNI 构建开启精确 `IsHeapStart`；常规路径降级为 `Heap::IsHeapPointer()`（region 范围整数比较）或省略。 |
| **字段读取热路径格式化诊断字符串** | 错误信息仅在真正抛异常时延迟拼接。 | [interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L3446-L3453)、[interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L3578-L3584) 每次 `iget-object` / `sget-object` 无条件执行 `std::snprintf(note, sizeof(note), ...)`。 | 立即将该 `snprintf` 移入 `CheckRef` 失败分支内部（仅失败时格式化）。 |
| **方法调用栈帧分配** | ART 在当前线程的连续托管栈（`ManagedStack` / `ShadowFrame` 栈式线性分配器）上直接下移 `SP` 切分帧，零 `malloc/free`。 | [interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L2534-L2545) 每次 `InvokeMethod` 构造 `Frame` 并 `frame.regs.assign(...)` 进行 C++ 堆内存分配与释放。 | 为每个 `GuestTask` 预分配连续线性寄存器栈（arena stack buffer），方法调用仅递增/递减游标，消除每帧堆分配。 |
| **虚方法派发（`vtable` / `IMT`）** | ART `LinkMethods` 为每个虚方法固定 `method_index_`，`invoke-virtual` 直接 `recv->klass->vtable_[idx]`（$O(1)$）；`invoke-interface` 走 43 槽固定 IMT + 冲突桩。 | [interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L1035-L1050)、[vm_types.h](../app/src/main/cpp/core/vm_types.h#L149-L152) 中 `DoCall` 线性扫描上限 64 项的 `dispatch_cache`，未命中则沿父类和接口闭包逐一比较字符串签名。 | 在 `VMethod` 中持久化 `vtable_index`，`invoke-virtual` 改为 $O(1)$ 数组直取；`invoke-interface` 引入固定槽 IMT 或单态/多态内联缓存（PIC）。 |
| **解释器分发与指令 Quickening** | ART `Nterp` 用汇编将指令直接映射为跳转表偏移；早期 Dalvik/ART 结合 `quickening` 将已解析的 `iget`/`iput`/`invoke` 原地重写为带直接偏移/索引的快指令。 | [interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L2746-L4006) 为单一大 `switch`，且启动期默认开启 `SetGuestMethodProfile(true)`（[runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L466)），每次调用执行原子交换。 | 1) 默认关闭启动期 `MethodProfileGuard` 与 200ms 采样线程；<br>2) 改用 **Computed-Goto（threaded interpreter）** 与 **Bytecode Quickening**（缓存字段偏移与方法索引，跳过重复 `DexCache` 查表）；<br>3) 为热点 DEX 方法引入轻量 Baseline JIT。 |

#### 二、包解析、安装预优化与类加载层（对照 `installd` / `vdex` / `Zygote`）

| 差距点 | Android 官方逻辑（AOSP / ART） | 当前 `android-vm` 源码位置与影响 | 优化改造方案 |
| --- | --- | --- | --- |
| **Zygote 进程预热机制** | `Zygote` 预加载 `bootclasspath` 与常见类元数据、预初始化基础设施，新 App `fork` 后直接共享只读内存页。 | [runtime_contract.cpp](../app/src/main/cpp/contract/host_jni/runtime_contract.cpp#L335-L395) 每个 App 启动均重新构建 `RuntimeContext`、重解析 `runtime.dex` 并重复注册全部内建类与 Render 管线。 | 在宿主进程内维护只读的 **Boot 运行时模板**（共享已解析的 `runtime.dex` `DexFile`、只读 `VClass`/`VMethod`/`VField` 描述元信息），新 `AppProcess` 仅克隆可写 `static_storage` 与状态槽。 |
| **安装期 DEX 解压与校验前置（`.vdex` 模式）** | `installd` 在安装/首次优化时解压并校验 DEX 结构，生成 `.vdex`；后续启动直接 `mmap(PROT_READ)`，跳过校验与解压。 | [session.cc](../app/src/main/cpp/apk_resources/session.cc#L263-L284)、[dex_verify.cc](../app/src/main/cpp/dex/dex_verify.cc#L347-L443) 每次启动整包读 APK、逐个 `Inflate` DEX、再执行全量 `VerifyDexFile` 与 `ParseTables` 双重扫描；`~Session()` 还将字节塞入全局 `RetiredBytes()` 长期驻留。 | 1) `Session::Open` 立即复用同文件已有的 `LoadZipBytes`（`mmap` 零拷贝）；<br>2) 在 `install_app` 阶段解压目标 DEX 落盘缓存并记录校验指纹，启动时直接 `mmap` 映射并跳过 `VerifyDexFile`；<br>3) 按 `AppProcess` 生命周期回收已卸载的 DEX 映射，清理全局 `RetiredBytes()`。 |
| **`TypeLookupTable` vs 启动建全表** | ART `.vdex`/`.odex` 自带预计算的 `TypeLookupTable`，按类名哈希直接 $O(1)$ 定位 `(dex_file, class_def_idx)`，零运行时全表解码。 | [dex_file.cc](../app/src/main/cpp/dex/dex_file.cc#L712-L728)、[loader_registry.h](../app/src/main/cpp/classpath/loader_registry.h#L293-L305) 首次查找类时全量解码该 DEX 所有 `class_defs` 描述符并构建 `unordered_map`，多 DEX 顺序线性遍历。 | 1) 未建外部索引前，直接利用 DEX `class_defs` 按 `class_idx` 升序排列的特性做 **原位二分查找**（零建表开销）；<br>2) 安装期生成全局统一的 `TypeLookupTable`（`descriptor -> (dex_idx, class_def_idx)`）持久化索引文件。 |
| **按需懒解析 DEX 表与成员索引** | ART 按偏移直接映射只读 DEX 段（`StringId`/`TypeId`/`MethodId`/`FieldId`），无需在 `Open` 时拷贝构造巨型 `std::vector`。 | [dex_file.cc](../app/src/main/cpp/dex/dex_file.cc#L204-L278) `ParseTables` 在打开每个 DEX 时就全量解析分配 `proto_ids`/`field_ids`/`method_ids`/`class_defs` 向量；[class_linker.cc](../app/src/main/cpp/core/class_linker.cc#L876-L946) 线性搜索成员；[intern_table.cc](../app/src/main/cpp/core/intern_table.cc#L14-L17) 查找临时构造 `std::u16string`。 | 将 ID 表改为基于 `mmap` 指针的零拷贝访问；为 `VClass` 成员建立轻量哈希/排序索引；为反射 `getMethod`/`getField`（[builtins_reflect.cc](../app/src/main/cpp/core/builtins_reflect.cc)）加缓存；`InternTable` 开启 C++20 透明哈希查找。 |

#### 三、Guest Native（AArch64）执行与 `.so` 加载层

| 差距点 | Android 官方逻辑 | 当前 `android-vm` 源码位置与影响 | 优化改造方案 |
| --- | --- | --- | --- |
| **`.so` 预提取与 `mmap` 加载** | Android M+ 支持 `extractNativeLibs=false`（页对齐 `mmap` 直映 APK），否则由 `installd` 在安装期提取 `.so` 到 `nativeLibDir`。 | [device_exam.cc](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc#L252-L292) 在首次 `System.loadLibrary` 时现场读取解压写盘；[native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc#L930-L936) 用 `std::istreambuf_iterator` 逐字节读入 `std::vector`。 | 在 `install_app` 阶段预先提取目标 ABI 的 `.so` 到 `nativeLibDir`；`LoadGuestNativeLibrary` 改用 `mmap` 或 `fstat + pread` 批量读入。 |
| **AArch64 JIT 代码缓存与块链接** | 原生 JIT 按模块/页管理代码缓存，基本块间通过直接跳转指令链接（Block Chaining），减少调度环切回。 | [a64_cpu_jit.cc](../app/src/main/cpp/nativevm/a64_cpu_jit.cc#L39) 每个 `A64Cpu` 实例限制 512 个块且按 FIFO 淘汰（大型加固库初始化耗时可达百秒级）；[a64_cpu.h](../app/src/main/cpp/nativevm/a64_cpu.h#L33-L36) 中 `A64BlockCacheEnabled()` 默认关闭，遇未编译指令跌落单步 `Step()`。 | 1) 扩大 code cache 上限（LRU 淘汰）并按 Guest 模块共享已生成原生块；<br>2) 引入直接分支 **Block Chaining**；<br>3) 补充高频 scalar FP/原子/系统计数指令原生 JIT 支持；<br>4) 默认开启解码块缓存兜底。 |

#### 四、内存布局、GC 与线程并发层（对照 ART `RegionSpace` / `Mirror` / `Thread`）

| 差距点 | Android 官方逻辑（ART） | 当前 `android-vm` 源码位置与影响 | 优化改造方案 |
| --- | --- | --- | --- |
| **对象布局与全堆元数据** | ART 对象紧凑对齐（基本类型 1/2/4/8B，引用字段集中前排并记录 `num_reference_instance_fields_`）；GC 标记状态存储在独立 `MarkBitmap` 而非全堆哈希表。 | [heap.cc](../app/src/main/cpp/memory/heap.cc#L85-L131)、[heap.cc](../app/src/main/cpp/memory/heap.cc#L250-L273) 每次 `Alloc` 和 `Sweep` 都维护/重建 `std::unordered_map allocations_`；[class_linker.cc](../app/src/main/cpp/core/class_linker.cc#L155-L158)、[class_linker.cc](../app/src/main/cpp/core/class_linker.cc#L1131) 规定所有字段和数组元素统一占 8 字节，导致内存膨胀数倍。 | 1) 用基于 Region 的连续页元数据/Bitmap 替代 `allocations_` 哈希表；<br>2) 实现按实际宽度存储的紧凑数组（`byte[]` 1B、`char[]` 2B、`int[]` 4B）与紧凑字段布局（引用字段前置分组，加速 GC 扫描）。 |
| **多核线程并发模型** | ART 每个 Java `Thread` 映射一个真实 OS `pthread`，多核真并发执行，通过 Checkpoint / Safepoint 协同 STW GC。 | [scheduler.cc](../app/src/main/cpp/coroutine/scheduler.cc#L27-L31) 为单 Carrier 协作式调度（所有 `GuestTask` 挤在 1 个线程串行跑），无法利用多核加快启动期并发初始化。 | 升级为多 Carrier 线程池调度（配合安全点暂停机制），释放网络、解码、后台初始化任务的并行能力。 |

#### 五、资源查询、LayoutInflater 与 UI 帧同步层（对照 `AssetManager2` / `Choreographer` / `ViewRootImpl`）

| 差距点 | Android 官方逻辑（AOSP） | 当前 `android-vm` 源码位置与影响 | 优化改造方案 |
| --- | --- | --- | --- |
| **Zip 目录与 `ResTable` 索引** | `ApkAssets` 启动一次性索引 Zip 条目并加载 `resources.arsc` 二分/表映射，不做重复扫描。 | [session.cc](../app/src/main/cpp/apk_resources/session.cc#L375-L410)、[session.cc](../app/src/main/cpp/apk_resources/session.cc#L1222-L1233) 每次读资源/asset 都重扫整个 Zip 中央目录，按名查 ID 线性扫所有 chunks。 | 在 `ZipBytes` 中缓存 `entry_name -> offset/size` 哈希表；为 `ResTableData` 建立资源名查 ID 索引。 |
| **`LayoutInflater` 预解析缓存与框架字段偏移** | `ResourcesImpl` 缓存已加载的 `XmlBlock`；Java `View` 字段直接通过固定布局偏移读写。 | [framework_inflate.cc](../app/src/main/cpp/core/framework_inflate.cc#L1485-L1490) 每次 `InflateLayout` 重读并重解 `XmlResEvent`；[render.cc](../app/src/main/cpp/framework/render.cc#L99-L124) 与 [ui_bridge_protocol.cc](../app/src/main/cpp/bridge/ui_bridge_protocol.cc#L97-L122) 每节点调数十次 [FindInstanceField](../app/src/main/cpp/model/object_access.h#L11-L27) 线性遍历字符串。 | 1) 按 `(apk_path, layout_res_id)` 缓存解析后的 `XmlResEvent`；<br>2) 对 `View`/`ViewGroup`/`TextView` 等核心字段建立一次性静态偏移表，降至 $O(1)$ 访问。 |
| **VSync 事件驱动替代双端轮询** | `ViewRootImpl.scheduleTraversals()` 仅在脏位触发时随 VSync 执行一次 traversal；静止时 0 开销。 | [device_exam.cc](../app/src/main/cpp/diagnostics/device_exam/device_exam.cc#L2719-L2768) 每 50ms 轮询并重复 3 次整树遍历（两次 `BuildSnapshotFromGuest` + 一次 `exporter()`）和双次 `PerformTraversals`；[GuestSessionPump.java](../app/src/main/java/com/dexvm/host/runtime/GuestSessionPump.java#L32-L51) 每 200ms 轮询拉帧；[MainActivity.java](../app/src/main/java/com/dexvm/host/ui/MainActivity.java#L500-L501) 每次冷启同步调 `HostServiceSnapshot.push`。 | 1) 取消循环内探测式 `BuildSnapshotFromGuest`，改为仅由 View 脏位触发单次 `PerformTraversals` 并合并导出；<br>2) 宿主端去掉 200ms 轮询，改为 VM 产帧后立即唤醒通知（配合 `Choreographer` 16.6ms 节流）；<br>3) 静态宿主服务真值改为进程级缓存。 |

---

### 1.3 优化优先级路线图（P0 / P1 / P2）

1. **P0（低风险、立竿见影，对照官方去掉明显非必要热路径浪费）**
   - 移除 `iget-object`/`sget-object` 无条件 `snprintf`；常规运行关闭逐条 `IsHeapStart` 哈希查堆与启动期 `SetGuestMethodProfile(true)`；`InternTable::Lookup` 启用透明查找。
   - `Session::Open` 改 `mmap`、`LoadGuestNativeLibrary` 去掉 `istreambuf_iterator`；增加 `ZipBytes` 中央目录索引、`InflateLayout` AXML 缓存与核心 View 字段偏移表；消除会话 loop 重复整树遍历，把 `GuestSessionPump` 200ms 轮询改为事件唤醒；静态 `HostServiceSnapshot` 进程级缓存。
   - 安装期预提取目标 ABI `.so` 与 `classes*.dex` 并记录校验指纹，跳过启动期重复解压与 `VerifyDexFile`。
2. **P1（核心执行引擎对齐 ART 主链）**
   - 解释器改为线程线性寄存器栈 + `vtable_index` $O(1)$ 派发 + Computed-Goto + Bytecode Quickening。
   - AArch64 JIT 扩大并跨线程共享 code cache、实现 Block Chaining 与高频标量 FP/原子指令覆盖。
   - 实现进程内 Boot `runtime.dex` / 内建元数据预热复用（类 Zygote 共享模板）与原生 DEX 二分/哈希查类（`TypeLookupTable`）。
3. **P2（架构级对标 ART 终态）**
   - 紧凑对象/数组布局（1/2/4/8B 按真实宽度）+ 引用集中前置 + 页级 MarkBitmap（替换全堆 `unordered_map`）。
   - 多 Carrier 线程池真并发 + Safepoint STW GC + 热点 DEX 方法 Baseline JIT。

---

## 2. 部分 APK 无法启动：对照 Android 官方契约的能力缺口清单

> 根据 [demand_report/report.txt](../tools/demand_report/report.txt) 与 [runtime-capability-completion.md](runtime-capability-completion.md#L82-L83) 的静态扫描，商业 APK 引用的 1253 个 `android.*` 类中最新基线仍存在 **626 个类、7959 个成员未覆盖**（类覆盖率 50.0%、成员名覆盖率 30.9%）。下面按 Android 官方系统子系统契约分类列出阻断启动的关键缺失能力。

### 2.1 安装与包管理契约（PMS / ApkAssets / SplitCompat）

| 缺失能力（对照 AOSP） | 常见启动失败表现 | 现状与需补充内容 |
| --- | --- | --- |
| **Multi-APK / Split APKs（App Bundle / `.apks` / `.xapk`）** | 找不到目标 ABI `.so`（`UnsatisfiedLinkError`）、找不到资源/语言包（`Resources$NotFoundException`）。 | AOSP `AssetManager2` 支持同时挂载 `base.apk` 与多个 split APK，合并代码路径、native 库路径与 `ResTable`。当前 `install_app` 与 `Session` 仅支持单 APK，需支持 Split 集合联合解析与加载。 |
| **ZIP64 与大包中央目录解析** | 超过 65535 个条目或大中央目录 APK 在 `ParseApk` 直接报错失败。 | [session.cc](../app/src/main/cpp/apk_resources/session.cc#L734-L756) 仅解析标准 32 位 EOCD（`entry_count` 为 `uint16_t`），需对照标准 ZIP 规范补充 ZIP64 EOCD locator 解析。 |
| **Theme 属性 `?attr/`、Style 继承链与 `AttributeSet` / `TypedArray`** | `LayoutInflater` 填充 Material / AppCompat 组件时抛 `"requires Theme.AppCompat"` 或 `InflateException`，自定义 View 读取属性全为 0/null 崩溃。 | AOSP `Theme.obtainStyledAttributes` 按 *行内属性 -> style -> defStyleAttr -> defStyleRes -> Theme 默认* 链式解析。当前 [session.cc](../app/src/main/cpp/apk_resources/session.cc#L1378-L1381) 对 `0x02` 属性直接报错；[framework_inflate.cc](../app/src/main/cpp/core/framework_inflate.cc#L909)、[framework_inflate.cc](../app/src/main/cpp/core/framework_inflate.cc#L1318-L1322) 中 `CtxObtainStyledAttributes` 返回零值 `TypedArray` 且传给构造器/Factory 的 `AttributeSet` 为 `null`。 |
| **PMS 组件元数据、签名证书与安装状态投影** | 启动期路由（ARouter）、三方 SDK/风控调用 `getPackageInfo(GET_SIGNING_CERTIFICATES / GET_META_DATA)`、`queryIntentActivities`、`getInstallerPackageName` 失败或校验不通过退出。 | 需对齐 AOSP `PackageParser` / `PackageManager` 完整返回 `ResolveInfo`、`ActivityInfo`、`ServiceInfo`、`SigningInfo`、多签名链以及 `ApplicationInfo.sourceDir` 等只读 VFS 路径一致性。 |

---

### 2.2 运行时与语言模型（ART / ClassLoader / Concurrency / GC）

| 缺失能力（对照 ART / Libcore） | 常见启动失败表现 | 现状与需补充内容 |
| --- | --- | --- |
| **完整 `java.lang.invoke`（DEX `038`~`041` `invoke-custom` / `MethodHandle`）** | 现代 Kotlin/Java 8+ 字节码（Lambda、StringConcat、Record `ObjectMethods`、`VarHandle` 非支持形态）抛 `UnsupportedOperationException` 或 `NoSuchMethodError`。 | [interpreter.cc](../app/src/main/cpp/core/interpreter.cc#L1310-L1504) 仅覆盖部分 `VarHandle` 和 `MethodHandle` marker 形状。需完整支持 `CallSite`/`LambdaMetafactory`/`MethodHandles.Lookup` 适配器链。 |
| **ClassLoader 内部字段布局与热修/加壳反射兼容** | 加固壳（如 `libDexHelper.so`、`libbangcle_crypto_tool.so` 等）或 Tinker/Qigsaw 在 `attachBaseContext` 反射修改 `LoadedApk.mClassLoader`、`BaseDexClassLoader.pathList`、`DexPathList.dexElements` 或调用隐藏 native 方法失败。 | 需与 AOSP `LoadedApk` / `ActivityThread` / `BaseDexClassLoader` / `DexPathList` / `Element` / `DexFile` 内部字段名称与反射接口对齐，并支持 `DelegateLastClassLoader` 与动态 DEX 插入/替换的完整语义。 |
| **Java 核心库：NIO / TLS / `AndroidKeyStore` / ICU** | Netty/OkHttp/Cronet/Kotlin Coroutines 初始化缺类死锁；首屏 HTTPS（HTTP/2 ALPN / Conscrypt）握手失败；本地 Token 使用 `AndroidKeyStore` 加密失败；`android.icu.*` 日期数字格式化崩溃。 | 补齐 `java.nio.channels`（`Selector`/`SocketChannel`/`FileChannel.map`）、`ForkJoinPool`、`Conscrypt`（ALPN + `AndroidCAStore`）、`AndroidKeyStore`（`KeyPairGenerator`/`Cipher`）与 `android.icu.util.ULocale` 等高频缺口。 |
| **`Reference` 家族 GC 清理与 `ReferenceQueue`（`ReferenceProcessor`）** | 图片/内存缓存库（Glide、Fresco、LeakCanary、WeakHashMap）长期无法回收触发 256MB OOM，或依赖弱引用回调清理的状态机失效。 | [gc.cc](../app/src/main/cpp/core/gc.cc#L18-L125) 目前将 `Reference.referent` 视为强引用，未实现 `SoftReference`/`WeakReference`/`PhantomReference` 清除与 `ReferenceQueue` 入队唤醒，需对齐 ART `ReferenceProcessor`。 |

---

### 2.3 组件生命周期、路由与 Binder IPC（ActivityThread / AMS）

| 缺失能力（对照 AOSP） | 常见启动失败表现 | 现状与需补充内容 |
| --- | --- | --- |
| **多 Activity 任务栈与隐式 `Intent` 路由** | SplashActivity 启动页无法跳主界面、Deep Link 隐式 `Intent` 找不到目标、`launchMode`（`singleTask`/`singleTop`/`singleInstance`）行为异常、`startActivityForResult` / `ActivityResultLauncher` 无回调。 | 对照 AOSP `ActivityThread` / `ActivityTaskManager` 补齐 `Intent` filter 匹配、完整 Activity 回退栈与多窗口生命周期流转（`onNewIntent`、`onActivityResult`、`onSaveInstanceState`）。 |
| **APK 内多 `android:process` 子进程与跨进程 Binder** | 商业 APK 启动期拉起 `:push`/`:remote`/`:web` 独立 `android:process` 服务或依赖跨进程 `ContentProvider` 时，因无法建立连接永远卡在等待 `onServiceConnected`。 | 当前 `AppProcessManager` 仅隔离不同 Guest App，且 `ServiceRuntime` 明确不支持跨进程 Binder（[runtime-capability-completion.md](runtime-capability-completion.md#L862)）。需支持同 APK 多逻辑子进程实例化，以及跨逻辑进程 `Binder` 代理、`Parcel` 对象/FD 传输与 `linkToDeath`。 |
| **广播分发与 Foreground Service 联动** | 依赖静态/动态 `BroadcastReceiver`（尤其是系统粘性广播 `CONNECTIVITY_CHANGE`、`BATTERY_CHANGED`）唤醒初始化模块时永远等不到通知；前台服务因未联动通知报错。 | 补齐 `BroadcastReceiver` 全生命周期与系统状态变化广播投递；将 `ServiceRuntime` 的 `startForeground` 与宿主通知桥完整联动。 |

---

### 2.4 Android Framework、持久化存储与系统服务

结合 [demand_report/report.txt](../tools/demand_report/report.txt) 与源码实现排查，以下缺口直接阻断启动与首页加载：

| 缺失能力 | 源码/报告现状 | 对 APK 启动的致命影响 |
| --- | --- | --- |
| **SQLite 真实存储引擎（极其关键）** | [SQLiteDatabase.java](../runtime-libs/src/main/java/android/database/sqlite/SQLiteDatabase.java#L14-L23) 当前**为空门面**：`execSQL` 只记录 SQL 不执行、`query`/`rawQuery` 永远返回空 `MatrixCursor`、`insert` 固定返回 `1`。 | Room、GreenDAO、WCDB、SQLiteOpenHelper 在启动期建表、版本检查、读取账户/配置/首屏缓存时，因读不到刚写入数据或 Room integrity check 失败而直接崩溃。需接入真实 `libsqlite3` + `CursorWindow`。 |
| **高频未覆盖 UI 控件、动画与 Drawable** | `demand_report` 显示 `RelativeLayout`、`ScrollView`、`HorizontalScrollView`、`EditText`、`ProgressBar`、`SeekBar`、`Spinner`、`CheckBox`、`RadioButton`、`ViewStub`、`OverScroller`、`AnimatorSet`、`VectorDrawable`、`RippleDrawable`、`Gradient`、`ClickableSpan` 等大量缺口。 | `LayoutInflater` 填充真实商业布局即抛 `InflateException` / `NoSuchMethodError`；自定义容器在 `onCreate` 或首帧 `measure` 崩溃；隐私弹窗协议链接无法渲染/点击。 |
| **核心系统服务（`getSystemService`）真值与回调** | `ConnectivityManager`（完整 `NetworkCallback`）、`TelephonyManager`、`WifiManager`、`LocationManager`、`AudioManager`、`StorageManager`、`AppOpsManager`、`JobScheduler`、`AlarmManager`、`AccountManager`、`UserManager`、`DisplayManager`、`BatteryManager`、`FingerprintManager`/`Biometric`。 | 商业 App 启动期密集初始化网络监控、风控设备信息、保活调度、定位、账户登录态与权限检查，接口返回 `null` 或缺方法即触发异常中止。 |

---

### 2.5 Guest Native（AArch64 / ELF / NDK / Bionic / JNI）

| 缺失能力（对照 AOSP Bionic / ART JNI） | 常见启动失败表现 | 现状与需补充内容 |
| --- | --- | --- |
| **AArch64 EL0 ISA、浮点边界与 JIT 全闭环** | 遇到未覆盖编码触发 `SIGILL`；商业 APK 复核显示加固初始化出现超时与返回异常（`a64.jit` 仍为 `GAP`）。 | 补齐浮点全部舍入模式、DN/FZ、NaN payload、SM3/SM4/SVE（与 `AT_HWCAP` 诚实对齐）及 acquire/release 原子边界；闭环 JIT 异常栈帧（frames）与 safepoint。 |
| **Guest Native 浮点返回与超限栈传参** | 调用返回 `float`/`double` 的 native JNI 方法直接失败（[native_manager.cc](../app/src/main/cpp/native_binding/native_manager.cc#L1115-L1118) 报 `"nativevm: floating native return unsupported"`）；超过 6 个显式 GPR + 8 栈槽或 >8 个 FPR 参数失败。 | 补齐 AArch64 `v0/s0/d0` 浮点返回值解码及超限栈传递参数支持。 |
| **平台 NDK 库、ELF 符号版本与 `dl_iterate_phdr`** | 音视频、游戏、地图、OCR/AI 库因缺少 `libandroid.so`（`AAssetManager_*`/`ANativeWindow_*`/`ALooper_*`/`AChoreographer_*`）、`libmediandk.so`、`libOpenSLES.so`、`libvulkan.so` 而 `dlopen` 失败；C++ 异常展开或崩溃采集 SDK 因缺少 `dl_iterate_phdr` / `DT_VERSYM` 报错退出。 | 补齐 `libandroid.so` 与多媒体 NDK 符号、ELF GNU symbol versioning、isolated class-loader namespace、`dl_iterate_phdr` Guest 视图及完整 `libc++_shared.so` RTTI/locale 矩阵。 |
| **Bionic Syscall、网络边界与 `/proc` 视图** | `MMKV`/`DataStore` 读写异常；`OkHttp`/`tquic` 网络超时；风控/加固读取 `/proc` 节点或调用冷门 syscall 返回 `ENOTSUP` 退出。 | 1) 补齐 `flock`/`fcntl(F_SETLK)` + `MAP_SHARED` 文件锁语义；<br>2) 完善非阻塞 `connect(EINPROGRESS)`、`EPOLLET`、`getsockopt(SO_ERROR)` 与非空 sigmask 的 `ppoll`/`epoll_pwait2`、`openat2(RESOLVE_NO_SYMLINKS)`、`close_range(CLOSE_RANGE_UNSHARE)`、`prctl`；<br>3) 补齐 `/proc/cpuinfo`、`/proc/meminfo`、`/proc/stat`、`/proc/self/{cmdline,exe,auxv}` 只读投影与动态权限状态机。 |
| **JNI 完整线程附着与规范兼容** | 后台 native `pthread` 调用 `AttachCurrentThread` 后句柄泄漏或跨线程报错；图像/音频库调用 `GetPrimitiveArrayCritical`/`NewDirectByteBuffer` 失败。 | 完善每 `GuestThread` 独立的 `JNIEnvExt` 生命周期与 `DetachCurrentThread` 清理、独立 `CheckJNI` 开关矩阵与完整 DirectBuffer/Critical 语义。 |

---

### 2.6 图形渲染管线、WebView 与窗口交互（Surface / Choreographer / IME）

| 缺失能力（对照 Android HWUI / BufferQueue / Input） | 常见启动失败表现 | 现状与需补充内容 |
| --- | --- | --- |
| **真实 GPU `Surface` / `BufferQueue` / `TextureView` 管线** | 游戏、播放器、直播、地图、Flutter/Unity/Cocos 引擎启动即黑屏、EGL 创建失败或崩溃。 | 当前仅有 CPU Bitmap/SurfaceTexture 骨架（[runtime-capability-completion.md](runtime-capability-completion.md#L144-L145)）。需对照 Android `BufferQueue` 模型在宿主建立 `GuestSurfaceHost`，打通 `ANativeWindow` -> 宿主 `Surface` / `SurfaceTexture` GPU 纹理直连与 fence handoff。 |
| **真实 `WebView` 宿主桥接** | Hybrid App、H5 活动开屏、第三方 OAuth 登录网页白屏无响应。 | 当前仅做状态机校验，需将 Guest `WebView`/`CookieManager`/`WebViewClient`/`@JavascriptInterface` 完整桥接到宿主真实 `android.webkit.WebView`。 |
| **完整 IME、方向重建与无障碍双向流** | 中文输入法联想（composition）不可用；横竖屏切换（`setRequestedOrientation`）无效；无障碍节点动作缺失。 | 对齐宿主 `InputConnection`（composition/selection）、窗口方向变化重建回调与完整 `AccessibilityNodeProvider` 事件流。 |

---

## 3. 诊断与量化观测建议

排查具体 APK“为什么慢”与“为什么起不来”时，建议按以下顺序收集现场证据：

1. **开启/查看启动阶段耗时与异常日志**：
   ```bash
   adb logcat -s DexVmProgress DexVmClassLoad DexVmNative DexVmFindMiss DexVmDefineFail DexVmThrow DexVmUiBridge
   ```
   - `DexVmProgress`：查看各阶段（`frameworkState` / `application` / `providers` / `activity` / `firstFrame`）毫秒级耗时分布与卡死点；
   - `DexVmClassLoad`：定位耗时超过 `50 ms` 的顶层 `FindClass`（类加载雪崩根因）；
   - `DexVmNative`：定位单次执行超过 `100 ms` 或失败的 Guest `.so` native 方法与步数/PC；
   - `DexVmFindMiss` / `DexVmDefineFail` / `DexVmThrow`：直接定位缺失的类、方法或未捕获异常堆栈。
2. **排查加固 / JNI 静默错误**：
   - 使用诊断构建参数编译宿主以输出有界 JNI 调用链轨迹（会明显拖慢启动，仅用于归因）：
     ```bash
     ./gradlew :app:assembleDebug -PdexvmCallDiagnostics=true
     ```
3. **验证运行时基础能力基线**：
   - 执行能力探针脚本查看当前环境基线与 `GAP` 项（报告输出于 `build/reports/runtime-completion/latest.log`）：
     ```bash
     COMPLETION_DEVICE=emulator-5554 ./tools/runtime_completion_tests.sh
     ```
4. **评估新目标 APK 的 Framework API 缺口**：
   - 使用 [tools/demand_report/extract_android_demand.py](../tools/demand_report/extract_android_demand.py) 对目标 APK 执行静态需求扫描，优先补齐 `startup_freq` 排名前列的缺失 `android.*` 类与成员。
5. **常见启动故障快速归因对照**：
   - **卡在原生初始化（100 秒级无首帧）**：查看 `DexVmNative` 与 `DexVmProfile`，重点检查 native JIT 块淘汰率、boundary 退回比例及 JNI 调用失败（`FindClass`/`GetFieldID` 返回 null 或返回默认值 `0`）。
   - **刚启动即闪退 / `ClassNotFoundException` / `NoSuchMethodError`**：查看 `DexVmFindMiss`、`DexVmDefineFail`、`DexVmThrow`，核对是否命中缺失的 Framework 类、未实现的 `invoke-custom`/`MethodHandle`、或加固壳修改 `ClassLoader` 反射路径。
   - **数据库或布局阶段报错退出**：检查是否触发 [SQLiteDatabase.java](../runtime-libs/src/main/java/android/database/sqlite/SQLiteDatabase.java#L14-L23) 空查询返回、或 [framework_inflate.cc](../app/src/main/cpp/core/framework_inflate.cc#L1318-L1322) `?attr/`/`obtainStyledAttributes` 零值导致控件构造失败。
   - **无报错但永久停在启动页 / 白屏**：查看 `DexVmProgress` 最后停留的 phase，排查是否等待未拉起的 `android:process` 子进程服务、未触发的网络/系统粘性广播，或使用了仅骨架化的 `SurfaceView`/`TextureView`/`WebView`。
