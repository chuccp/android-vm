# VM-Host Seam 合规整改清单

> 状态：待实施
>
> 日期：2026-12-11
>
> 依据：[`vm-host-seam-architecture.md`](vm-host-seam-architecture.md)（LOCKED v1.5）。
> 本文只列实现侧整改，不修改任何锁定条款；若整改需要改变锁定项，必须按该文 §16
> 提交独立修订记录并升级版本。
>
> 范围：`app/src/main/cpp`、`runtime-lib`、`app/src/main/cpp/core/builtin_classes.def`
>
> 不在范围：多 Carrier GMP 调度切换、UI/Scene 可观察行为变更、文档层修订。

## 0. 结论摘要

| 编号 | 问题 | 违反条款 | 优先级 |
| --- | --- | --- | --- |
| P0-1 | `builtin_classes.def` 4 个条目在 `RegisterFrameworkBuiltins` 注册面从未注册，一致性断言会 abort | §5.3、§13.1 | P0 |
| P0-2 | 14 个描述符同时由 C++ `MakeClass` 注册并存在 runtime-lib Java 源 | §12.2、§13.1、§1 规则 1/7 | P0 |
| P1-1 | C++ 按字段名读写普通公开类与宿主反射类 | §6.3、§13.3、§4.4、§12.3 | P1 |
| P1-2 | `builtin_classes.def` 大量公开 SDK 类由 C++ 注册，未按 BOOTSTRAP EXCEPTION 逐条判定 | §12.1、§5.3、§1 规则 1 | P1 |

已核对符合、无需整改的部分见 §6.3。

## 1. P0-1：def 与注册面不一致

### 1.1 现状证据

`RegisterFrameworkBuiltins`（`core/framework_builtins.cc:3557-3646`）在结尾调用
`AssertBuiltinRegistration(all, FrameworkBuiltinClassManifest(), ...)`
（`core/framework_builtins.cc:3642`）。该断言经 `VerifyBuiltinClassSet`
（`core/builtins.cc:1099`）做双向比对：manifest 中存在但注册集缺失的描述符会输出
`manifest entry never registered`，随后 `std::abort()`（`core/builtins.cc:1121-1149`）。

以下 4 个 def 条目在 `RegisterFrameworkBuiltins` 路径内没有任何 `MakeClass`：

| def 行 | 描述符 | 实际注册位置 |
| --- | --- | --- |
| 103 | `Landroid/content/VmHostIdentity;` | 仅 `RegisterBridgeOnlySeams`（`framework_builtins.cc:3720-3721`） |
| 104 | `Landroid/content/VmHostServices;` | 仅 `RegisterBridgeOnlySeams`（`framework_builtins.cc:3727-3728`） |
| 105 | `Landroid/view/VmHostViewRegistry;` | 仅 `RegisterBridgeOnlySeams`（`framework_builtins.cc:4085-4086`） |
| 159 | `Landroid/view/VmViewHost;` | 无。`framework_builtins.cc:2149-2150` 与 `3787-3789` 显式置 `nullptr` 并注明 C++ 不得创建该类 |

`RegisterBridgeOnlySeams` 从 `framework_builtins.cc:3647` 开始，不在
`AssertBuiltinRegistration` 的覆盖范围内，因此这 4 个条目在 framework 断言中必然缺失。

### 1.2 整改动作

1. 删除 `builtin_classes.def` 第 103、104、105、159 行。
2. 明确 `RegisterBridgeOnlySeams` 的注册面口径（决策点 D1）：要么为其建立独立清单与断言，
   要么确认它只服务 bridge-only 诊断路径、不进入生产注册面。
3. `Landroid/view/VmViewHost;` 删除后，确认 runtime DEX 类仍由
   `BindVmViewHostMethods`（`core/builtins_vm_view_host.cc:258`）在 LinkClass 后绑定，
   不依赖 manifest 条目。

### 1.3 验收

- `tools/runtime_coverage_tests.sh` 全量通过。
- `app/src/main/cpp/tests/core/builtin_manifest_smoke.cc` 三项断言通过：core 注册集 == core
  manifest、full 注册集 == full manifest、manifest 类 `FindClass` 可达。
- `RegisterFrameworkBuiltins` 不再触发 abort。

## 2. P0-2：描述符双 owner

### 2.1 现状证据

以下 14 个描述符同时满足：C++ 在 `RegisterFrameworkBuiltins` 路径内 `MakeClass` 注册，
且 `runtime-lib/src/main/java` 存在同名 Java 源。

| 描述符 | def 行 | C++ 注册点 | runtime-lib 源 | 分组 |
| --- | --- | --- | --- | --- |
| `Landroid/widget/VmHostToast;` | 168 | `framework_builtins.cc:2523` | `android/widget/VmHostToast.java` | seam |
| `Landroid/content/res/Resources;` | 119 | `framework_builtins.cc:2679` | `android/content/res/Resources.java` | 公开类 |
| `Landroid/content/pm/PackageManager;` | 115 | `framework_builtins.cc:2804` | `android/content/pm/PackageManager.java` | 公开类 |
| `Landroid/graphics/VmHostSkiaPath;` | 154 | `framework_builtins.cc:2904` | `android/graphics/VmHostSkiaPath.java` | seam |
| `Landroid/content/res/VmAssets;` | 160 | `framework_builtins.cc:2979` | `android/content/res/VmAssets.java` | seam |
| `Landroid/graphics/VmHostFonts;` | 162 | `framework_builtins.cc:3001`（另见 `3767`） | `android/graphics/VmHostFonts.java` | seam |
| `Landroid/hardware/VmHostSensors;` | 164 | `framework_builtins.cc:3031` | `android/hardware/VmHostSensors.java` | seam |
| `Landroid/app/VmHostNotifications;` | 165 | `framework_builtins.cc:3040` | `android/app/VmHostNotifications.java` | seam |
| `Landroid/content/Context;` | 109 | `framework_builtins.cc:3172` | `android/content/Context.java` | 公开类 |
| `Landroid/content/ContextWrapper;` | 111 | `framework_builtins.cc:3391` | `android/content/ContextWrapper.java` | 公开类 |
| `Landroid/content/ContextThemeWrapper;` | 110 | `framework_builtins.cc:3402` | `android/content/ContextThemeWrapper.java` | 公开类 |
| `Landroid/view/ContextThemeWrapper;` | 150 | `framework_builtins.cc:3410` | `android/view/ContextThemeWrapper.java` | 公开类 |
| `Landroid/app/VmHostActivity;` | 101 | `framework_builtins.cc:3469` | `android/app/VmHostActivity.java` | seam |
| `Landroid/app/VmFragment;` | 102 | `framework_builtins.cc:3486`（另见 `3758`） | `android/app/VmFragment.java` | seam |

补充事实：`runtime-lib/build.gradle.kts` 没有任何 `exclude` 或 `builtin_classes.def` 派生逻辑，
因此这些 Java 源会进入 DEX；按 def 头注释的“builtin 全类遮蔽 dex 同名类”口径，
Java owner 在运行期并未生效。

### 2.2 整改动作

seam 类（8 个）：

1. 删除对应 C++ `MakeClass` 与 def 条目。
2. 改为由 runtime DEX Java owner 提供类，native 方法经 `BindWellKnownNatives` 或专用
   `Bind*Methods` 精确绑定（§5.1、§5.2）。
3. 逐类核对 DEX native 方法数与 intrinsic 绑定数一致（§13.2），并确认 C++ 不再
   `MakeClass` 同名类（§13.1）。

公开类（6 个）：

1. 先做 owner 决策（决策点 D2），不要边迁边改方向。
2. 选择 runtime-lib Java owner 时：删除 C++ 类注册与 def 条目，把现有 intrinsic 面收敛为
   窄 `Vm*Host` facade，公开状态、参数校验和生命周期留在 Java（§6.1）。
3. 选择宿主反射时：删除 lib 同名副本，按 §4.4 走 `BridgeClassResolver` +
   `HostObjectBridge`，反射失败必须显式抛错，不得回退本地简化实现。

### 2.3 验收

- §13.1 Owner 门禁：公开类只有一个 Java owner；对应 descriptor 不在 builtin manifest；
  C++ 没有同名 `MakeClass`。
- §13.2 Binding 门禁：DEX 中每个生产 native 方法都有精确 binding，参数与返回描述符完全匹配。
- `tools/architecture_boundaries.sh`、`tools/runtime_coverage_tests.sh` 通过。
- arm64-v8a 与 x86_64 构建通过（§13.5）。

## 3. P1-1：C++ 字段解析

### 3.1 现状证据

| 位置 | 字段 | 目标类 | 性质 |
| --- | --- | --- | --- |
| `core/builtins_io.cc:87` | `packageName` | `android.content.pm.ApplicationInfo` | runtime-lib Java owner |
| `core/builtins_io.cc:169/185/192/380/997` | `fd` | `FileInputStream` / `FileDescriptor` | 宿主反射 JDK 类 |
| `core/builtins_io.cc:1415` | `timeout` | `AbstractPlainSocketImpl` | 宿主反射 JDK 类 |
| `core/builtins_classloader.cc:860` | `providerNames` | `ServiceLoader$LazyClassPathLookupIterator` | 宿主反射 JDK 类 |
| `core/builtins_exceptions.cc:336` | `lineNumber` | `java.lang.StackTraceElement` | runtime-lib Java owner |

宿主反射类同时违反 §4.4：对象状态在宿主 Java，Guest 只持有 host object handle。

另有 `FindInstField` 落在 def 内的内建类上，需要按 §5.3 判定是否属于 BOOTSTRAP EXCEPTION：
`core/builtins_system.cc:652/716`（`Runtime$Version.original`）、`767/785/806`
（`Enum.name/ordinal`）、`897/912/929/936`（`VMRuntime.targetHeapUtilization/hiddenApiExemptions`）、
`core/builtins_reflect.cc:1334`（`InvocationTargetException.target`）、
`core/builtins.cc:2213`（`PrintStream.sink`）。若判定为普通公开类，同样违反 §6.3 与 §12.3。

### 3.2 整改动作

1. runtime-lib owner 类：改为 Java 侧通过 seam 参数或 getter/setter 传值，native 只接收基础值、
   Guest 引用或 opaque handle（§4.2、§6.3）。
2. 宿主反射类：删除 C++ 字段访问，改为 handle 或宿主方法调用；不得把宿主对象状态镜像进 VM
   （§4.4、§12.4）。
3. BOOTSTRAP EXCEPTION 判定结论写入 `builtin_classes.def` 注释，说明为何不能成为普通
   Guest Java 类（§5.3）。

### 3.3 验收

- §13.3 Field independence：普通 API 路径无 `FindInstField`/字段偏移访问；D8 重排字段不影响
  native 行为。
- `tools/core_tests.sh`、`tools/hygiene_tests.sh` 通过。

## 4. P1-2：C++ 注册公开 SDK 类

### 4.1 现状证据

`builtin_classes.def` 共 140 条，按前缀统计：

```text
java.lang            61
java.lang.reflect     6
java.lang.ref         3
dalvik.system         6
java.io               3
android.*            64   （其中 Vm* seam 类 27）
com.dexvm.runtime     3
```

§5.3 只允许 BOOTSTRAP EXCEPTION 使用 `MakeClass`：`Object`、`Class`、`String`、`Throwable`
等 VM 根类型；VM 链接、异常和反射启动所必需的类型；`Unsafe`、`Reference` 等与 GC、对象布局
强绑定的类型。

当前 def 中仍包含明显属于公开 API 的类，例如 `android.content.Context` 家族、`Resources`、
`PackageManager`、`ContentResolver`、`android.os.Build`、`android.system.Os` / `OsConstants`、
`android.util.Log`、`android.opengl.EGL*` / `GLES20`、`android.net.ConnectivityManager` /
`WifiManager`、`android.database.Cursor`、`java.io.PrintStream`、`java.lang.Runtime$Version`、
`java.lang.Enum`、`java.lang.reflect.*`。

### 4.2 整改动作

1. 逐条判定每个 def 条目属于 BOOTSTRAP EXCEPTION 还是必须迁出的公开类。
2. BOOTSTRAP EXCEPTION 保留项必须在 def 中写明理由（§5.3）。
3. 必须迁出的公开类按决策点 D3 分批迁移，每批删除 C++ 注册、intrinsic、manifest 项与
   `api_stubs.inc` 重复桩。
4. 迁移不得改变可观察行为；不能把“类已能加载”当作“行为已迁移”。

### 4.3 验收

- §13.1 Owner、§13.2 Binding、§13.3 Field independence 全部通过。
- `tools/runtime_coverage_tests.sh` 的“内建注册集 == 派生集”与“排除集零泄漏”断言通过。

## 5. 实施批次

| 批次 | 内容 | 依赖 | 回归入口 |
| --- | --- | --- | --- |
| A | 删除 def 第 103/104/105/159 行，确定 bridge-only 注册面口径（D1） | 无 | `runtime_coverage_tests.sh`、`builtin_manifest_smoke` |
| B | 8 个 `Vm*` seam 类逐个改为单一 Java owner | A | `architecture_boundaries.sh`、`core_tests.sh`、双 ABI 构建 |
| C | 5 处字段解析按类分组整改 | A | `core_tests.sh`、`hygiene_tests.sh` |
| D | 6 个公开类 owner 决策（D2）后分批迁移 | A、B | `core_tests.sh`、`ui_bridge_tests.sh`、`imported_apk_tests.sh` |
| E | def 公开 SDK 类逐条判定与迁移（D3） | D | 全量主机回归 + 设备回归 |

每批要求：单独提交、单独回归、不改变可观察业务行为、Guest 语义、JNI 契约、UI 线协议与
持久化格式。

## 6. 验收门禁与已符合项

### 6.1 门禁（引自 seam §13）

- Owner：公开类只有一个 Java owner；VM internal facade 位于 `runtime-lib/src/main/java/java/lang`；
  `android.os` 不保留 VM internal facade；对应 descriptor 不在 builtin manifest；C++ 没有同名
  `MakeClass`。
- Binding：DEX 中每个生产 native 方法都有精确 binding；参数与返回描述符完全匹配；DEX native
  数量与绑定表数量一致。
- Field independence：C++ 普通 API 路径无 `FindInstField`/字段偏移访问。
- Lifecycle：close/release 幂等；close 后调用明确失败；native-held Guest 引用正确 root/pin；
  host handle 不泄漏、不复用旧对象。
- Platform：arm64-v8a、x86_64、guest APK 构建通过；DEX class/native audit 通过；Thread、
  HostView、JNI、GC 和 UI smoke 通过。

### 6.2 回归命令

```bash
./tools/runtime_coverage_tests.sh
./tools/architecture_boundaries.sh
./tools/core_tests.sh
./tools/hygiene_tests.sh
./tools/nativevm_tests.sh
```

设备侧按需执行 `ui_bridge_tests.sh`、`imported_apk_tests.sh`、`runtime_completion_tests.sh`。

### 6.3 已符合、无需整改

- §3 代码落位列出的文件全部存在：`core/builtins_thread.cc`、
  `core/builtins_runtime_primitives.cc`、`core/framework_view*.cc`、
  `core/framework_window_host.cc`、
  `runtime_lib/{atomic,fence,mutex,condition_variable,shared_mutex,timer_queue,carrier_thread}.h`、
  `contract/host_jni/{runtime_contract,ui_bridge_jni}.cpp`、
  `platform/{HostClassResolver,HostObjectBridge,HostUiBridge}.java`、
  `scene/GuestSceneView.java`。
- §3.1 七个 `java.lang` facade 与支撑闭包齐全；`java-base` 源码根不存在；`android.os` 未保留
  VM internal facade。
- §4.3 JUC 宿主拒绝已生效：`contract/host_jni/runtime_contract.cpp:2373-2374` 拒绝
  `Ljava/util/concurrent/` 前缀描述符。
- §9.2 C++ 不再创建 `VmViewHost`（`framework_builtins.cc:2149-2150`、`3787-3789`），绑定走
  `core/builtins.cc:954` → `BindVmViewHostMethods`。
- §10.3 `CarrierThreadHandle.start` 在 GMP handoff 前抛 `UnsupportedOperationException`
  （`core/builtins_runtime_primitives.cc:648-656`）。
- `java.io.File` 已收敛到 `java.io.VmFileHost`，File 本身不声明私有 native。

## 7. 需要架构决策的点

| ID | 决策 | 影响 |
| --- | --- | --- |
| D1 | `RegisterBridgeOnlySeams` 的注册面是否纳入 builtin manifest 断言 | P0-1 的修法与后续门禁强度 |
| D2 | `Context` / `ContextWrapper` / `ContextThemeWrapper`（两个包）/ `Resources` / `PackageManager` 的 owner 选择：lib Java owner + 窄 seam，还是宿主反射 | P0-2 公开类批次的工作量与方向 |
| D3 | def 中公开 SDK 类的 BOOTSTRAP EXCEPTION 判定结论与迁移顺序 | P1-2 的批次划分 |
| D4 | `Vm*` seam 类迁移后 C++ intrinsic 的落位：统一 `BindWellKnownNatives` 还是保留专用 `Bind*Methods` | P0-2 seam 类批次 |

任何决策若要改变 seam 的 LOCKED 项，必须按 §16 提交独立修订记录并升级版本，不能由功能开发
自行调整分层。

## 8. 明确不做的事

- 不修改 `vm-host-seam-architecture.md` 的锁定条款。
- 不静默回退到宿主 ART/JVM 实现（§12.9）。
- 不用测试专用同名类掩盖生产 owner 缺失（§12.8）。
- 不为失败能力伪造成功状态（§12.10）。
- 不在 C++ 复制公开 Java 状态机（§12.1）。
- 不把目录搬迁或类可加载当作整改完成。

## 9. 待实测确认

1. P0-1 的 abort 结论来自静态代码推断（manifest 条目存在、注册面缺失、断言双向比对后
   abort）。需在 macOS 工具链实际运行 `tools/runtime_coverage_tests.sh` 或
   `builtin_manifest_smoke` 确认当前门禁状态。
2. 各 `Vm*` seam 类的 Java native 方法数与 C++ intrinsic 绑定数需通过 `dexdump` 与静态审计
   确认，作为批次 B 的迁移基线。
3. §3.1 补充列出的内建类字段访问是否属于 BOOTSTRAP EXCEPTION，需按 §5.3 逐条判定后再决定
   是否纳入批次 C。
