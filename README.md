# android-vm — Android Guest APK Runtime

`android-vm` 是一个在 Android 应用内运行的 Guest APK 运行时。宿主应用
`com.dexvm.host` 管理 APK 导入和会话，`libdexvm.so` 负责 Guest DEX、AArch64
ELF、JNI、Framework 语义与 UI 状态；宿主再把 Guest View 树物化为真实 Android
控件，并将输入事件回灌给 Guest 应用。

当前完整主链：

```text
APK
  -> 设备内 MCP /upload + install_app
  -> 普通 Guest 应用会话
  -> Application / Provider / Activity 生命周期
  -> 自研 DEX VM + Guest Native Machine
  -> ViewSnapshot / ViewPatch
  -> 宿主真 View 树 + HWUI 出画
  <- 点击 / 文本 / 滚动 / 焦点 / 弹层输入回灌
```

这不是把 APK 交给宿主 ART 直接运行，也不是桌面模拟器。DEX、Guest ELF、JNI、
JNIEnv/JavaVM、AArch64 指令解释、协程调度和 Guest Framework 语义均由本项目
实现；ART 源码只用于语义对照，不参与构建。

项目的唯一验收方向是 **Android/AOSP 可观察语义一致**。APK 是否使用动态加载、
额外 native 库或自建运行时只决定它覆盖哪些 Android API；VM 不识别或适配特定
加固、加密或反调试产品，也不按包名、类名或厂商增加特判。

更新时间：2026-12-06（分支 `main`）

当前验证状态、设备证据和未完成边界以
[统一实施状态](docs/current-status.md) 为准。Native ABI、Bionic、线程、signal、
JNI 与 JIT 的后续工作见
[完整平台运行时实施文档](docs/nativevm-full-runtime-implementation.md)；逐项实际缺口见
[Guest Native / Bionic 缺口清单](docs/guest-native-bionic-gap-checklist.md)。

---

## 0. 当前状态

### 0.1 已打通的主链

| 能力 | 当前状态 | 关键证据 |
| --- | --- | --- |
| APK 导入 | ✅ | 文件选择器只提供源文件，上传、安装、列表和删除均走设备内 HTTP MCP |
| 普通会话启动 | ✅ | `install_app(launch=true)` / `launch_app` 进入与普通 APK 相同的会话链 |
| 生命周期与首帧 | ✅ | `activity.onPostResume`、`firstFrame.present`、常驻 session pump |
| Guest DEX | 🟡 主链可用 | 自研 ClassLinker、解释器、对象/堆/GC、JNI 与协程调度；完整 Java/Android 语义仍在扩展 |
| Guest arm64 ELF | 🟡 主链可用 | 自研 loader/CPU/JNI 可运行 target fixture；完整 A64、syscall、Bionic 和 JIT 未完成 |
| Guest x86_64 ELF | 🟡 同 ABI backend | x86_64 构建按 APK ABI 选择，并由宿主同 ABI backend 执行；不是自研 x86 CPU |
| 真实控件出画 | ✅ | `UiBridgeMaterializer` 把 ViewSnapshot/ViewPatch 物化为宿主真 View |
| 交互回灌 | ✅ | 点击、长按、文本、SeekBar、Rating、Drawer、菜单、日期时间与弹层 |
| 启动期网络 | ✅ | 首帧前快速跳过网络等待，首帧后 Socket/HTTP 自动重试并恢复成功状态 |
| 动画与绘制 | ✅ 可选回归 | XML/Java Animator、帧/布局动画、Path/PathMeasure、Path.op、宿主 Skia |
| 设备回归 | ✅ | `tools/imported_apk_tests.sh` 输出 `IMPORTED APK TEST PASS` |

### 0.2 已验证的 Guest Native 能力

- arm64 设备使用自研 Guest Native Machine 执行 `arm64-v8a` ELF；x86_64 设备从
  导入 APK 选择 `x86_64` ELF，并通过同 ABI Android native backend 执行。
- arm64 ELF 映射、重定位、PT_TLS、init/fini、符号版本、IFUNC、RELR 和 Android
  packed REL/RELA。
- AArch64 整数、分支、访存、常用 SIMD、SMC 失效以及 Fault → Guest signal 路径。
- Guest JNIEnv 229 个 callable 槽和 JavaVM 5 个 callable 槽安装为 Guest thunk；
  DirectBuffer、`JNI_OnUnload` 和设备内 Java put/get 往返已验证。
- 常用 syscall、目录枚举、FD/VFS、mmap、pthread/TLS、futex、signal 与 libc/libm 子集。
- Guest 代码映射不可执行，设备端不通过宿主 `dlopen/dlsym` 执行 Guest `.so`，
  失败也不会跨 ABI 回退到宿主 native backend。x86_64 设备使用同 ABI backend，
  不执行 arm64 机器码。

### 0.3 真实边界

当前通过的是已建模 fixture、AArch64/ABI 子集和导入 APK 回归，不代表任意商业
APK 自动兼容。仍缺失的重点包括：

- 完整 `nativeHookProbe` 已通过，覆盖 native 身份、FD、ELF/maps、fork、
  socket 和 popen；任意商业 APK 与完整 A64 ISA/JIT 仍未保证；
- Surface / TextureView / GL/SurfaceTexture 桥；
- 完整 IME、系统栏控制器和完整无障碍事件流；
- 完整 Service Runtime、完整 Bionic/VFS/TLS 权限模型；
- arm64 设备跨 ABI 执行 x86_64 ELF、APK 内 `DT_NEEDED` 自动依赖图、
  AArch64 JIT、完整 FP 环境和全部 JNI 边界；
- 大型第三方 APK 的完整 A64 指令、线程、异常和系统服务覆盖。

Guest Native/Bionic 的精确缺口和优先级见
[Guest Native / Bionic 缺口清单](docs/guest-native-bionic-gap-checklist.md)。

---

## 1. 项目定位与开发原则

### 1.1 定位

- **宿主应用**：`com.dexvm.host` 负责应用目录、运行页面、设备内 MCP、宿主桥和
  真实 View 物化。
- **Guest Java Runtime**：`libdexvm.so` 自写 DEX 解析、类链接、解释器、对象、
  GC、JNI、协程调度和 Binder。
- **Guest Native Machine**：自写 arm64 ELF loader、GuestAddressSpace、AArch64
  CPU、Guest JNIEnv/JavaVM、常用 syscall 与线程/TLS 语义。
- **Framework 与 UI Bridge**：runtime-libs、VM 内建类和宿主 bridge 共同实现
  Activity、资源、View、LayoutInflater、弹层、动画、Insets、无障碍状态与输入回灌。
- **测试 APK**：`target-app` 是独立测试 APK，不作为宿主 asset 打包；所有设备测试
  都先通过 MCP 导入，再走普通应用会话。

### 1.2 开发原则

1. **AOSP 语义是唯一验收标准**：项目目标是让 Guest APK 获得与 Android 原生
   一致的可观察行为，而不是解决加密、壳或反调试。任何失败先归因“我们与
   Android 原生语义的偏差”，修正通用语义，不针对某个 APK 增加特判。
2. **lib-first**：能用 runtime-libs Java 源码表达的，不放 native；
   只有 VM 必须亲自管理的（解释器、类链接、对象/堆/GC、JNI 核心、协程）
   才进 `app/src/main/cpp/core`。
3. **桥接优先于空桩**：framework 里需要真实系统能力的面（文字测量、动画资源管线、
   无障碍、系统栏、TextureView/SurfaceTexture/GL、输入法）一律桥接到宿主真实现，
   不用 null/NoOp 假实现蒙混（见 §7）。
4. **视图层桥接后，布局归宿主**：guest 只负责产生 View 树与语义；
   一旦节点在宿主物化为真 View，measure/layout 由宿主 Android 完成。
5. **单一事实源**：内建类清单 `builtin_classes.def` 同时供注册、打包排除、
   覆盖率测试消费；注册集与清单不一致直接 abort。

---

## 2. 仓库结构

| 路径 | 内容 |
| --- | --- |
| `app/` | 宿主 Android app（`com.dexvm.host`）+ MCP、宿主桥、全部 C++ VM 源码 + `libdexvm.so` 构建 |
| `app/src/main/cpp/dex/` | DEX 解析、校验、leb128/mutf8、opcode 表 |
| `app/src/main/cpp/memory/` | 非移动 mark-sweep 堆、句柄表 |
| `app/src/main/cpp/core/` | ClassLinker、解释器、对象模型、异常、内建类、framework 语义面 |
| `app/src/main/cpp/coroutine/` | GuestTask / Fiber / Carrier 协作调度 |
| `app/src/main/cpp/jni/` | JNI 环境、native 方法管理、反射、`runtime_contract.cpp`（宿主契约） |
| `app/src/main/cpp/nativevm/` | Guest 地址空间、ELF loader、AArch64 CPU、JNI native runtime、syscall/thread/signal |
| `app/src/main/cpp/session/` | APK Session、ClassLoader / DexPathList |
| `app/src/main/cpp/binder/` | Guest Binder domain |
| `app/src/main/cpp/framework/` | 生命周期驱动、首帧渲染管线（measure/layout/draw/present） |
| `app/src/main/cpp/bridge/` | UI 桥协议（ViewSnapshot/ViewPatch + DrawOps）、UI JNI |
| `app/src/main/java/com/dexvm/host/` | 宿主入口、MCP server/client、View 物化、Skia worker 与平台 bridge |
| `runtime-libs/` | Guest boot classpath Java 源码（1805 个文件，其中 269 个 `android.*`），编译为 `runtime.dex` |
| `target-app/` | 独立测试 APK，覆盖语义与 UI fixture；统一通过 MCP 导入后按普通 APK 启动 |
| `docs/current-status.md` | 当前实现、设备回归和真实缺口的统一入口 |
| `docs/runtime/` | Guest Runtime 行为规格/实施手册（权威设计文档，15 篇） |
| `tools/` | 各层测试入口脚本（host/device） |
| `tests/`、`app/src/main/cpp/tests/` | C++ 冒烟测试与 fixture 源码 |
| `reference/art/` | Android/ART 源码只读快照（本地 checkout，不入库），仅供语义对照 |

代码量：C++ 约 8.6 万行（含测试与头文件），runtime-libs Java 约 27.8 万行，
宿主 Java 约 5.7 千行，target-app 约 5.9 千行。

---

## 3. 架构总览

```
┌──────────────────────────── 宿主 Android app (com.dexvm.host) ────────────────────────────┐
│  桌面 / 运行页 / 应用目录                                                                │
│      │                                                                                   │
│      ├─ 设备内 MCP：health / upload / initialize / tools/list / tools/call                │
│      │    install_app · list_apps · launch_app · uninstall_app                           │
│      │                                                                                   │
│      └─ MainActivity / Session Controller                                                │
│             │  JNI (NativeBridge)                                                        │
│             ▼                                                                            │
│  libdexvm.so                                                                             │
│  ┌─────────────────────────────────────────────────────────────────────────────────────┐  │
│  │ runtime_contract / APK Session / ClassLoader                                        │  │
│  │    ├─ DEX VM：ClassLinker · Interpreter · Object/Heap/GC · JNI · Coroutine           │  │
│  │    ├─ Guest Native Machine：ELF loader · AArch64 CPU · Guest JNI · syscall/thread    │  │
│  │    ├─ Framework：Activity · Window · View · Resources · LayoutInflater · Binder      │  │
│  │    └─ boot classpath：runtime.dex（runtime-libs）                                    │  │
│  └─────────────────────────────────────────────────────────────────────────────────────┘  │
│             │                                                                            │
│             │ UIBR：ViewSnapshot / ViewPatch / DrawCommand（小端二进制）                   │
│             ▼                                                                            │
│  UiBridgeMaterializer ── 真 android.view.View 树 ── HWUI 出画                            │
│             │                                                                            │
│             └─ 输入回灌：objectId/token → nativeDispatch* → Guest listener                │
└───────────────────────────────────────────────────────────────────────────────────────────┘

平台能力桥：SkiaPathBridge、FontBridge、TlsBridge、ToastBridge、NotificationBridge、
PopupMenuBridge、SensorBridge、窗口叠加与宿主布局。
```

### 3.1 分层职责

- **宿主与 MCP 层**：管理应用目录、导入/安装/启动、运行页和 HTTP MCP；APK 不能
  绕过 MCP 直接写入 Guest 应用目录。
- **DEX VM 层**：DEX/类/对象/解释执行/异常/GC/JNI/协程/Binder。Guest 线程以
  协程（GuestTask + Carrier）执行，对 Guest 呈现 Thread/Looper/Handler 语义。
- **Guest Native Machine 层**：arm64 ELF、地址空间、AArch64 指令、Guest JNI、
  syscall、线程/TLS、futex 和 signal。
- **Framework 语义层**：`core/framework_*.cc` 以 AOSP 逻辑实现 Activity/Window/
  View/Resources/Inflater 等行为，补齐 runtime-libs 无法自洽的部分。
- **runtime-libs**：guest boot classpath 的 Java 公开面；凡是可以纯 Java 实现的
  Android 类都放这里，VM 只提供底层 intrinsic。
- **桥层**：宿主对象（View、通知、传感器、TLS/网络等）通过句柄/协议暴露给 guest。

---

## 4. 内建类与 runtime-libs 的协作

- `core/builtin_classes.def` 是**单一事实源**：当前 76 个 core 内建类 +
  119 个 framework 内建类。三类消费者：
  1. `builtins.cc` / `framework_builtins.cc` 的注册表；
  2. `runtime-libs` 打包排除集（同名类由 VM 独占，其 vendored 源仍参与编译，
     作 source-override 提供构造器/字段面）；
  3. `tools/runtime_coverage_tests.sh` 的一致性断言。
- `core/api_stubs.inc`（约 2600 条 `DEXVM_STUB`）只为**缺失方法**兜底：
  精确签名匹配，仅作用于 dex 类；NoOp / ReturnNull / ReturnZero / ReturnFalse
  等默认值。它保证普通依赖和复杂类初始化不因个别冷门方法中断，但**不是**
  真实语义。
- **runtime-libs 编译陷阱**（血泪教训）：该模块只编译**自身源码树 + 工程内
  runtimeAndroidJar**，不引用 SDK `android.jar`。lib 中新增类若引用了不在
  源码树中的类，javac 会失败，构建脚本**静默跳过**并写入
  `runtime-libs/build/runtime-packaging/uncompilable.txt`。
  新增类必须同时补齐它引用的所有类（如 `AccessibilityServiceInfo`），
  构建后检查该文件：**新增类不得出现在其中**（当前 26 个 vendored JDK
  源为已知基线例外）。

---

## 5. 启动主链与首帧管线

### 5.1 生命周期 phase（设备实测顺序）

```
frameworkState
  → application.create
  → application.attachBaseContext
  → provider[0..34].create / attachInfo / onCreate
  → application.onCreate
  → activity.create
  → activity.attach
  → activity.onCreate
  → activity.onStart
  → activity.onPostCreate
  → activity.onResume
  → activity.onPostResume
```

### 5.2 首帧 phase

```
window.attach
  → firstFrame.traversal     (performTraversals: measure → layout → draw)
  → firstFrame.submit        (View 树快照 + draw 命令流提交)
  → firstFrame.present       (宿主物化/envelope 发布)
  → firstFrame.marked        (标记 guest 首帧完成)
```

关键行为：

- `traversal` 允许**降级**：个别组件 measure 抛异常时清异常、跳过后续步骤，
  仍以当前树 present（否则整窗永远不出画）。实现见 `framework/render.cc`。
- 首帧 present 后进入 **session keep-alive**：泵 guest Looper 队列、dirty 时
  重新 traversal、diff 出 ViewPatch、交互回灌。
- 节点几何优先使用 **guest 绝对坐标**（`mLeft/mTop/mRight/mBottom`）；无有效
  几何的节点由宿主按布局语义 measure/layout（layoutKind/gravity/weight/margins
  随快照下发），不再依赖 guest 几何全量收敛。
- AOSP 默认尺寸语义在 VM measure 中补齐：Button/EditText 最小高度 48dp
  （guest density=2 → 96px），修复“按钮过扁/输入框不可点”。
- 宿主输入焦点不再被会话日志 `fullScroll(FOCUS_DOWN)` 抢走（改 `scrollTo`），
  EditText 键入与 AutoCompleteTextView 下拉保持稳定。

---

## 6. UI 物化桥协议

实现文件：

- 协议定义/序列化：`app/src/main/cpp/bridge/ui_bridge_protocol.{h,cc}`
- JNI 出口：`app/src/main/cpp/bridge/ui_bridge_jni.cc`
- 宿主物化器：`app/src/main/java/com/dexvm/host/UiBridgeMaterializer.java`
- 弹层桥队列：`app/src/main/cpp/core/popup_bridge.{h,cc}` + `PopupMenuBridge.java`

线格式（小端）：

```
Envelope := magic "UIBR" | u16 version | u8 kind | u8 reserved
          | u32 revision | u32 snapshot_bytes | u32 draw_bytes
          | snapshot 段 | draw 段
kind: 1 = 全量快照（新基线），2 = 增量 patch（base_revision → revision）
```

- `ViewNode`：`HostHandle{object_id, kind}`、guest viewId、类名、父/子索引、
  `Prop` 列表、children。
- 属性（`PropKey`，1–79）：text、visibility、bounds、padding、textSize/textColor、
  backgroundColor、alpha、scroll、measured、layoutParams、hasClickListener、
  translation、gravity、imageResource/imageBytes、progress、video path/seek/playing、
  layout gravity/orientation/margins/weight/kind、windowDim、checked、
  hasLongClickListener、rating/numStars、drawerOpen、subtitle/navClick/menuItems、
  suggestions、date/time、windowPopupToken、ViewPager2 current item、
  RadioGroup checked id、GridView columns、AdapterView item-click presence、
  Spinner adapter items/selection、transform、elevation、enabled/selected/activated、
  contentDescription、accessibility importance/live region、fitsSystemWindows。
- `HostObjectKind` 预留：`kView`（已实现）、`kWindow`、`kContextService`、
  `kResource`——同一句柄/属性/patch 骨架可扩展非 View framework 对象。
- `DrawCommand`：save/restore、translate、matrix、clip、fillRect、drawText、
  drawBitmap、drawLine、drawCircle、frameBegin（缝 A 绘制命令流）。
- 宿主物化映射：TextView/ImageView/Button/ImageButton/EditText/AutoCompleteTextView/
  CheckBox/RadioGroup/RadioButton/ToggleButton/Switch/CheckedTextView/SeekBar/RatingBar/
  ProgressBar/ListView/GridView/Spinner/ScrollView/LinearLayout/FrameLayout/
  RelativeLayout/Toolbar/DrawerLayout（androidx）/DatePicker/TimePicker/VideoView
  等映射为真控件；APK 内图片字节直接交宿主解码。
- 窗口类叠加（多根快照）：Dialog 内容根带 `kPropWindowDim`（宿主加 dim 遮罩）；
  PopupWindow 内容根带 `kPropWindowPopupToken`（宿主 elevation 浮层卡片 +
  透明外点关闭层）。
- 交互回灌：点击/AdapterView item click/Spinner selection/长按/文本/SeekBar/
  Rating/Drawer/MenuClick/Date-Time 字段经
  `nativeDispatchView*` 按 objectId 回灌；PopupMenu 菜单项与外点关闭经
  `nativeDispatchPopupEvent(token, kind, index)` 回灌；Toast 经宿主真 Toast 呈现。

---

## 7. 宿主桥与当前缺口

### 7.1 已实现的宿主通道

- UI 树快照/增量/交互回灌（点击/长按/文本/Seek/Rating/Drawer/Menu/字段/弹层）；
- 窗口类弹层：Dialog/AlertDialog 叠加根（dim 遮罩）、PopupWindow 浮层、
  PopupMenu（宿主真菜单）；
- Toast（`ToastBridge`）、通知（`NotificationBridge`）、传感器（`SensorBridge`）；
- 文字测量/字体度量（`core/framework_font.cc` 字体工作线程 ↔ `FontBridge.java`，
  `Paint.measureText`/`FontMetrics` 走宿主真字体）；
- TLS（`TlsBridge`）；网络、文件、Binder、MediaPlayer 等 VM 内建/系统服务面。

### 7.2 宿主桥状态

| 桥 | 目标 | 现状 |
| --- | --- | --- |
| 系统栏 / Insets | 宿主 Insets 快照、`getRootWindowInsets`、`requestApplyInsets`、listener、`fitsSystemWindows` | Insets 读取与回调已落地；`WindowInsetsController.show/hide/Appearance` 到宿主控制器仍未接线 |
| 无障碍 | enabled / selected / activated / contentDescription / liveRegion / importance 状态 | 状态桥已落地；完整无障碍事件、探索与委派仍待接线 |
| 输入法 | showSoftInput/hideSoftInput、编辑事件回灌 | 骨架已定，待接线 |
| 动画资源管线 | XML/Java 属性动画、SVG A/S/T pathData、PathMotion、Path/PathMeasure、宿主 Skia `Path.op/drawPath`、Property、`ofObject`、非 View ObjectAnimator、依赖图/timeScale/seek | **已落地** |
| TextureView/SurfaceTexture/Surface | 宿主对象代理、GL 帧回调、native 直通、lockCanvas | 未实现；PAG native 因此暂时被阻断 |
| 宿主布局 | 物化后的真 View 自行 measure/layout，guest 不再算几何 | **已落地**：有 guest 绝对几何按 bounds 绝对布局，无几何节点宿主 measure/layout |

> `org.libpag.*` native 当前在 `InvokeNativeTrampoline` 中主动抛
> `UnsatisfiedLinkError`（Surface/GL 桥未就绪时，native 会在垃圾 Surface
> 句柄上 SEGV）。Surface 桥落地后移除该临时阻断。

---

## 8. 构建与运行

### 8.1 构建

```bash
# 仅宿主/VM 改动
./gradlew :app:assembleDebug

# 改了 runtime-libs（guest boot classpath）时，必须先重出 runtime.dex
./gradlew :runtime-libs:dexRuntimeSdk :app:assembleDebug

# 独立测试 APK（可选；不会打进宿主 APK）
./gradlew :target-app:assembleDebug
```

产物：

- `app/build/outputs/apk/debug/app-debug.apk`
- `runtime.dex` 由 `:runtime-libs:dexRuntimeSdk` 生成并复制进
  `app/build/generated/runtimeAssets`（**禁止手抄** `app/src/main/assets/runtime.dex`）
- `target-app-debug.apk` 由 `:target-app:assembleDebug` 单独生成，不进入宿主 assets

### 8.2 安装、导入与启动

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am force-stop com.dexvm.host
adb shell am start -n com.dexvm.host/.MainActivity
```

Guest 数据目录：

```
/data/user/0/com.dexvm.host/files/apps/<package>
```

从宿主界面点击「导入 APK」选择
`target-app/build/outputs/apk/debug/target-app-debug.apk`。文件选择器只负责
选取源文件；宿主随后调用设备内 MCP `/upload` 和 `install_app`，不会直接把
文件复制到 Guest 应用目录。导入完成后点击应用目录中的测试 APK，进入普通
生命周期、首帧和常驻会话链路。

开发机也可以先执行 `tools/mcp_forward.ps1`，再直接通过 MCP 完成上传、安装和
启动，具体工具与参数见 [MCP 文档](docs/mcp.md)。

```bash
# 可重复的端到端测试：构建目标 APK -> MCP 上传/安装/启动 -> 首帧与 UI 回归
tools/imported_apk_tests.sh
```

### 8.3 主机侧测试

```bash
tools/host_tests.sh          # DEX/核心 VM/GC/JNI/协程/ClassLoader/APK/lifecycle/render 一条龙
tools/render_tests.sh        # 首帧/traversal 专项
tools/runtime_coverage_tests.sh
tools/imported_apk_tests.sh  # 需要设备；独立构建 target-app 后通过 MCP 导入并启动
```

设备侧测试脚本在 `tools/*_tests.sh`（需要已连接设备/模拟器）。

### 8.4 MCP

Debug 宿主在应用进程内启动 `127.0.0.1:18765/mcp` HTTP MCP 服务。
MCP 直接控制 VM 自身，提供类似 ADB 的包安装/卸载、应用启动/停止、输入注入、
截图、UI 树、属性、日志和设备状态。工具采用可读的语义化接口，例如
`install_app`、`launch_app`、`input_tap`、`find_ui`、`tap_ui` 和 `screenshot`，
调用方不需要模拟 ADB 命令行格式。使用 `adb forward` 暴露给开发机后，即可从
Codex 完成“安装 → 启动 → 等待首帧 → UI 查询/点击 → 截图”的闭环。
设备侧 MCP 回归可在安装 target-app 后追加 `-ExerciseUi`，验证启动、首帧、
UI dump 和截图链路。
宿主 UI 和自动化测试的 APK 导入仍统一走该服务。工具定义、坐标口径及 Codex
注册方式见
[MCP 文档](docs/mcp.md)。

---

## 9. 开发过程中的关键问题与修复（摘要）

| 问题 | 根因 | 修复 / 结论 |
| --- | --- | --- |
| SEGV_ACCERR 恰好落在堆 region 末尾 | `Alloc(0)` 返回 region 末指针，写对象头越界 | Alloc 强制 `AlignUp(max(size,1))`；堆分配校验 region 归属、丢弃坏 free-list 块 |
| 偶发 `AllocObject` 崩溃 / 0 尺寸类 | `DefineClassImpl` 失败时把半成品类留在 class_table_（object_size=0） | 失败即 erase（ART ERRONEOUS 语义）；LinkClass 校验 super 已链接；AllocObject 校验 status/object_size |
| `findViewById` 强转 `ZHTextView` 失败 | 未按 AOSP 语义咨询 LayoutInflater.Factory2 | inflate 每节点先走 Factory2/Factory 的 `onCreateView`，失败再回落默认类 |
| `LinearLayout$LayoutParams cannot be cast to AppBarLayout$LayoutParams` 链 | ① `inflate(res, root, false)` 丢弃根 LP；② 协变返回类型方法查找未命中；③ 泛型 LP 生成只在 builtin 返回 null | 根 LP 由 root.generateLayoutParams 生成；FindCovariantMethod 按 name+params 匹配；generateLayoutParams 走真实 intrinsic + 祖先 `$LayoutParams` 回溯 |
| ViewPager2 构造/挂载 Chain 反复失败 | `addView` 未维护 `child.mParent`；AccessibilityManager/Scroller/Interpolator 等缺类 | VGAddView/remove 维护 mParent 不变量（attach/detach 同口径）；补齐 framework/lib 类 |
| `WindowInsetsController.show` NPE | `Window` 由 `AllocObject` 分配，构造器与字段初始化不执行 | lib `Window.getInsetsController()` 惰性创建；`View.getWindowInsetsController` 提供内建实现 |
| lib 新增类莫名"NoClassDefFound" | runtime-libs 只编译自身源码树，引用缺失类时 javac 失败且**静默跳过** | 构建后检查 `uncompilable.txt`；缺类必须补进源码树（或用 api_stub） |
| PAG native SEGV（mutex 锁垃圾句柄） | `Surface` 是空壳，native 收到无效 handle | 暂时对 `org.libpag.*` 抛 `UnsatisfiedLinkError`，等 Surface/GL 桥 |
| measure 失败导致整窗不出画 | traversal 一失败就终止，首帧永远 present 不了 | traversal 可降级：清异常、跳过后续步骤、按现树 present；无几何节点由宿主 measure/layout |
| `CaptureThrowBacktrace` 在宿主泵上下文 SEGV | 跨任务残帧无 owner，读 `m->declaring` 崩溃 | owner 为空直接返回 |
| 启动耗时被放大 | Debug 默认 -O0，switch 解释器启动链被放大数倍 | Debug 也强制 `-O2`；诊断日志限流（JniStr ≤300、FindMiss 每描述符一次、LP/F2 只记失败） |
| 按钮过扁、EditText 不可点 | VM `TextView.onMeasure` 缺 AOSP 默认 minHeight | Button/EditText 族补 48dp 下限（guest density=2 → 96px） |
| ACTV 下拉 13–535ms 内自动关闭 | 宿主日志 `fullScroll(FOCUS_DOWN)` 触发跨窗口 `requestFocus`，抢走 guest 焦点 | 宿主日志改为 `scrollTo`；`applyProps` 等值跳过 + `pendingHostEdits` 抑制旧快照覆盖键入 |
| Drawer 宿主态不回灌 | 抽屉子 View gravity 与 `Gravity.LEFT` 掩码比较错误 | `(gravity & HORIZONTAL_GRAVITY_MASK) == Gravity.LEFT` |
| Toolbar 导航点击 NoSuchMethodError | guest `performClick` 覆写经 invoke-interface 调 `OnClickListener.onClick`，内建接口无方法骨架 | builtin `View$OnClickListener` 补 `onClick(Landroid/view/View;)V` 骨架 |
| PopupMenu 点击事件丢失 | 宿主菜单点击后紧随的 dismiss 覆盖 session 单槽中的点击事件 | 点击路径不再回送 dismiss（guest lib 在 `onHostMenuItemClick` 内自行关闭） |

---

## 10. 已知缺口与下一步

按优先级：

1. **真实业务 APK 逐屏回归（P0）**
   - UI 物化桥与 widget 画廊已在 target-app 全量验证；下一步用同一桥轨回归
     真实业务 APK 页面（列表/图片/复杂布局），按 AOSP 语义修偏差。
   - 验收：断网冷启动后业务首页出现非空界面，`DexVmUiBridge: ... full nodes=N`
     且关键节点尺寸非 0。
2. **HostBridgeOps 剩余面（P0）**
   - 文字测量、Insets/listener、`fitsSystemWindows`、常见无障碍状态已接线；
     待补完整 IME、系统栏控制器和无障碍事件/委派。
3. **Surface/TextureView/GL 桥（P1）**
   - 宿主 Surface/SurfaceTexture 代理 + 帧回调 + native 直通；完成后移除
     `org.libpag.*` 临时阻断。
4. **动画压力与性能（P2）**
   - SVG A/S/T pathData、Path boolean engine、Path/PathMeasure、`Property<T,V>`、
     `ofObject`、非 View ObjectAnimator、Builder 依赖图、time scale 与 seek 已接线；
     下一步仅做复杂路径压力测试和 Skia worker 性能优化，不再保留功能空壳。
5. **启动速度（P1）**
   - launch 期间派发 IdleHandler，消除 APM `LaunchIdleDispatcher` 的 6×15 s 等待。
6. **清理与回归（P2）**
   - 移除 TEMP DIAG；更新 `render_smoke` 对"降级 traversal"的旧断言；
   - runtime-libs `uncompilable.txt` 不新增条目（26 个 vendored JDK 基线例外保持稳定）；
   - 设备侧连续冷启动回归。
7. **Guest Native VM 扩展（P0/P1）**
   - 扩展 A64/SIMD/atomic、解释器 SMC 的边界覆盖、AArch64 JIT、完整
     Bionic/pthread/TLS 与 Guest JNI API；
   - 实现 APK 内 `DT_NEEDED` 的 Guest 模块自动依赖图加载；
   - 扩展 A64/JNI 边界差分，补齐完整 VFS/namespace、libc++ 和平台 NDK 库，
     再跑商业 APK 矩阵；
   - 当前只承诺 arm64-v8a 自研 Guest VM 路径和 x86_64 同 ABI backend 上已验证的
     独立测试 APK 与 ABI 子集，不承诺任意商业 APK 自动兼容。

---

## 11. 日志与排障

关键 logcat tag：

| Tag | 内容 |
| --- | --- |
| `DexVmProgress` | `phase <name> ok/FAIL (<ms>)`，启动/首帧阶段进度 |
| `DexVmRender` | `traversal degraded`、measure/layout 失败原因 |
| `DexVmViewTree` | `present root=<descriptor> nodes=<N>` |
| `DexVmUiBridge` | 宿主物化：revision / full vs patch / 节点数 / 窗口叠加根 |
| `DexVmDialog` | Dialog / PopupWindow 窗口登记与叠加根布局 |
| `DexVmPopup` | PopupMenu 弹层桥（show/click/dismiss 回灌） |
| `DexVmToast` | 宿主 Toast 桥 |
| `DexVmNotify` / `DexVmSensors` | 通知 / 传感器宿主桥 |
| `DexVmTlsBridge` | guest TLS ↔ 宿主 TLS 栈 |
| `DexVmSkia` | Path 布尔运算 worker 与宿主 Canvas/Paint 光栅化 |
| `DexVmMcp` | 设备内 MCP HTTP 服务、请求和工具调用 |
| `DexVmHeap` | 堆越界 / BAD-FREE-BLOCK / BAD-ALLOC |
| `DexVmFindMiss` / `DexVmDefineFail` | 类查找/定义失败（已限流） |
| `DexVmJniStr` | JNI 字符串桥诊断（封顶 300 条） |

常用命令：

```bash
adb logcat -s DexVmProgress DexVmRender DexVmViewTree DexVmUiBridge DexVmDialog DexVmPopup DexVmHeap
adb shell uiautomator dump /sdcard/ui.xml && adb pull /sdcard/ui.xml
```

宿主内也可通过 `NativeBridge.nativeGetRunProgress()` 取阶段进度、
`nativeGetViewSnapshot()` 取最近一次 present 的树快照。

排障顺序建议：`phase 失败点` → `DexVmFindMiss/DefineFail`（缺类）→
`DexVmThrow`（guest 异常）→ `DexVmRender`（traversal）→ `DexVmUiBridge`（物化）
→ `DexVmDialog/DexVmPopup`（窗口叠加与弹层回灌）。

---

## 12. 参考文档

- 当前实施状态：[current-status.md](docs/current-status.md)
- Guest Runtime 行为规格：[runtime-implementation.md](docs/runtime-implementation.md)
- HTTP MCP 与 APK 导入：[mcp.md](docs/mcp.md)
- 动画与 Path/Skia 状态：[animation-runtime-status.md](docs/animation-runtime-status.md)
- 基础架构：[01-foundation.md](docs/runtime/01-foundation.md)
- 类加载/解释器：[03-bootstrap-and-class-loading.md](docs/runtime/03-bootstrap-and-class-loading.md)
- 协程运行时：[04-coroutine-runtime.md](docs/runtime/04-coroutine-runtime.md)
- JNI：[05-jni-core.md](docs/runtime/05-jni-core.md)、[06-jni-callbacks.md](docs/runtime/06-jni-callbacks.md)
- Guest Native 库：[07-native-libraries.md](docs/runtime/07-native-libraries.md)
- Binder：[08-binder.md](docs/runtime/08-binder.md)
- Guest Service 设计与实施：[service-runtime-design.md](docs/service-runtime-design.md)
- Guest Native Machine VM 主计划：[guest-native-machine-vm-design.md](docs/guest-native-machine-vm-design.md)
- Guest Native Machine VM 技术规格：[guest-native-machine-vm-reference.md](docs/guest-native-machine-vm-reference.md)
- Guest Native / Bionic 缺口清单：[guest-native-bionic-gap-checklist.md](docs/guest-native-bionic-gap-checklist.md)
- Host/UI/设备 Bridge：[09-bridge.md](docs/runtime/09-bridge.md)
- Framework 与首帧：[10-framework-and-warmup.md](docs/runtime/10-framework-and-warmup.md)
- 启动主线：[11-startup-pipeline.md](docs/runtime/11-startup-pipeline.md)
- 关键算法：[12-key-algorithms.md](docs/runtime/12-key-algorithms.md)
- 测试与验收：[13-diagnostics-tests-and-delivery.md](docs/runtime/13-diagnostics-tests-and-delivery.md)
- API 清单：[14-implementation-api-checklist.md](docs/runtime/14-implementation-api-checklist.md)
- 独立测试 APK：[target-app/README.md](target-app/README.md)
