# target-app — 独立测试 APK

## 定位

当前 Guest Native VM、独立 APK 回归和未完成边界见
[统一实施状态](../docs/current-status.md)。
完整 Bionic、pthread/TLS、signal、JNI 全表与 JIT/SMC 的测试设计见
[完整平台运行时实施文档](../docs/nativevm-full-runtime-implementation.md)。

**项目测试 APK 模块**：`target-app` 与 `app` / `runtime-libs` 同级，package 为
`com.coke.target`，**源码入库、APK 由本仓库构建产出**。它只作为独立测试 APK，
统一通过 MCP 导入后按普通应用启动，不提供特殊测试入口或宿主编译期入口。

- 来源：既有 `target-apk` 模块源码（52 个文件原样入库：Java/Kotlin/C++/res/assets/manifest）；
  构建环境的已验证版本组合来自原 `tests/target-apk/build-shell/gradle/libs.versions.toml`
- 产物：`target-app/build/outputs/apk/debug/target-app-debug.apk`（debug 签名，当前
  构建约 10.5 MB；6 个 dex、2 组 ABI × 8 个测试 `.so`）。**APK 二进制不入 git**
  （根 `.gitignore` 含 `*.apk`），一律现构现出
- 构建配置：`target-app/build.gradle.kts`——三方库版本内联（AGP 9.3.0 / Gradle 9.6 / JDK 25
  实证组合），`compileSdk { version = release(37) }` 新 DSL，CMake 3.22.1 构建 native 测试 .so
  （abiFilters x86_64 + arm64-v8a），`META-INF/io.netty.versions.properties` 排除

## 测试面清单

36 个 fixture 类（35 Java + 1 Kotlin，`com.coke.target.*`）+ native 兼容测试
`.so` + 12 个三方库。
分发契约：**没有 in-APK 注册表**——按 (owner 描述符 `Lcom/coke/target/<Class>;`, 方法名, JVM 签名) 选择
fixture 方法并断言其返回的**哨兵 int**（VM 少实现一个语义就返回错值）；`MainActivity` 另有一条
设备侧直跑线（构造 Runnable 线程 + 静态调用，覆盖 UI/媒体/服务场景）。

### fixture 类目（按测试面分组）

| 组 | 类 | 检查项 / 哨兵 |
| --- | --- | --- |
| VM 语义 | `TargetEntry` | `<clinit>` 计数、内部类对象流、`Process.myUid/myPid`；`run()`=42 |
| VM 语义 | `RuntimeCapabilities` | switch/继承/接口/lambda/try-finally/instanceof/泛型/枚举/浮点 NaN/varargs/try-with-resources 等 DEX 形状大矩阵；`run()`=283 |
| VM 语义 | `RuntimeCollections` | HashMap/ConcurrentHashMap/AtomicReference CAS/`System.arraycopy`/`Arrays.sort` |
| VM 语义 | `RuntimeSuspendingInitFixture` / `RuntimeSuspendingEntryFixture` | 挂起式 `<clinit>` 恰好一次、协作调度保返回值；107 / 108 |
| 并发 | `RuntimeConcurrency` / `RuntimeModernConcurrency` (883 行) / `RuntimeMonitorTask` / `RuntimeTask` | ReentrantLock/Condition/monitor wait-notify/LockSupport/中断语义/Semaphore/Latch/Barrier/Phaser/Executor/Future/CompletableFuture/BlockingQueue 全家桶（作为 guest 协程等待） |
| I/O·文件 | `RuntimeFileTask` / `RuntimeIoTask` / (`RuntimeLibraryCompatibilityFixture.mappedBufferFlow`=110) | mkdirs/RAF/channel.force、`ParcelFileDescriptor.createPipe` 阻塞读写、mmap MappedByteBuffer |
| 网络 | `RuntimeSocketTask` / `RuntimeHttpTask` | 裸 Socket accept/connect、手写 HTTP/1.1 server+client |
| 网络/Netty | `RuntimeNettyServerFixture` / `RuntimeNettyHttpServerFixture` / `RuntimeNettyFastHttpServerFixture` | NIO echo + 自定义 codec、`HttpServerCodec` HTTP 服务、raw ByteBuf HTTP；601-610 / 620-623 |
| 反射 | `RuntimeReflectionFixture`(=93) / `RuntimeUnsafeFixture`(=94) | forName/newInstance/invoke/setAccessible/Modifier；`sun.misc.Unsafe` CAS/allocateInstance |
| 数学/加密 | `RuntimeBigIntegerFixture`(=96) / `RuntimeDigestFixture`(=95) / `RuntimeRandomFixture`(=97) | BigInteger 全运算面、SHA-1/SHA-256/MD5 已知向量、种子化 Random/SecureRandom |
| 时间/区域 | `RuntimeTimeLocaleFixture`(=99) / (`RuntimeLibraryCompatibilityFixture` LocalDate=104, Calendar=105) | Locale.forLanguageTag/SimpleDateFormat+UTC/Date；java.time |
| 三方 JSON | `RuntimeThirdPartyCoroutineFixture.kt` + `RuntimeFastJsonValue` + `RuntimePlatformMigrationFixture` | jackson-databind（含 `Separators`/`DefaultPrettyPrinter` 类初始化面）=402、gson、fastjson=403、fastjson2=404、okio `Buffer.sha256`、commons-lang3 `ArrayUtils`；org.json+UUID=91/92；合并面=401 |
| 三方 Rx | 同上 `.kt` | RxJava3 Observable/Flowable/Single/Maybe/Completable、Schedulers、背压、错误/取消；411-413 |
| Kotlin 协程 | 同上 `.kt` | runBlocking/async/Channel/flow 管道/withTimeoutOrNull/supervisorScope；301-305 |
| Android 框架 | `MainActivity`（LAUNCHER）/ `RuntimeService` / `RuntimeBoundService` | Activity 全生命周期+触摸+Handler+动态视图+媒体（MediaPlayer/VideoView/HLS/AudioManager/AudioDeviceInfo）；started Service；bound Service（独立进程 `:bound`、自定义权限、Binder.onTransact 位集）。**生命周期 fixture 面**：onCreate/onStart/onResume 追加 lifecycleLog token；设备直跑线（UI/媒体/服务）VM 缺口容错落便携首帧树（TextView "target ok"，桥接出画输入） |
| 生命周期 fixture | `RuntimeLifecycleApp` / `RuntimeLifecycleProvider` | Application 子类持静态 `lifecycleLog`（**字段名契约**：runtime_contract 按名读取）+ ContentProvider：`attachBaseContext;provider.onCreate;onCreate;activity.*;` token 语义同 AOSP 顺序（lifecycle_smoke 序断言面） |
| Android 框架 | `RuntimeBindingFixture` / `RuntimeBinderFixture` / `RuntimeIntentFixture`(=98) / `RuntimeAndroidSpecials` | bindService/linkToDeath/transact 跨任务派发；Intent/Bundle 往返；Bundle=127/Intent=15 检查项 |
| Android 框架 | `RuntimeLibraryCompatibilityFixture` (583 行) | Context 全家（files/cache/dataDir/createDeviceContext…）、PackageManager(=103)、SharedPreferences、动态 BroadcastReceiver、SQLite、资源 getColor/getDrawable、assets 读取、正则=101、StringReader/Writer=102、泛型/注解/Objects/Optional=112/113/115、`androidx.constraintlayout`（runtime_primary 布局根） |

### Native 兼容测试 .so（CMake/NDK，C++20，x86_64 + arm64-v8a）

- `libhardened_payload.so`：`__attribute__((constructor))` cookie、导出 `hp_mix_7f` / `hp_alive_7f`（跨库活性/完整性）
- x86_64 设备从 APK 选择 `lib/x86_64` 并经同 ABI Android native backend 执行；
  arm64 设备从 `lib/arm64-v8a` 进入自研 ELF loader/AArch64 CPU。
- `libhardened_fixture.so`：构建产物带 payload/log/dl 的 DT_NEEDED；设备运行时由
  Guest 模块图和自研 ELF loader 解析，不使用宿主 linker；
  constructor 初始化、`/proc/self/status` 与进程身份读取、滚动 XOR 字符串解码、
  `dladdr` 自省、`__android_log_print`；`JNI_OnLoad` 校验 cookie/
  `reserved==NULL`/版本协商返回 `JNI_VERSION_1_6`
- JNI 面（绑定 host 侧 `com.coke.vm.HardenedNativeFixture`，预期值见既有 `GuestNativeLibraryTest.kt`）：
  静态导出 `a/b/c` + `Java_com_coke_vm_HardenedNativeFixture_register` 走 `RegisterNatives` 注册 a-g 共 7 个方法；
  `nativePthreadProbe` 通过 `Java_*` 导出验证 pthread attrs/tid/name/mutex/spin 和
  `FUTEX_WAKE_OP`；`nativeSyscallProbe` 验证 mmap/mprotect/munmap、pipe、getrandom、
  clock_gettime 和 Guest `dlopen/dlsym`；独立 `libhardened_advanced.so` 由 lld
  生成 packed RELR，并通过 `libhardened_ifunc_provider.so` 验证 external IFUNC
  和 `dl_iterate_phdr`；`libhardened_android_packed.so` 验证 legacy Android
  packed RELA：
  `a(I)I` 跨库混合、`b()Ljava/lang/String;`="vm-hardened-so"、`c()I` dladdr+pid 键、`d([B)[B` 滚动 XOR+数组 JNI 拷贝+空指针 ThrowNew、
  `e()V` ThrowNew(`IllegalArgumentException`,"hardened-native-failure")、`f()I` 跨库完整性、`g()I` JNI 上调 Java 静态回调(0x4f21)
- 注意：**target-app 的 Java 侧没有 `System.loadLibrary`**——加载测试面属于 host/VM 侧。
  arm64 设备从 APK `lib/arm64-v8a/` 提取并进入自研 Guest VM；x86_64 设备从
  `lib/x86_64/` 提取并进入同 ABI Android native backend

### 三方库（依赖面 = VM 内 classpath/链接测试面）

fastjson 1.2.83、fastjson2 2.0.26、gson 2.11.0、jackson-databind 2.18.2、
kotlinx-coroutines-core 1.10.2、netty 4.1.118.Final（buffer/codec/codec-http/handler/transport）、
okio 3.18.2、okhttp 4.12.0、rxjava 3.1.10、slf4j-api 2.0.16、commons-lang3 3.17.0、
androidx.constraintlayout 2.0.4、androidx.drawerlayout 1.2.0（guest 侧由 runtime.dex 垫片提供同名类，
真类在宿主物化层）。
dex 规模 6 个 classes*.dex（三方占大头）。

### 资源/媒体面

- `res/layout/runtime_primary.xml`：**androidx.DrawerLayout 根（原生侧滑菜单）+ `<include>`**、约 20 个 id；
  内容面 = 原生 Toolbar（guest lib `android.widget.Toolbar` -> 宿主真 Toolbar：标题/子标题/汉堡导航/
  溢出菜单，菜单项点击经 `nativeDispatchViewMenuClick` 回灌）× ScrollView 的 section 卡片（Basics /
  Selection / Lists & grids / Layouts / Dialogs & feedback / Network / Media / Runtime status；其中
  Basics 含 AutoCompleteTextView（guest 建议项镜像 -> 宿主真下拉），Selection 含 DatePicker /
  TimePicker（宿主真 Material 选择器，年月日/时分经 `nativeDispatchViewFields` 双向同步）），
  抽屉面 = 200dp start 抽屉（NavigationView
  风格：深色头图 + 48dp 列表行 + 当前项 accent 高亮）。guest 侧是 runtime.dex 的
  `androidx.drawerlayout.widget.DrawerLayout` 垫片（mDrawerOpen + DrawerListener 语义）；宿主物化层把
  同一节点换真 androidx DrawerLayout——边缘滑动手势/滑动动画/遮罩/阴影是原生行为，开合经快照
  `kPropDrawerOpen` 与 `nativeDispatchViewDrawer` 双向同步。`runtime_footer.xml`（被 Layouts section
  `<include>` 的编译布局小卡）；`runtime_compiled.xml`（最小编译二进制 XML 探针）
- `runtime_primary.xml` 各 section 的 **widget 画廊**（抽屉菜单切换；节选）：
  - **Basics**：EditText 键入回灌、AutoCompleteTextView（guest 建议项镜像 → 宿主真下拉）、
    Switch / ProgressBar 状态物化；
  - **Selection**：CheckBox / RadioGroup+RadioButton / ToggleButton / CheckedTextView /
    SeekBar / RatingBar（XML 膨胀 + performClick 回灌 + checked/progress/rating 状态桥接），
    以及 DatePicker / TimePicker（宿主真 Material 选择器，年月日/时分双向同步）；
  - **Component lab**：横向滚动的 DEX VM / Native host / Bridge 拓扑芯片、双列权重卡片、
    可推进的 ProgressBar、Show/Hide details 展开折叠，以及 Detect → Materialize → Render
    阶段条；全部复用既有 click/progress/visibility 回灌协议；
  - **Component lab / modern lists**：真实 `RecyclerView` + `LinearLayoutManager` +
    `RecyclerView.Adapter/ViewHolder` 的行列表，以及 `ViewPager2` +
    `FragmentStateAdapter` 三页 Fragment 分页；宿主将 RecyclerView 和 ViewPager2 分别
    物化为真实 androidx 容器，分页当前索引经 `kPropPagerItem` 同步。
  - **Lists & grids**：ListView（`ArrayAdapter` item 行映射为宿主原生列表行，
    点击按 position/id 回灌 `OnItemClickListener`）、Spinner（adapter 全量标签
    映射为宿主真下拉，选中位置回灌 `OnItemSelectedListener`）、GridView
    （原生行列布局，列数由 `kPropGridColumns` 同步）；
  - **Layouts**：RelativeLayout / TableLayout + `<include layout="@layout/runtime_footer"/>`
    编译布局小卡（`runtime_compiled.xml` 为最小编译二进制 XML 探针）；
  - **Dialogs & feedback**：`Show VM dialog` 经 lib `android.app.Dialog` + `Window` 弹出
    宿主叠加层（dim 遮罩 + 多根物化 + Dismiss 回灌）；`Show AlertDialog` 经 lib
    `android.app.AlertDialog.Builder`（标题/正文/三键），按钮点击回灌
    `DialogInterface.OnClickListener`；`Show Toast` 经 lib `android.widget.Toast` → 宿主
    `ToastBridge` 用真系统 Toast 呈现；`Show PopupMenu` 经 lib `android.widget.PopupMenu`
    → 宿主真 `android.widget.PopupMenu`（原生弹层动画/阴影/外点关闭），菜单项点击经
    `nativeDispatchPopupEvent(token,0,index)` 回灌 `OnMenuItemClickListener`，外点关闭回灌
    `OnDismissListener`；`Show PopupWindow` 经 lib `android.widget.PopupWindow`，内容树登记为
    独立叠加窗口根（无 dim、按锚点坐标定位，宿主物化浮层卡片 + elevation），外点关闭经
    `nativeDispatchPopupEvent(token,1,0)` 回灌 `OnDismissListener`；
  - **Network**：`Fetch Baidu HTML (OkHttp)` 按钮经 OkHttp 4.12（lib `javax.net.ssl` →
    宿主 `TlsBridge` 真 TLS）请求 https://www.baidu.com/，把响应源码（HTTP 状态 + 截断后的
    HTML）写进下方输出文本框；
  - **Media / Runtime status**：ImageButton / ImageView / VideoView（MP4 与 HLS）+
    线程 / IO / 能力状态。
- 宿主交互回灌：EditText 键入 → guest `setText` + `TextWatcher` 三回调；登记
  `OnLongClickListener` 的视图（画廊标题）长按 → guest `performLongClick`；SeekBar 拖拽 →
  guest `OnSeekBarChangeListener`（fromUser=true + 起止跟踪）；DatePicker/TimePicker 字段 →
  `nativeDispatchViewFields`；弹层点击/外点 → `nativeDispatchPopupEvent`。
  section 的 ScrollView 由宿主物化为真 `android.widget.ScrollView`（内容可滚动）
- `res/layout-land/runtime_primary.xml`：横屏限定符变体；`values-zh`、`values-night`、`values/styles.xml`：区域/夜间/样式限定符
- `res/raw/runtime_tone.wav` + `runtime_video.mp4`、`res/drawable/runtime_photo.jpg`：MediaPlayer/VideoView/资源解码
- `assets/activity_runtime.xml`：AssetManager 流读取

## 既有测试覆盖对照

| 既有测试面 | target-app 对应 | 结论 |
| --- | --- | --- |
| 基础语义自检 7 项（classInit/catch/nested/array/string/monitor/inherit） | 语义面由 `RuntimeCapabilities`/`RuntimeCollections`/`RuntimeSuspending*`/`RuntimeConcurrency` 等类覆盖得更宽，断言口径 = **哨兵 int**（apk_run_smoke 断言表） | 覆盖面已扩大，断言口径已迁移 |
| lifecycleLog 顺序（`attachBaseContext;provider.onCreate;onCreate;activity.onCreate;activity.onStart;activity.onResume;`，Application+Provider+Activity 三件套） | `RuntimeLifecycleApp` + `RuntimeLifecycleProvider` + `MainActivity` 三件套（token 语义同 AOSP 顺序；`lifecycleLog` 字段名契约保留） | **等价**（lifecycle_smoke 序断言已迁入） |
| 首帧（单 TextView，textSize 16/padding 48，像素金样） | 便携首帧树（TextView "target ok"，textSize 16/padding 48）+ 桥轨结构断言（ViewSnapshot 字段/revision/首帧标记；自绘像素轨已退役） | **口径迁移**（render_smoke 桥接断言形） |

## 怎么用

「自定义动画」页面演示 AI 等待态的三点加载动画：`DotsView` 自绘三个圆点，
由无限循环的 `ValueAnimator` 驱动相位、位移和明暗变化；两个
`LoadingIndicatorView` 分别放在 AI 消息区和底栏，共享同一个自绘控件。
页面还演示了工具进度文案的最短停留、只保留最后一条更新以及 hide() 停止动画。
同一页继续验证 `ObjectAnimator`、`ViewPropertyAnimator` 和
`StateListAnimator`：三者都复用 Guest 主线程帧泵并驱动真实 View 属性。

1. **APK 导入主用法**：执行 `./gradlew :target-app:assembleDebug`，启动宿主后点击
   「导入 APK」选择 `target-app-debug.apk`。UI 会把文件上传到设备内 MCP，
   通过 `install_apk` 安装后再点击应用网格中的「Minimal Android」。
   测试走与普通应用相同的生命周期、首帧物化和常驻会话链路；该 APK 不再进入宿主 assets。
2. **VM 语义辅助测试（可选）**：按 `app/src/main/cpp/tests/core/apk_run_smoke.cc` 的引导链加载——
   boot classpath = runtime.dex，app loader = 本 APK（`Session::Open` + `AddAppDexFile` +
   绑定 `default_app()` LoaderState）。fixture 选取 = `Lcom/coke/target/<Class>;` + 方法名 + 签名，
   `InvokeMethod` 后断言哨兵 int
   （代表性哨兵：reflection=93、unsafe=94、digest=95、bigInteger=96、random=97、intent=98、timeLocale=99、
   regex=101、stringIO=102、packageManager=103、localDate=104、calendar=105、map=106、suspendingInit=107、
   susEntry=108、genericReflection=109、mappedBuffer=110、delayedQueue=111、annotation=112、objects=113、
   androidValue=114、valueUtil=115、capabilities.run=283、协程 301-305、三方 401-413、netty 601-623）。
3. **自动化导入回归**：`tools/imported_apk_tests.sh` 构建独立 APK，通过进程内 MCP 上传/安装/启动，
   点击应用条目，并断言 `firstFrame.present` 与真实 View 物化。
4. **Native 测试 .so**：从 APK `lib/<abi>/` 提取 `libhardened_payload.so` + `libhardened_fixture.so`，
   经 Guest Native VM 的 ELF loader 和 AArch64 CPU 加载（先 payload 后 fixture，
   `JNI_OnLoad` 版本协商），不使用宿主 `dlopen/dlsym`；
   JNI 方法经 host 侧 `com.coke.vm.HardenedNativeFixture` + `register()`（`RegisterNatives`）驱动，预期值参考既有 `GuestNativeLibraryTest.kt`。

## 构建说明

前置：Android SDK（platforms `android-37.0`、build-tools 36.0.0、NDK 27.2+/28.2、CMake 3.22.1）、JDK 25、Gradle 9.6.0。

```bash
# 仓库根工程内直接构建（AGP 9.3.0 由根 build.gradle.kts apply false 备好）
gradle :target-app:assembleDebug            # 或 ./gradlew :target-app:assembleDebug
# 产物：target-app/build/outputs/apk/debug/target-app-debug.apk
```

- Kotlin 由 AGP 9 内建 Kotlin 编译（无需声明 kotlin 插件，`.kt` 自动处理）
- 三方依赖版本在 `target-app/build.gradle.kts` 内联（已验证组合：fastjson 1.2.83 / fastjson2 2.0.26 /
  gson 2.11.0 / jackson-databind 2.18.2 / kotlinx-coroutines-core 1.10.2 / netty 4.1.118.Final /
  okio 3.18.2 / okhttp 4.12.0 / rxjava 3.1.10 / slf4j-api 2.0.16 / commons-lang3 3.17.0 / constraintlayout 2.0.4 /
  androidx.drawerlayout 1.2.0）
- 如需代理拉取依赖：`export GRADLE_OPTS="-DsocksProxyHost=127.0.0.1 -DsocksProxyPort=10808 -DsocksProxyVersion=5"`

## 当前组织方式

1. **模块归位**：target-apk 源码入顶层 `target-app/`，接根工程出 APK。
2. **测试迁移**：
   - apk_run_smoke → 哨兵 int 断言表（34 类分发契约；VM 语义面一组 + 已知缺口面 GAP 观测，api_matrix 口径）
   - lifecycle_smoke → lifecycle fixture（`RuntimeLifecycleApp`/`RuntimeLifecycleProvider`/`MainActivity`
     三件套，lifecycleLog 序断言迁移；`lifecycleLog` 字段名契约保留）
   - render_smoke → 桥接断言（首帧管线 phase 序保留；像素金样改桥轨结构断言：协议侧
     ViewSnapshot 字段/revision/首帧标记）
   - 设备 APK：宿主不把 target-app 打入 assets；测试只使用独立
     `target-app-debug.apk`，从宿主「导入 APK」入口经 MCP 进入应用网格
3. **渲染轨收敛**：删像素光栅化输出（FrameBuffer 产出、8x8 字体光栅、PresentFrame 位图轨、
   nativeGetLastFrame 位图链）；保留 traversal/Canvas/measure/layout 与 draw 命令记录（缝A/缝B 输入引擎）。
4. **独立 APK 路径**：测试模块、settings include 与 assets 状态以当前仓库为准；所有测试
   APK 均经 MCP 导入。

## 冒烟验收记录

- 2026-11-17（旧定位，`/tmp` 构建，emulator-5554 arm64-v8a / API 36）：`adb install` +
  `am start -W` 冷启动成功、34/34 类 `Class.forName` 加载通过、native `.so` 依次 `System.load`
  （dlopen + `JNI_OnLoad` 返回 1.6）通过。
- 2026-11-17（历史记录，归位后 `gradle -p <repo> :target-app:assembleDebug`）：
  当时代码基线的 `/tmp` 构建产物冒烟等价；设备侧重装冒烟通过。当前 APK 的 dex
  数量和体积已变化，以现构建产物为准。
- 2026-11-20（MuMu 模拟器 127.0.0.1:16384，宿主 `com.dexvm.host`，Gallery 画廊会话）：
  widget 画廊全量物化验证——DrawerLayout 边缘手势/导航按钮开合双向同步、真 Toolbar
  标题/子标题/汉堡/溢出菜单、AutoCompleteTextView 宿主下拉、EditText 键入回灌、
  SeekBar 拖动回灌、DatePicker/TimePicker 字段回灌、Dialog/AlertDialog 叠加弹窗、
  Toast 宿主真提示、PopupMenu（Copy/Share/Delete 点击回灌 + 外点关闭）、PopupWindow
  （elevation 浮层卡片 + 外点关闭回灌）；断言 = `uiautomator dump` 真控件树 +
  logcat `DexVmUiBridge/DexVmDialog/DexVmPopup` 事件。
- 2026-12-02（本机可见 Android Emulator `emulator-5554`，API 37 arm64）：
  宿主 VM 加载测试 APK，语义、资源、首帧和 Guest native fixture 全部通过；
  `JNI_OnLoad version=65542`；`uiautomator` 抓到真实 Guest Gallery/TextView 树。
- 2026-12-05（API 37 模拟器）：独立 `target-app-debug.apk` 经设备内 MCP 导入并启动，
  `firstFrame.present` 与 `DexVmUiBridge materialized rev=` 断言通过；宿主底部说明文字已移除。
