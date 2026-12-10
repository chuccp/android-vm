# Bridge Runtime 计划

> 状态：target-app 无 `runtime.dex` 主链已跑通，继续收敛语义覆盖
>
> 目标：验证 Guest VM 通过宿主对象句柄与反射加载 Activity/View，逐步替代
> `runtime-libs` 的 Android Framework 实现。
>
> 当前约束：不加载真正的 `runtime-libs/runtime.dex`。Guest 先加载
> `runtime-lib` 产出的 `android-base.apk`；目标 APK 已定义的类优先，剩余类
> 再按需从宿主反射。
>
> 2026-12-10 方向修订：当前采用窄桥加对象句柄模式。运行路径不存在
> `HostViewBridge`、`HostViewClassMap` 或 `NarrowHostBridge`；宿主对象统一经
> `HostUiBridge` 的 handle、`View`/`Context` 基类 seam 和按需反射访问。

## 1. 背景与已验证结果

当前启动与窄桥入口：

```text
BridgeBoot
  -> android-base.apk
  -> target-app dex
  -> ScanBridgeDemand
  -> HostUiBridge handle/reflection
  -> host Activity/View
```

窄桥模式约定：

- Java 侧只暴露固定、可审计的宿主操作；
- Guest View 的公开状态和布局语义不复制到宿主桥；
- 需要宿主真实对象的操作通过稳定 handle 转发；
- 不存在的操作明确失败，不生成默认返回值；
- 宽桥扫描和批量反射仅作为历史实验，不属于当前运行路径。

当前已经验证两个最小反射桥接探针：

```text
Guest intrinsic
  -> host JNI
  -> Class.forName
  -> real host Activity/View
  -> reflection method call
  -> result back to Guest VM
```

已验证：

- 宿主可以反射解析 `android.app.Activity`、`android.view.View`、
  `android.view.ViewGroup`、`android.widget.Button` 等类；
- 可以绑定当前真实运行的 `MainActivity`，而不是构造未 attach 的 Activity；
- 可以通过反射创建宿主 `Button`；
- 可以反射执行 `Button.setText` 和 `Button.getText`；
- 可以把 Activity 和 View 的字符串结果回灌 Guest VM；
- 上述探针在未加载真正的 `runtime.dex` 时通过。

当前限制：

- Guest 普通 DEX 已能解析宿主 Android/AndroidX 描述符；
- 宿主构造器、实例方法、静态方法和实例/静态字段都有 handle 映射；
- Activity 生命周期、`setContentView`、ViewGroup 树、Scene 和首帧已接通；
- 平台 View 由宿主创建，Guest 保存代理与宿主 handle；
- 仍有少量探针和复杂 Widget 语义需要继续补，尤其是宿主集合到 Guest
  集合图的投影、`MotionEvent`/触摸长尾和真实第三方 APK 回归。

## 2. 目标

建立可切换的 Bridge-only Runtime：

```text
Guest DEX
  -> Bridge VClass
  -> native bridge
  -> host object registry
  -> reflection Class/Method
  -> real host Activity/View
```

首期目标不是复制全部 Android Framework，而是完成一个可观测闭环：

```text
Guest Activity
  -> setContentView
  -> Guest ViewGroup/TextView/Button
  -> host View materialization
  -> layout/draw
  -> host click
  -> Guest OnClickListener
  -> Guest state update
  -> host View redraw
```

## 3. 总体架构

### 3.1 Guest 侧

目标 APK 的应用类和 Activity 子类仍由 Guest VM 执行。`runtime-libs` 中对应的
Android Framework 描述符改由 Bridge VClass 提供。

例如：

```text
Guest MyActivity extends android.app.Activity
  onCreate()              -> Guest DEX
  super.onCreate()        -> Activity Bridge
  setContentView(view)    -> Activity Bridge

Guest Button
  setText(String)         -> TextView/Button Bridge
  setOnClickListener()    -> callback Bridge
```

### 3.2 Host 侧

宿主维护统一对象注册表：

```text
hostHandle -> Object
hostHandle -> Object type
hostHandle -> generation
```

所有 Activity/View 构造、属性和方法调用都在宿主主线程执行。Guest VM 工作线程
通过请求队列等待宿主主线程结果。

### 3.3 Native 桥

Native 桥只负责：

- Guest 参数到宿主参数的编解码；
- host handle 生命周期；
- JNI 调用；
- Host Exception 到 Guest Exception 的转换；
- 回调请求投递。

禁止在 native 层复制 Activity/View 状态机。

### 3.4 自动生成，而非逐类手写

`target-app` 当前包含 13,366 个 DEX 类定义，其中 767 个是 `android.*`
定义；参考项目 `zhihu` 的静态 Android 需求面包含 1,253 个类和 11,522 个
成员。逐类、逐方法手写 Bridge 不可维护。

Bridge 必须从目标 APK 的实际 DEX 引用自动生成：

```text
target APK DEX
  -> type_ids / method_ids / field_ids
  -> 只保留实际引用的 android.* 成员
  -> Host Class.forName + reflection
  -> signature index
  -> runtime VClass/VMethod registration
```

实现拆成两个内存索引，不依赖预生成的 JSON 文件：

1. `DemandIndex`
   - 来源：目标 APK 的 DEX 引用；
   - 用途：只生成目标代码真正引用的类和成员；
   - 输出：class、method descriptor、field descriptor 和引用次数。
2. `HostSignatureIndex`
   - 来源：宿主 `Class.getDeclaredMethods/Fields/Constructors`；
   - 用途：验证 Guest 描述符能否映射到宿主实现；
   - 输出：参数、返回类型、静态属性、可见性和可调用性。

两者在 VM 启动时直接匹配并写入进程内 `BridgeRegistry`。Runtime 按需定义
VClass，而不是为所有 Android API 预先生成方法。

```text
target APK
  -> DEX scan
  -> in-memory BridgeRegistry
  -> lazy VClass/materialization
```

JSON 最多只能作为可选的调试导出，不能作为加载的前置条件。

规则：

- D8 生成的 `android.*` API outline 不属于真实 Framework 实现，不能当作桥接来源；
- 目标 APK 自己的类和 AndroidX 类继续由 Guest DEX 执行；
- 只对宿主真正拥有的类生成反射代理；
- 同一 descriptor 的 overload 必须按完整方法描述符匹配；
- 第一批只处理 AOSP public/protected 面；
- hidden/package-private 方法单独列入显式 bridge 清单；
- 自动生成失败必须产出 unsupported 报告，不得静默生成空方法。

## 4. 分阶段计划

### 阶段 0：固化现有探针

任务：

- 将当前 View/Activity 探针封装成可重复运行的 debug 测试；
- Guest 侧使用最小 DEX 主动调用桥类，不再由 C++ 直接调用 intrinsic；
- 保留 `bridge-only` 与 `runtime-libs` 两种运行开关；
- 实验日志明确打印当前模式。

验收：

```text
bridge.mode=bridge-only
bridge.activity=com.dexvm.host.ui.MainActivity
bridge.view=android.widget.Button
bridge.text=Bridge Button
```

### 阶段 1：泛化类映射

任务：

- 将 `HostViewClassMap` 泛化为 `HostClassMap`；
- 扫描目标 APK 的 DEX `type_ids/method_ids/field_ids`；
- 建立 demand-driven 的内存 `BridgeRegistry`；
- 支持 Activity、Context、View、ViewGroup、Widget；
- 为每个映射类建立 `VClass`；
- 使用 `getDeclaredMethods/getDeclaredFields/getInterfaces/getSuperclass`
  构建 Guest 可见 API；
- 使用 `name + 参数描述符 + 返回描述符` 标识方法；
- 首期只支持 public/protected API，未支持 API 明确报错。

验收：

- Guest DEX 能解析真实的 `Landroid/app/Activity;`；
- Guest DEX 能解析真实的 `Landroid/widget/Button;`；
- 父类、接口、构造器和方法签名与宿主 API 对齐；
- 映射数量与实际 DEX 引用数量可核对；
- 未映射成员输出完整 descriptor 清单。

### 阶段 2：通用对象句柄与调用器

任务：

- 实现 host object registry；
- 实现 `create/invoke/getField/setField/release`；
- 建立 Guest `VObject*` 与 host handle 的双向映射；
- handle 回收后递增 generation；
- 支持 primitive、String、host object、View 和 callback 参数；
- Host 异常转换为 Guest 异常；
- 增加超时、对象泄漏和重复释放诊断。

验收：

- Guest 对象重复调用命中同一宿主对象；
- release 后旧 handle 被拒绝；
- 多次 Activity/View 创建和销毁无宿主对象泄漏。

### 阶段 3：Activity 生命周期

任务：

- 注册真实的 `android.app.Activity` Bridge VClass；
- Guest Activity 子类构造函数调用 Activity Bridge；
- 绑定一个真实 attached 宿主 Activity；
- 实现 `setContentView`；
- 实现 `findViewById`；
- 实现 `getWindow/getResources/getApplicationContext`；
- 实现 `runOnUiThread`；
- 由宿主生命周期驱动 Guest `onCreate/onStart/onResume/onPause/onStop/onDestroy`。

约束：

- 不使用反射直接构造未 attach 的 `Activity`；
- Guest Activity 生命周期默认方法可以在 Bridge 或 Guest 基类中实现；
- Guest Activity 子类的覆写方法必须由 Guest VM 执行。

验收：

```text
phase activity.create
phase activity.onCreate
phase activity.onStart
phase activity.onResume
phase firstFrame.present
phase activity.onPause
phase activity.onStop
phase activity.onDestroy
```

### 阶段 4：View 树与宿主物化

任务：

- 支持真实描述符：
  - `android.view.View`
  - `android.view.ViewGroup`
  - `android.widget.TextView`
  - `android.widget.Button`
  - `android.widget.LinearLayout`
  - `android.widget.FrameLayout`
- 实现 `Button/TextView` 的 `Context` 构造器映射；
- 实现 `ViewGroup.addView/removeView`；
- 实现 `ViewGroup.LayoutParams`；
- 实现 `setText/getText`；
- 实现背景、padding、visibility 和尺寸属性；
- 将 Activity 内容根绑定到宿主 View 容器。

验收：

- Guest 创建 `LinearLayout`、`TextView`、`Button`；
- `setContentView` 后宿主显示对应控件；
- measure/layout/draw 正常；
- Guest 对象句柄与宿主 View 一一对应。

### 阶段 5：输入与回调

任务：

- 建立 host callback handle；
- 支持 `OnClickListener/OnLongClickListener`；
- 宿主控件点击通过 callback handle 回调 Guest VM；
- Guest 回调修改按钮文本；
- 更新 Guest View 属性并同步到宿主 View；
- 支持主线程与 VM 工作线程重入，避免死锁。

验收：

```text
initial=Android Button
click.count=1
final=Clicked 1
```

### 阶段 6：覆盖率与回退

任务：

- 扫描目标 APK 实际引用的 Android 类和方法；
- 每次运行输出 `bridged/guest/unsupported` 统计；
- 未支持方法不得静默返回默认值；
- Bridge-only 不自动回退 `runtime.dex`；失败必须给出明确诊断；
- 已由 `android-base.apk` 或目标 APK 定义的描述符不重复从宿主反射。

验收：

- `target-app` 的未支持项有明确清单；
- 每个新增桥接方法都有设备调用证据；
- 回退模式日志清晰可区分。

## 5. 测试矩阵

| 测试 | 无 runtime.dex | 验证内容 |
| --- | --- | --- |
| View bridge probe | 是 | Button 创建、setText/getText |
| Activity bridge probe | 是 | 真实 Activity 绑定、反射调用 |
| Guest DEX bridge probe | 是 | Guest 字节码解析并调用桥类 |
| Activity lifecycle | 是 | attach、生命周期和内容根 |
| Host View tree | 是 | ViewGroup/TextView/Button |
| Input callback | 是 | 点击回灌 Guest |
| target-app smoke | 是 | 首屏、生命周期和主要交互 |
| third-party smoke | 是 | OCR/登录等真实调用面 |
| runtime-libs regression | 否 | 既有完整框架行为 |

## 6. 删除 runtime-libs 的门槛

只有全部满足时才考虑停止打包或删除 `runtime-libs`：

- Guest APK 在不加载真正 `runtime.dex` 的情况下启动；
- Activity 全生命周期通过；
- View 树可 measure/layout/draw；
- Button/TextView 交互和回调通过；
- `target-app` 没有未解释的 `Unsupported`；
- 至少一个真实第三方 APK 通过首屏和核心交互；
- 多次启动/退出无 host handle 泄漏；
- 无主线程与 VM 线程死锁；
- API 35/36 设备回归通过；
- 可随时切回 `runtime-libs` 验证差异。

## 7. 当前首里程碑

首个可交付闭环：

```text
无 runtime-libs
  -> Guest DEX 创建 Activity 子类
  -> onCreate 调用 Bridge Activity
  -> setContentView(LinearLayout)
  -> addView(TextView)
  -> addView(Button)
  -> 宿主显示
  -> 点击 Button
  -> Guest listener 执行
  -> Button 文本更新
```

在该闭环通过前，不删除 `runtime-libs`，也不把当前 synthetic bridge 探针视为
完整 Android Framework 替代。

## 8. 2026-12-10 实测进展

`target-app` 直接扫描结果：

```text
候选框架/JDK 类引用: 2,164
方法引用:           8,548
字段引用:             442
宿主可解析类:       2,073
未解析类:              91
宿主匹配方法:       7,678
```

扫描范围目前包括：

```text
android.*
java.*
javax.*
jdk.*
sun.*
dalvik.*
```

已接通：

- 扫描结果只保存在进程内，不生成 JSON；
- `ClassLinker::FindClassImpl` 可调用 Bridge resolver 动态创建 VClass；
- 自动展开宿主父类和接口闭包；
- DEX method reference 与宿主反射方法完整签名匹配；
- 动态挂载方法到 Bridge VClass；
- 构造器、静态方法和实例方法进入统一的 bridge dispatch；
- 主 Looper 返回 Guest Looper，`Looper.getThread()` 返回当前 Guest Thread。

当前无 `runtime-libs` 的推进结果：

```text
phase frameworkState ok
phase application.create ok
phase application.attachBaseContext ok
phase provider[0].create ok
phase provider[0].attachInfo ok
phase provider[0].onCreate ok
phase application.onCreate ok
phase activity.create ok
phase activity.attach ok
phase activity.onCreate FAIL
```

新的失败点是 AndroidX 初始化时 Java 集合/迭代器返回默认空值：

```text
java.util.Set.iterator -> null
java.util.Iterator.hasNext on null
```

这说明下一阶段不能再把 Java 对象方法作为默认桩。需要为宿主 Java 对象增加
通用 handle：

- 构造器创建真实宿主对象；
- Guest 对象保存 host handle；
- get/put/iterator/add/size 等实例方法转发宿主反射；
- 对象返回值建立新的 Guest proxy；
- 回调对象反向映射。

在集合、迭代器和常用 JDK 值对象桥接完成前，`target-app` 不能继续进入
布局和首帧阶段。
