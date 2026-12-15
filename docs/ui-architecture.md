# DexVM UI 架构规范（最终版）

> 文档状态：最终架构规范（目标实现）  
> 实现状态：核心目标已实现（SCN1 v11、宿主 Scene Runtime 模块化、Guest Choreographer 帧回调、GuestUiDispatcher 串行帧循环、Window Runtime/ViewRootRuntime、ViewSnapshot 身份与帧字段、NodeIdentity/ResourceIdentity 及宿主适配）；后续继续按兼容性矩阵补齐 API  
> 基线日期：2026-12-14  
> 兼容目标：直接运行未经修改的 Android APK，不排除应用或 API 类别
>
> 适用范围：Guest View、Scene 协议、宿主 Scene Runtime、输入回灌和平台控件适配  
> 文档效力：新增 UI 能力、协议字段和宿主组件时，以本规范为准

## 代码框架总览

本文描述最终目标架构，不表示当前代码已经全部迁移完成。代码标记含义：

- **现有**：仓库已有对应源码或链接目标。
- **扩展**：在现有职责上拆分、补齐或重写。
- **目标**：最终架构要求新增的组件。

未单独标记的路径表示代码已经存在，但仍需按本规范补齐职责和接口。

### 模块与代码位置

| 层 | 代码位置 | 权威状态 | 输出 |
| --- | --- | --- | --- |
| Guest Android API | `runtime-lib/src/main/java/android/**` | Guest View、Widget、Canvas、Looper 等公开状态 | APK 可调用的 Android API |
| Framework Semantics | `app/src/main/cpp/core/framework_*`、`app/src/main/cpp/framework/**` | View/Window/Resource 的 Guest 行为 | 可执行 Guest 语义 |
| Guest UI Execution | `runtime-lib/src/main/java/android/os/**`、`app/src/main/cpp/framework/ui_dispatcher.*`（目标） | 逻辑 UI 线程、message、dirty 和 traversal 顺序 | 串行 UI 执行 |
| Window Runtime | `app/src/main/cpp/runtime_session/guest_window.*`（扩展）、`app/src/main/cpp/framework/view_root_runtime.*`（目标） | GuestWindow、ViewRoot、focus、Insets、Surface | 多窗口状态 |
| ViewSnapshot | `app/src/main/cpp/bridge/ui_bridge_protocol.*`（扩展） | 某一 UI 一致状态点的不可变 Guest 树 | `ViewSnapshot` |
| Scene Exporter | `app/src/main/cpp/bridge/scene_protocol.*`、`app/src/main/cpp/render_contract/**` | 无业务状态；只做映射和序列化 | `SCN1` |
| Host Scene Runtime | `app/src/main/java/com/dexvm/host/scene/**` | 当前 Host revision、显示缓存和 Adapter binding | Canvas、Host View、Plugin |
| Session Transport | `app/src/main/java/com/dexvm/host/runtime/{GuestSessionPump,GuestSurfaceHost}.java`、`app/src/main/java/com/dexvm/host/NativeBridge.java` | frame poll、窗口尺寸和 JNI contract | Guest/Host 帧与事件传输 |
| MCP / Diagnostics | `app/src/main/java/com/dexvm/host/mcp/**`、`SceneDiagnostics`（目标） | 自动化查询和诊断索引 | UI dump、输入和日志 |
| Platform Capabilities | `runtime-lib/src/main/java/android/{net,bluetooth,hardware,location,media}/**`（目标扩展）、`app/src/main/java/com/dexvm/host/platform/**` | 系统服务状态、权限和 opaque handles | Guest 平台 API |

### 依赖方向

```text
runtime-lib Android API
        |
        v
Framework Semantics
        |
        v
Guest UI Execution + Window Runtime
        |
        v
Immutable ViewSnapshot
        |
        v
Scene Exporter
        |
        v
SCN1
        |
        v
Host Scene Runtime
        |
        +--> Canvas Painter
        +--> Host Widget Adapter
        +--> Surface/WebView Plugin
```

禁止反向依赖：

- Guest View/Framework 不依赖 Host `GuestSceneView`。
- `scene_protocol` 不根据 Guest 类名选择 Host Widget。
- `ScenePainter` 不回写 Guest checked/selection/scroll/focus。
- Host Adapter 不持有 Guest `VObject*`。
- Host 不从节点尺寸推断 Drawer、Popup 或滚动容器。

### 主链入口

| 阶段 | 当前入口 | 最终入口 |
| --- | --- | --- |
| 输入进入 Guest | `NativeBridge.nativeDispatchTouch()` | `InputRouter -> Guest UiDispatcher` |
| Host Scene 拉取 | `GuestSessionPump` | 同一传输面，加入 frame token/vsync |
| Guest 树捕获 | `BuildSnapshotFromGuest()` | 同一入口，输出不可变 ViewSnapshot |
| Scene FULL/PATCH | `SubmitSceneFrame()` | `SCN1` 全量与 patch |
| Host 解码 | `SceneDecoder` | `SceneCodec` |
| Host 提交 | `GuestSceneView.setScene()` | transactional `SceneStore` |
| Canvas / Proxy | `SceneCanvasBand`、Host proxy | `ScenePainter + AdapterRegistry + Plugin` |

### 建议阅读顺序

1. 第 1-3 章：总体架构、最终原则和代码分层。
2. 第 5 章：`SCN1`、NodeIdentity、ResourceIdentity 和内容语义。
3. 第 6-8 章：ViewSnapshot、帧生命周期、输入状态机和 render order。
4. 第 9 章：TextView、ImageAdapter 和通用 Adapter。
5. 第 10-12 章：线程、错误和性能。
6. 第 13-16 章：目标文件树、验收和固定决策。

## 1. 架构定义

DexVM UI 采用“Guest 语义 + VM 场景导出 + 宿主混合呈现”的统一模型。

```text
Guest Java
  View / ViewGroup / Widget / Window
          |
          v
Guest UI Execution Runtime
  logical Looper / Handler / Choreographer
  traversal / input dispatch / focus / animation
          |
          v
Guest Window / ViewRoot Runtime
  Activity / Dialog / Popup / Insets / IME / Surface
          |
          | immutable ViewSnapshot
          v
VM Scene Exporter
  normalize / resolve resources / assign semantic roles
          |
          | SCN1 SceneFrame / ScenePatch
          v
Host Scene Runtime
  codec / store / geometry / painter / adapters
  viewport / overlay / input / plugin / accessibility
          |
          | Canvas / Host Android View / Surface Plugin
          v
Android display
```

最终版固定采用三种呈现路径：

| 路径 | 用途 |
| --- | --- |
| Canvas | 普通视觉节点、背景、文本、图像和 Scene DrawCommand |
| Host View | 需要平台行为的输入、选择、范围、媒体和系统控件 |
| Plugin | Surface、WebView、独立编辑器和其他原生窗口能力 |

每个节点在协议中选择一条主渲染路径，不允许同一节点同时进入 Canvas 文本绘制和
宿主 TextView 文本绘制。

## 2. 最终原则

### 2.1 状态单一权威

- Guest View/Widget 拥有 Guest 语义状态；声明为 `HOST_PLUGIN` 的独立内容由插件
  拥有其内部内容状态。宿主 Scene Runtime 不拥有这两类业务状态。
- VM Scene Exporter 只派生不可变 Scene 数据。
- 宿主 Scene Runtime 保存显示缓存和会话索引，不回写 Guest 业务状态。
- 宿主 Android View 是呈现对象，不是 Guest Widget 状态副本。

### 2.2 语义优先

Scene 表达节点能力，而不是 Guest 类名：

- 可点击、可编辑、可选择。
- 有范围、可滚动。
- 是模态层、Drawer 或 Surface。

VM 框架层可以根据 Guest Framework 类型派生 semantic role；Scene 生成后，宿主
只按 semantic role、visual trait、renderPath 和 typed property 决策，不根据类名
选择控件、布局、事件或绘制。

蓝牙、网络、传感器和 GPS 不属于 UI semantic Role。它们通过独立的平台
Capability 框架管理，详见 [`platform-capabilities.md`](platform-capabilities.md)。

### 2.3 Guest 行为、宿主呈现

- Guest 决定 listener、focus、checked、progress、Drawer 和 Guest-owned 滚动范围。
- 声明为 `HOST_PLUGIN` 的独立 Surface/WebView 由插件维护其内部内容和滚动状态，
  并通过 Scene 语义上报必要状态。
- 宿主决定使用 Canvas、Android View 还是插件完成呈现。
- 宿主不得从尺寸、层级、颜色或类名重新推断 App 业务状态。

### 2.4 单向数据流

```text
Guest state change
  -> SceneFrame / ScenePatch
  -> Host scene update

Host input
  -> InputRouter
  -> Guest semantic event
  -> Guest state change
  -> SceneFrame / ScenePatch
```

宿主本地临时态只允许是 press、hover、fling 插值和动画中间帧，且必须能被新
Scene revision 覆盖。

### 2.5 事务式 Scene 更新

全量帧和 patch 都必须在临时结构上完成校验，再原子提交为新 revision。解码或
校验失败不得破坏当前有效 Scene。

### 2.6 单入口输入

所有触摸、按键、滚轮、手势、IME 和语义控件事件都进入 `InputRouter`。禁止在
Adapter、Overlay 或某个宿主控件中建立旁路输入状态机。

### 2.7 未经修改的 APK

- APK 安装包、DEX、Manifest 和资源不得为运行而改写。
- 不添加包名、签名、进程名或应用名称特判。
- UI 行为和能力选择不依赖应用专用类名分支。
- Java、Kotlin、AndroidX、Compose、自定义 View 和三方 Native 都进入兼容范围。
- 未支持能力必须表现为可定位的实现缺口，并进入兼容性矩阵，不得从产品范围中
  排除对应 APK。

## 3. 分层职责

### 3.1 Guest UI Runtime

位置：

```text
runtime-lib/src/main/java/android/view/**
runtime-lib/src/main/java/android/widget/**
runtime-lib/src/main/java/android/graphics/**
```

职责：

- View 树和父子关系。
- View/Widget 公开状态、listener、focus 和 touch dispatch。
- measure、layout 和 draw 组合逻辑。
- UI logical thread、Looper、Handler、Choreographer 和 message ordering。
- Drawer、Dialog、Popup、ScrollView 和 RecyclerView 的 Guest 行为。
- Window、ViewRoot、focus、Insets 和 Surface 的生命周期语义。
- 在一致 UI 状态点输出不可变 ViewSnapshot。

Guest UI Runtime 不持有宿主 `jobject`，不读取宿主 View 字段。

### 3.2 Guest UI Execution 与 Window Runtime

每个 `AppProcess` 拥有一个串行执行的 Guest UI Dispatcher：

```text
GuestUiDispatcher
  GuestLooper
  GuestMessageQueue
  GuestHandler
  GuestChoreographer
  UiTaskSerialGate
  FrameScheduler
```

约束：

- View 树、Window、Drawable、focus 和 UI callback 必须进入同一逻辑 UI 队列。
- GuestTask 可以在不同 Carrier 上迁移执行，但同一 Dispatcher 不得并发执行两个
  UI 临界区。
- `Handler.post`、`View.post`、`runOnUiThread` 和 Choreographer callback 进入
  同一 UI 队列。
- 阻塞 IO/Native 操作结束通过 message 返回 UI Dispatcher。
- UI thread identity 由 Guest 逻辑线程决定，不直接等同于宿主 OS 线程。

Choreographer 与帧回调：

Guest UI Runtime 必须提供 `android.view.Choreographer` 及其
`Choreographer.FrameCallback` 兼容面，最低要求包括：

- `getInstance()`、`postFrameCallback()`、`postFrameCallbackDelayed()`、
  `removeFrameCallback()`、`getFrameTimeNanos()`、`getFrameDelay()` 和
  `setFrameDelay()`。
- `getInstance()` 绑定当前 Guest 线程的 Looper；主 UI 线程实例使用主 Looper。
- 帧回调必须在下一个 Guest UI 帧边界按注册顺序派发
  `doFrame(long frameTimeNanos)`。已通过 `removeFrameCallback()` 移除的回调不得
  再执行；延迟回调按延迟时间生效。
- `View.postOnAnimation()` 和 `View.postOnAnimationDelayed()` 必须转为
  Choreographer 帧回调，不得退化为普通 `Handler.post()`。
- 帧回调、`Handler` 消息、输入和 `measure/layout/draw` 必须共用同一个 Guest UI
  串行队列。帧回调在 traversal 之前派发，回调中触发的 `requestLayout()` /
  `invalidate()` 必须由同一帧 traversal 处理并反映到 ViewSnapshot。
- `frameTimeNanos` 使用 Guest 单调时钟的纳秒值，回调运行在主 Guest UI 线程。
- 沿用每个 AppProcess 现有的主循环和帧节奏，不额外创建并行 UI 线程，也不建立
  绕过主循环的第二套消息队列。

Window Runtime：

```text
AppProcess
  WindowManagerRuntime
    ActivityWindow -> ViewRootRuntime
    DialogWindow   -> ViewRootRuntime
    PopupWindow    -> ViewRootRuntime
```

每个 GuestWindow 至少包含：

```text
processId
windowId
windowType
rootViewId
token
focus
visibility
bounds
insets
surfaceState
generation
```

SceneLayer 是 GuestWindow 的显示投影，不是第二套 Window 对象。

### 3.3 VM Scene Exporter

位置：

```text
app/src/main/cpp/bridge/**
app/src/main/cpp/render_contract/**
app/src/main/cpp/framework/**
```

职责：

- 遍历 immutable ViewSnapshot。
- 解析 APK 资源、DrawCommand、图片和 Drawable。
- 归一化为 SceneNode。
- 计算对象身份、layer、semantic role、visual trait 和 render path。
- 生成 SceneFrame 与 ScenePatch。
- 执行 revision、长度、资源和对象引用约束。

Exporter 不执行宿主类解析，不用宿主 Android 类名模拟 UI 业务逻辑。

### 3.4 Host Scene Runtime

```text
GuestSceneView
  SceneCodec
  SceneStore
  SceneGeometry
  ScenePainter
  HostWidgetAdapterRegistry
  InputRouter
  ViewportController
  OverlayController
  EditorController
  SurfaceController
  AccessibilityAdapter
  SceneDiagnostics
```

## 4. 宿主组件规范

### 4.1 `GuestSceneView`

只负责：

- 接收 `setScene(bytes)`。
- 调度 `SceneCodec` 和 `SceneStore`。
- 组合各控制器。
- 转发 Android 生命周期、尺寸和无障碍入口。
- 暴露诊断快照。

不得承载节点索引、Scene 字段解码、Widget 属性同步、Drawer 扫描、Overlay
推断、滚动算法或点击识别。

### 4.2 `SceneCodec`

- 校验 magic、version、kind、长度和 revision。
- 解码 Frame、Patch、Layer、Node、Resource 和 typed property。
- 校验重复 key、类型错误、截断 payload 和资源上限。
- 生成不可变协议对象。

全量帧失败时保留旧 Scene；patch 失败时请求新的全量 Scene。超大输入必须在
大块分配前拒绝。

### 4.3 `SceneStore`

`SceneStore` 是当前 Scene 的唯一宿主索引，维护：

- processId。
- windowId -> nodes。
- revision。
- NodeIdentity -> node。
- (windowId, parentId) -> ordered children。
- layerId -> layer。
- ResourceIdentity -> resource。
- NodeIdentity -> viewport。
- modal focus scope。
- generation。

提交流程：

1. 校验 patch base revision。
2. 在临时结构应用 upsert 和 remove。
3. 校验节点、父节点、layer 和资源引用。
4. 原子替换当前 revision。
5. 发布单一 `SceneCommittedEvent`。

常见查询必须使用索引，不允许为 Drawer、Scrollable 或 Overlay 逐帧扫描全树。

### 4.4 `SceneGeometry`

- 全局、局部和 viewport 坐标转换。
- matrix、translation、scale 和 rotation。
- ancestor clip 与 viewport clip。
- z-order 和 render item 顺序。
- damage 变换与合并。

Canvas 与 Host View 必须消费同一几何结果。禁止在不同控制器重复实现坐标换算。

### 4.5 `ScenePainter`

- 创建和管理 Canvas render band。
- 绘制背景、文本、图像和 Scene DrawCommand。
- 应用 clip、alpha、matrix 和 tint。
- 对未知 Canvas 资源产生明确错误。

Painter 不创建 Android View，不修改 SceneStore，不处理输入。

### 4.6 `HostWidgetAdapterRegistry`

选择规则：

```text
select(node.semanticRole, node.visualTraits, node.renderPath)
```

匹配顺序：

1. 精确 semantic role + required traits。
2. 同一 role 的通用 Adapter。
3. 无匹配则标记节点错误。

类名不参与匹配。

### 4.7 `HostWidgetAdapter`

统一接口：

```text
supports(node) -> boolean
create(context, node) -> ViewBinding
update(binding, node)
onInput(binding, routedEvent)
describeAccessibility(binding, node)
release(binding)
```

`ViewBinding` 至少包含：

- host View。
- processId。
- windowId。
- objectId。
- generation。
- semantic role。
- 当前 SceneNode。
- Adapter 受控状态。

Adapter 不持有 SceneStore，不直接调用 `NativeBridge`，不执行全局输入仲裁。

### 4.8 `InputRouter`

- 进行命中测试和 gesture 管理。
- DOWN 时选择候选 owner。
- slop 后执行受控 owner 接管。
- UP/CANCEL 时结束手势。
- 生成 raw Guest event 或 semantic Guest event。
- 记录回灌失败。

### 4.9 `ViewportController`

- 管理 `SCROLLABLE` 节点。
- 维护视觉插值、fling 和 clamp。
- 将滚动输入回灌给 viewport owner。
- 为 Painter 和 Adapter 提供 viewport clip。

Guest View 或平台 Plugin 是 offset/range 的语义来源。宿主不得扫描页面判断主
滚动容器。

### 4.10 `OverlayController`

- 根据 SceneLayer 管理 modal、Popup、Dialog 和 Drawer。
- 计算 dim、card region、focus scope 和 outside-tap policy。
- 提供统一 Overlay render order。
- 向 InputRouter 提供当前可交互 layer。

不得通过节点尺寸、父类名或 `dim > 0` 推断 Overlay。

### 4.11 `EditorController`

- 管理 `TEXT_EDITABLE` 节点的宿主输入代理。
- 同步 IME composition、selection 和 editorAction。
- 协调 Canvas 文本隐藏与宿主 editor 显示。
- 维护焦点和软键盘生命周期。

### 4.12 `SurfaceController`

- 管理 Surface、WebView 和 plugin 节点。
- 绑定和解绑 native window。
- 管理插件 View 生命周期、可见性和层级。
- 在插件命中范围内接收平台输入。

### 4.13 `AccessibilityAdapter`

- 从 role、trait、range、collection 和 state 构建虚拟无障碍树。
- 将无障碍动作转换为 Guest semantic event。
- 保持 NodeIdentity、bounds 和 focus scope 一致。

## 5. `SCN1` Scene 协议

最终协议为 `SCN1 SceneFrame / ScenePatch`。

### 5.1 Envelope

```text
Envelope
  magic: "SCN1"
  kind: FULL | PATCH
  flags: u32
  revision: u32
  payload_length: u32
  payload
```

- FULL 建立新基线。
- PATCH 只在 base revision 匹配时应用。
- payload 长度必须与声明一致。
- 任意截断、越界或非法类型使整帧失败。

### 5.2 Frame 与 Patch

```text
SceneFrame
  processId
  revision
  snapshotId
  frameToken
  viewport
  layers
  nodes
  resources

ScenePatch
  processId
  baseRevision
  revision
  snapshotId
  frameToken
  viewport
  upsertLayers
  upsertNodes
  removeNodeIds
  upsertResources
  releaseResourceIds
  damage
```

`upsertLayers` 只携带新增或变更的层。层集合发生删除（例如 Dialog/Popup 关闭）
时，Exporter 重新发送全量 Scene 建立基线，避免补丁携带无法表达的删除语义。

### 5.3 SceneNode

```text
SceneNode
  identity
    processId
    windowId
    objectId
    generation
    layerId

  tree
    parentId
    childIndex

  geometry
    bounds
    matrix
    clip
    zOrder

  presentation
    renderPath: CANVAS | HOST_VIEW | PLUGIN
    contentKind: GROUP | DRAW | TEXT | IMAGE | SURFACE | CUSTOM_CONTENT
    semanticRole
    visualTraits
    opacity
    background
    text
    image
    drawCommands

  interaction
    enabled
    focusable
    clickable
    longClickable
    editable
    selectable
    checked

  typedProperties
  resourceRefs
```

`objectId` 在 Guest window 生命周期内稳定。generation 变化表示 Adapter binding、
资源和相关缓存必须重建。`parentId` 必须在同一 `windowId` 内解析。

### 5.4 Node 与 Resource Identity

```text
NodeIdentity
  processId
  windowId
  objectId
  generation

ResourceIdentity
  processId
  resourceId
  generation
  contentHash
```

- generation 必须由 Guest identity registry 产生，不得使用固定常量。
- objectId/slot 被复用时 generation 必须变化。
- Adapter binding、输入 owner、图片和资源缓存的 key 必须引用对应 identity。
- 旧 generation 的异步资源回调必须被丢弃。
- SceneLayer 必须引用 `windowId`，Window 根节点由 Layer 显式指定。

SceneResource：

```text
SceneResource
  identity
  payloadKind
  dimensions
  density
  colorSpace
  payload
```

资源无法转换为 Scene DrawCommand/DrawableSpec 时，允许使用 Guest raster fallback
生成有界 EncodedImage；不得让 Host 反射 Guest Drawable 字段或静默丢图。

### 5.5 Semantic Role

contentKind、semanticRole 和 renderPath 是三个正交字段：

```text
contentKind  描述节点承载什么内容
semanticRole 描述节点具有什么行为
renderPath   描述由谁负责呈现
```

例如一张可点击图片：

```text
contentKind = IMAGE
semanticRole = ACTION_CLICK
renderPath = CANVAS
```

| Role | 行为 |
| --- | --- |
| `CONTAINER` | 子节点组合和裁剪 |
| `TEXT_DISPLAY` | 静态文本 |
| `TEXT_EDITABLE` | 文本编辑和 IME |
| `ACTION_CLICK` | 主动作和点击 |
| `TOGGLE` | 二态或选中态 |
| `CHOICE` | Radio/Choice |
| `RANGE` | 连续或离散值 |
| `COLLECTION` | List/Grid/Adapter |
| `SCROLLABLE` | 水平或垂直 viewport |
| `DRAWER` | 可开合侧边层 |
| `IMAGE` | 图像 |
| `MEDIA` | 视频、音频和媒体控件 |
| `SURFACE` | 独立绘制 Surface |
| `WEB_CONTENT` | WebView 类插件 |
| `TOOLBAR` | 标题、导航和菜单 |
| `DIALOG_ROOT` | 模态窗口根 |
| `POPUP_ROOT` | 非阻塞或外点关闭浮层 |

辅助 trait：

```text
CLICKABLE
LONG_CLICKABLE
CHECKABLE
SELECTABLE
FOCUSABLE
HORIZONTAL_SCROLL
VERTICAL_SCROLL
HAS_TEXT
HAS_IMAGE
HAS_MENU
HAS_NAVIGATION
```

Role 决定行为，trait 决定能力组合，visual trait 只影响样式适配。

### 5.6 Typed Property

```text
Property
  key: u16
  type: u8
  length: u32
  payload
```

类型：

```text
BOOL
I32
U32
F32
STRING_UTF8
RECT_I32
POINT_I32
COLOR_ARGB
BYTES
NODE_REF
RESOURCE_REF
```

- 已知 key 必须匹配类型。
- 未知 key 可按 length 安全跳过，但不进入模型。
- 重复 key 直接拒绝。
- 字符串、bytes 和资源均有独立上限。
- 节点和资源引用必须合法。

宿主内置 key `1 = PLATFORM_WIDGET (U32)`，仅在同一 semantic role 内选择平台
控件变体（例如 `TOGGLE` 下的 CheckBox/Switch、`RANGE` 下的 SeekBar/ProgressBar），
不替代 role/trait/renderPath 选择，也不携带或匹配 Guest 类名。

### 5.7 Scroll 语义

每个 `SCROLLABLE` 节点携带：

```text
axis
viewportSize
contentSize
offset
range
overScrollX
overScrollY
scrollState
viewportOwner: GUEST_VIEW | HOST_PLUGIN
```

ViewportController 只做呈现和事件转换，不推断滚动容器，不定义业务滚动范围。

### 5.8 Overlay 语义

SceneLayer：

```text
windowId
kind
zOrder
modal
dimColor
dimAlpha
focusScope
outsideTapPolicy
rootCardBounds
visibility
transitionProgress
```

Drawer 节点：

```text
side
open
progress
scrimColor
scrimAlpha
```

OverlayController 与 InputRouter 只消费这些字段。

### 5.9 Render Path

- `CANVAS`：Scene 必须提供完成绘制所需资源和命令。
- `HOST_VIEW`：AdapterRegistry 必须找到唯一 Adapter。
- `PLUGIN`：必须提供 plugin type 和稳定 plugin id。

节点缺少对应数据时进入 ERROR 状态，不得静默降级成 FrameLayout 或空 View。

## 6. 数据流

### 6.1 Immutable ViewSnapshot

ViewSnapshot 是 VM 内部 Guest UI 状态的不可变捕获，不是 Host 协议：

```text
ViewSnapshot
  processId
  snapshotId
  frameToken
  capturedAt
  windows[]
  nodes[]
  resources[]
  damage[]
```

ViewSnapshotNode：

```text
identity
parentIdentity
childOrder
viewState
measuredGeometry
semanticCapabilities
drawRecordRef
resourceRefs
dirtyFlags
diagnostics
```

Snapshot 提交后不得引用可变 Guest Java 对象或裸 `VObject*`。

### 6.2 Frame Lifecycle

```text
Input queue
  -> GuestUiDispatcher
  -> MessageQueue callbacks
  -> Choreographer animation callbacks
  -> requestLayout / invalidate dirty state
  -> ViewRoot measure -> layout -> draw/record
  -> immutable ViewSnapshot
  -> Scene Exporter FULL/PATCH
  -> Host SceneStore commit
  -> Canvas / Adapter / Plugin present
```

没有 UI dirty state 时不得反复执行完整 traversal 和全量 Snapshot。Host 的
vsync/frame callback 与 Guest Choreographer 通过 frame token 对齐。

### 6.3 Host Commit

```mermaid
sequenceDiagram
    participant Guest as Guest UI Runtime
    participant Export as Scene Exporter
    participant Codec as SceneCodec
    participant Store as SceneStore
    participant Runtime as Scene Runtime
    participant Android as Android UI

    Guest->>Export: immutable ViewSnapshot
    Export->>Codec: SCN1 FULL/PATCH
    Codec->>Store: validated model
    Store->>Store: transactional commit
    Store->>Runtime: SceneCommittedEvent
    Runtime->>Android: paint / adapters / plugins
```

Patch 不得携带未变化资源的完整内容。删除节点时同时释放其 Adapter binding、
插件和独占资源。

## 7. 输入状态机

### 7.1 Gesture

```text
gestureId
sequenceId
downTime
pointer map
hitChain
candidateOwner
activeOwner
```

Owner：

| Owner | 路径 |
| --- | --- |
| `MODAL` | 当前 modal focus scope |
| `PLUGIN` | Surface/WebView |
| `EDITOR` | IME 编辑节点 |
| `HOST_WIDGET` | HostWidgetAdapter |
| `VIEWPORT` | Scroll/Drawer |
| `GUEST` | Guest raw input |

### 7.2 Guest Raw 默认路径

普通 Guest View、ViewGroup 和自定义 View 的默认输入路径是原始 MotionEvent：

```text
Host MotionEvent
  -> InputRouter
  -> Guest input queue
  -> Guest ViewRoot
  -> ViewGroup.dispatchTouchEvent
       -> onInterceptTouchEvent
       -> child dispatch
       -> onTouchEvent
       -> listener
```

Host 不得仅凭 Scene bounds 命中普通 Guest View 后直接合成 object click。直接
合成会绕开 Guest ViewGroup 拦截、pressed 状态、child 竞争和自定义触摸逻辑。

Host Widget 输入路径只用于 `renderPath = HOST_VIEW` 且 Adapter 明确声明输入能力
的节点。Adapter 收到 routed event 后仍需生成统一 SemanticEvent 回灌 Guest。

### 7.3 路由顺序

1. 模态层存在时，先把命中限制在 focus scope。
2. 命中 Surface/WebView 时选择 Plugin 为 candidate owner。
3. 可编辑节点选择 EditorController 为 candidate owner。
4. `HOST_VIEW` 且声明平台输入能力的节点选择 Host Widget Adapter。
5. 其余普通 Guest 节点选择 Guest raw input。
6. MOVE 越过 slop 且命中链包含 `SCROLLABLE/DRAWER` 时，viewport 可接管为
   active owner。
7. 未被接管时，由 candidate owner 接收当前手势。

viewport 接管必须向原 owner 发送 `CANCEL`。一次手势结束后才允许重置 owner。

### 7.4 Semantic Event

```text
SemanticEvent
  eventId
  sequenceId
  nodeIdentity
  semanticRole
  kind
  payload
```

kind：

- click / longClick
- focus
- text / selection / editorAction
- checked
- range
- adapterSelection
- drawerOpen
- popupAction
- accessibilityAction

同一 Guest 行为不能同时由 raw MotionEvent 和语义事件驱动。

## 8. Render Order 与 Clip

### 8.1 RenderItem

```text
RenderItem
  nodeIdentity
  contentKind
  renderPath
  layerId
  zOrder
  bounds
  clip
  damage
```

排序：

```text
layer zOrder
  -> node zOrder
  -> tree order
  -> render path stable order
```

Canvas band 和宿主子 View 使用同一 RenderItem 顺序。不得一边绘制完整节点表，
一边仅通过 `bringToFront()` 调整真实 View。

### 8.2 有效 Clip

```text
ancestor clip
  ∩ viewport clip
  ∩ overlay hole
  ∩ node clip
```

SceneGeometry 生成最终 clip。Painter 和 Adapter 只消费结果。

## 9. Adapter 规范

### 9.1 Adapter 分类

| Adapter | Role |
| --- | --- |
| `TextAdapter` | `TEXT_DISPLAY` |
| `EditableAdapter` | `TEXT_EDITABLE` |
| `ActionAdapter` | `ACTION_CLICK` |
| `ToggleAdapter` | `TOGGLE/CHOICE` |
| `RangeAdapter` | `RANGE` |
| `CollectionAdapter` | `COLLECTION` |
| `ToolbarAdapter` | `TOOLBAR` |
| `MediaAdapter` | `MEDIA` |
| `ImageAdapter` | `IMAGE` |
| `SurfaceAdapter` | `SURFACE` |
| `WebContentAdapter` | `WEB_CONTENT` |
| `ContainerAdapter` | `CONTAINER` |

### 9.2 Binding 生命周期

Binding key：

```text
processId / windowId / objectId / generation
```

生命周期：

```text
create
  -> bind
  -> update on changed properties or generation
  -> detach on node removal
  -> release when unreferenced
```

### 9.3 TextView 实现路径

TextView 的最终实现由 Scene 语义和 `renderPath` 决定，不读取 Guest 类名。

#### 静态文本

普通标签、标题、状态文字和说明文字：

```text
semanticRole = TEXT_DISPLAY
renderPath = CANVAS
```

路径：

```text
TextView state
  -> TEXT_DISPLAY SceneNode
  -> ScenePainter
  -> StaticLayout / Canvas.drawText
```

Scene 属性包括：

```text
text
textSize
textColor
gravity
maxLines
ellipsize
letterSpacing
lineSpacing
includeFontPadding
textSpans
padding
background
```

此路径不创建宿主 TextView。点击、长按和焦点由 Scene flags 与 InputRouter
处理。

#### 平台文本控件

需要平台文本控件行为时：

```text
semanticRole = TEXT_DISPLAY
renderPath = HOST_VIEW
```

路径：

```text
SceneNode
  -> HostWidgetAdapterRegistry
  -> TextAdapter
  -> 宿主 TextView
```

`TextAdapter`：

- 创建并复用宿主 TextView。
- 按 Scene 属性更新文本、字号、颜色、gravity、padding 和字体。
- 使用 processId + windowId + objectId + generation 维护 binding。
- 未变化的属性不重复写入。
- 不根据类名选择控件。
- 不执行点击和焦点仲裁。

宿主 TextView 与 `ScenePainter` 不能同时绘制同一节点的文本。

#### 可编辑文本

```text
semanticRole = TEXT_EDITABLE
renderPath = HOST_VIEW
```

路径：

```text
SceneNode
  -> EditableAdapter
  -> EditorController
  -> IME / selection / editorAction
  -> Guest semantic event
```

可编辑节点显示由 EditorController 协调。活动 editor 与 Canvas 文本不能同时显示。
文本、selection、composition 和 editorAction 均通过 InputRouter 产生语义事件。

#### 点击和焦点

TextView 的 role/renderPath 不决定输入语义：

```text
FLAG_CLICKABLE
FLAG_LONG_CLICKABLE
FLAG_FOCUSABLE
```

由 InputRouter 消费并回灌 Guest。Host View 路径不得建立旁路点击状态机。

### 9.4 `ImageAdapter`

`ImageAdapter` 只处理：

```text
semanticRole = IMAGE
renderPath = HOST_VIEW
```

`renderPath = CANVAS` 的图像节点由 `ScenePainter` 解码并调用
`Canvas.drawBitmap()`，不会创建宿主 Android `ImageView`。

适用场景：

- 需要宿主 ImageView 的 ScaleType；
- 需要平台圆角、着色或图片控件行为；
- 需要将图片作为可点击或可聚焦平台节点参与 InputRouter；
- 业务节点明确选择 `HOST_VIEW` 渲染路径。

创建：

```text
ImageBinding
  ImageView view
  cacheKey
  generation
  ownedDrawable
```

ImageAdapter 支持的 Scene 属性：

```text
imageSource
  RESOURCE_REF
  ENCODED_BYTES
  PIXEL_BUFFER

scaleType
tintColor
alpha
cornerRadii
contentDescription
```

图片装载规则：

1. `RESOURCE_REF` 从 SceneResource 解析。
2. `ENCODED_BYTES` 使用有界 Bitmap 解码。
3. `PIXEL_BUFFER` 校验宽高、像素数量和缓冲区长度。
4. 圆角通过绘制边界裁切或宿主 Drawable 实现。
5. 缓存 key 必须包含图片源身份和 generation：
   - `RESOURCE_REF`：processId + ResourceIdentity；
   - `ENCODED_BYTES`：processId + windowId + 长度 + 内容摘要 + generation；
   - `PIXEL_BUFFER`：processId + windowId + 宽高 + 内容摘要 + generation。
6. 图片缓存不得跨 Guest Process 复用。

更新规则：

- 图片身份和 generation 不变时不重复解码。
- ScaleType、tint、alpha 和 contentDescription 分别按差异更新。
- 图片内容变化时替换 Drawable，并释放 Adapter 自己持有的旧 Drawable。
- 节点删除或 generation 变化时释放 ImageView 和独占资源。

错误规则：

- 图片数据非法时节点进入 ERROR。
- 不得用透明空图或宿主默认占位图静默冒充成功。
- Resource 缺失必须记录 NodeIdentity 和 ResourceIdentity。

ImageAdapter 不负责：

- Guest ImageView 的业务状态。
- 点击和焦点语义，统一由 InputRouter 处理。
- Surface、VideoView 或 WebView。
- Canvas 路径的图像绘制。
- 从 Guest 对象地址直接读取 Bitmap。

### 9.5 Adapter 不变量

- 不按类名选择。
- 不发送 raw touch。
- 不修改 Guest state。
- 不持有失效 SceneNode。
- 不重复应用未变化属性。
- 不在构造阶段执行阻塞平台调用。
- 所有 Android View 操作在主线程执行。

## 10. 线程与生命周期

| 线程 | 工作 |
| --- | --- |
| Guest UI Dispatcher | View/Window/Drawable/focus/UI callback 的串行逻辑执行 |
| Guest Carrier | 执行 UI Task 或其他 GuestTask；不得并发进入同一 UI Dispatcher |
| Session worker | JNI 会话入口、frame production 和 Host 通信 |
| Host main | SceneCodec/Store、View 创建、IME、Overlay 和绘制 |
| Host bridge worker | 字体、TLS、反射、通知等非 UI 能力 |

- 同一 AppProcess 的 UI Dispatcher 在任意时刻只允许一个临界 UI Task。
- UI Task 更换 Carrier 时必须恢复 Guest logical thread identity。
- View 树、Window、focus 和 Drawable 状态只能从 UI Dispatcher 修改。
- SceneStore 和 Android View 对象只在主线程访问。
- Guest `VObject*` 不得跨线程或跨 Scene 边界传递。
- Snapshot 必须在 Guest UI Dispatcher 的一致状态点捕获。
- Surface native window 由 SurfaceController 按主线程生命周期管理。
- Activity 销毁时依次停止输入、停止 frame polling、释放 Adapter/Plugin、清空
  SceneStore。
- Guest Process 切换时清理旧 process 的 Scene、binding、资源和缓存。

## 11. 错误策略

| 错误 | 处理 |
| --- | --- |
| magic/version 错误 | 拒绝帧并记录协议错误 |
| revision 不匹配 | 请求全量 Scene |
| 节点或资源引用非法 | 拒绝整帧 |
| 资源超限 | 拒绝整帧 |
| Adapter 缺失 | 节点进入 ERROR，记录 role/trait |
| Plugin 创建失败 | 显示明确插件占位 |
| 输入目标已删除 | 取消手势并向 Guest 发 CANCEL |
| Surface 失效 | 解绑并释放 native window |
| 主线程更新超时 | 记录诊断 |

错误不得通过返回空对象、默认 FrameLayout 或伪成功值处理。

## 12. 性能规范

60 Hz 下单帧预算为 16.7 ms。主线程合并计算 decode、patch apply、store commit、
geometry、Adapter update 和 invalidation。

固定要求：

- GuestUiDispatcher 合并同一逻辑帧内的 UI callback 和 dirty state。
- 无 layout/draw dirty 时不执行完整 traversal 和 Snapshot。
- Host vsync/frame token 与 Guest Choreographer 通过帧边界同步。
- 稳定帧不创建新 View。
- 未变化节点不重复写属性。
- Drawer 开合不全量重排 View 树。
- 普通滚动只更新 viewport 范围。
- patch 不触发全树节点扫描。
- 全量 snapshot 只用于基线或 revision 失效。
- 所有缓存带 revision 或 generation，并在删除、资源释放、process 切换时失效。

`SceneDiagnostics` 记录：

- revision 和 frame kind。
- node/layer/resource/damage 数量。
- decode/store/update 耗时。
- Canvas band 数量。
- Adapter create/update/release 数量。
- 输入到 Guest 回灌耗时。
- 协议错误和 Adapter 缺失。

逐节点日志必须由诊断开关控制。

## 13. 详细目标文件结构

Guest/VM：

```text
runtime-lib/src/main/java/android/view/**
runtime-lib/src/main/java/android/widget/**
runtime-lib/src/main/java/android/graphics/**
runtime-lib/src/main/java/android/os/**

app/src/main/cpp/framework/
  ui_dispatcher.*
  view_root_runtime.*
  lifecycle_driver.*
  render.*

app/src/main/cpp/runtime_session/
  guest_window.*
  guest_session.*
  presentation_state.*

app/src/main/cpp/bridge/
  ui_bridge_protocol.*
  scene_protocol.*
  ui_bridge_input.*

app/src/main/cpp/render_contract/
  scene_graph.h
  draw_model.h
```

Host Scene：

```text
app/src/main/java/com/dexvm/host/scene/
  GuestSceneView.java
  GuestEditorView.java
  GuestSurfaceHostView.java
  ApkDrawableLoader.java
  SceneMediaResolver.java
  codec/
    SceneCodec.java
    SceneReader.java
    SceneWriter.java
  model/
    SceneStore.java
    SceneIndex.java
    SceneCommittedEvent.java
    SceneSemantics.java
    SceneFrame.java
    SceneNode.java
    SceneLayer.java
    ScenePatch.java
    SceneResource.java
    SceneTypedProperty.java
  geometry/
    SceneGeometry.java
    SceneClipResolver.java
    SceneHitTester.java
  paint/
    SceneCanvasBand.java
    SceneCanvasRenderer.java
    ScenePainter.java
    SceneDrawableDecoder.java
    SceneDrawCommandDrawable.java
  adapter/
    HostWidgetAdapterRegistry.java
    HostWidgetAdapter.java
    ViewBinding.java
    SceneAdapterEnvironment.java
    HostViewBinder.java
    HostViewSupport.java
    NodeImageSupport.java
    TextAdapter.java
    EditableAdapter.java
    ActionAdapter.java
    ToggleAdapter.java
    RangeAdapter.java
    CollectionAdapter.java
    ToolbarAdapter.java
    ImageAdapter.java
    MediaAdapter.java
    SurfaceAdapter.java
    WebContentAdapter.java
    ContainerAdapter.java
  controller/
    InputRouter.java
    ViewportController.java
    OverlayController.java
    EditorController.java
    SurfaceController.java
    SceneRoutedEvent.java
  accessibility/
    AccessibilityAdapter.java
  diagnostics/
    SceneDiagnostics.java
```

## 14. 测试与验收

### 14.1 协议

- FULL/PATCH round-trip。
- revision mismatch。
- 非法 magic/version。
- 截断 payload。
- 重复 property key。
- 未知 property 安全跳过。
- 节点和资源引用校验。
- NodeIdentity/ResourceIdentity 的 windowId、generation 和 contentHash。
- 节点、layer、资源、字符串上限。

### 14.2 Scene

- 多 layer 顺序。
- Activity/Dialog/Popup Window 与 SceneLayer 一一投影。
- Drawer 打开和关闭。
- Dialog/Popup focus scope。
- viewport offset/range。
- generation 和资源释放。
- 多 App 切换后的 Scene 清空。

### 14.3 渲染

- Canvas 文本、图像和 DrawCommand。
- 所有 Host Widget Adapter。
- Surface/WebView 插件。
- 未知 Drawable 的 Guest raster fallback。
- clip、matrix、rotation、alpha 和 zOrder。
- 无重复文本、错位裁剪和 viewport 外真实 View。

### 14.4 输入

- click、longClick、focus 和 IME。
- 普通 View 原始 MotionEvent 经 Guest ViewRoot/ViewGroup 分发。
- Toggle/Range/Adapter 语义回灌。
- Drawer 手势。
- Modal outside-tap。
- Surface 输入。
- viewport owner 接管和 CANCEL。
- 一次手势只产生一条 Guest 语义路径。
- GuestUiDispatcher 串行执行，Carrier 切换不破坏逻辑 UI 线程身份。

### 14.5 无障碍

- role -> accessibility node。
- range 和 collection。
- focus scope。
- action 回灌。
- UI dump 与视觉节点身份一致。

### 14.6 Choreographer 与帧调度

- `getInstance()` 在主 UI 线程返回绑定主 Looper 的实例。
- `postFrameCallback()` 在下一帧执行且只执行一次，`frameTimeNanos` 单调递增。
- `removeFrameCallback()` 后回调不再执行。
- `postFrameCallbackDelayed()` 按延迟时间执行。
- 同一帧内多次注册按顺序派发，不重复触发。
- `View.postOnAnimation()` / `postOnAnimationDelayed()` 走 Choreographer 帧回调。
- 回调中触发 `requestLayout()` / `invalidate()` 后，同帧 ViewSnapshot 反映变化。
- 后台线程投递的帧回调仍在主 Guest UI 线程执行。

### 14.7 APK 兼容性

- 测试样本包括未修改的 Java、Kotlin、AndroidX、Compose 和自定义 View APK。
- 覆盖 Activity、Fragment、Dialog、Popup、列表、输入、动画和 Surface。
- 覆盖 JNI、Guest Native、资源、网络、权限、存储和多窗口行为。
- 每个失败项必须归类到缺失 API、错误语义、Native ABI、资源或 Host Adapter。
- 兼容性矩阵只记录通过率，不用“不支持类别”关闭测试样本。

## 15. 完成定义

最终版 UI 架构完成必须同时满足：

1. `GuestSceneView` 只负责组件组合和公共入口。
2. Scene 只通过 role/trait 驱动宿主行为。
3. GuestUiDispatcher 是同一 AppProcess UI 状态的唯一串行修改入口。
4. GuestWindow/ViewRoot 管理 Activity、Dialog 和 Popup 的窗口生命周期。
5. SceneStore 是宿主唯一 revision 和索引所有者。
6. SceneGeometry 是唯一坐标、裁剪和 zOrder 计算面。
7. Painter 与 Adapter 通过 renderPath 分离，一个节点只有一条主渲染路径。
8. 所有输入经 InputRouter，普通 Guest View 默认接收 raw MotionEvent。
9. Scroll、Drawer、Dialog/Popup 和 Surface 均有显式 Scene 语义。
10. 宿主不从节点尺寸、层级或类名推断 App 业务状态。
11. 未变化节点不重复创建或更新宿主 View。
12. 协议、Scene、渲染、输入、无障碍和性能验收全部通过。
13. 兼容性矩阵中的 APK 均以未修改安装包运行，失败项持续收敛而非排除。
14. `Choreographer`/`FrameCallback` 帧调度与 `View.postOnAnimation()` 验收通过。

## 16. 固定决策

| 决策 | 结论 |
| --- | --- |
| UI 呈现 | Canvas、Host View、Plugin 三种显式路径 |
| 场景格式 | `SCN1` |
| 控件选择 | semantic role + visual traits |
| Guest UI 执行 | 单 AppProcess 单 GuestUiDispatcher，逻辑串行 |
| 帧回调 | Guest Choreographer 绑定主 Looper，在下一帧边界派发 |
| Window 权威 | GuestWindow + ViewRootRuntime |
| Node identity | processId + windowId + objectId + generation |
| 内部边界 | immutable ViewSnapshot |
| Resource identity | processId + resourceId + generation + contentHash |
| 滚动权威 | Guest View 或平台 Plugin 的 Scene viewport 语义 |
| Drawer 检测 | 协议字段 |
| Modal 输入 | SceneLayer focus scope |
| 输入入口 | 单一 InputRouter |
| 普通 View 输入 | Guest raw MotionEvent 默认路径 |
| Scene 更新 | 原子提交、revision 校验 |
| 宿主 View 生命周期 | Adapter binding + generation |
| 未支持 Drawable | Guest raster fallback 或显式错误 |
| 失败策略 | 显式错误并请求全量 Scene |
| APK 输入 | 未经修改的原始 APK |
| 应用特判 | 禁止 |
| 蓝牙/网络/传感器/GPS | Platform Capability，不使用 UI Role |

本规范是 DexVM UI 的唯一正式实现口径。实现与本规范冲突时，以本规范为准。
