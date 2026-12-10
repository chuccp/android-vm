# Guest 自持 View 语义与最小宿主桥接方案

> 状态：已实施并启用 Scene 单轨运行时
>
> 日期：2026-12-10
>
> 适用范围：Guest DEX/Android Framework View、UI Bridge、宿主渲染、输入、IME、无障碍及 Surface/WebView 插件。

## 1. 结论

已落地并启用：

- `render_contract/scene_graph.h`：SceneNode/SceneLayer/SceneResource；
- `bridge/scene_protocol.*`：Guest View traversal 构建 Scene、全量/增量编解码、patch baseline；
- `SceneDecoder.java` + `GuestSceneView.java`：宿主通用解码、绘制、patch 应用和原始触摸回传；
- `GuestEditorView`、`GuestSurfaceHostView`、`GuestAccessibilityBridge`：IME、平台子表面和虚拟无障碍代理；
- `McpVmGateway`、`PopupMenuBridge`：自动化与锚点直接消费 Scene 语义；
- `tools/scene_protocol_tests.sh`：全量帧、patch、资源和节点语义回归。

`GuestSurfaceHost` 不实例化旧物化器。首帧、增量帧、`nativeGetViewSnapshot`、
MCP、截图和 Popup 锚点均走 Scene。旧的 `UiBridgeMaterializer`、view factory、
host layout 和专用宿主控件已从代码库删除，不再保留兼容副本。

UI Bridge 不废除，但职责收窄：

- **Guest 负责 Android View 语义**：measure、layout、draw、动画、滚动、点击命中、焦点、可见性、状态和窗口内层叠。
- **宿主负责通用呈现**：用少量通用节点绘制 Guest 生成的场景，不按 Guest 类名创建 `TextView`、`Button`、`RecyclerView` 等宿主控件。
- **专用能力保留独立适配器**：编辑输入、IME、无障碍、Surface/GL、WebView 等不能由普通绘制完整表达的能力继续显式桥接。

目标不是“只剩一个 `View` 图片”。目标是：

```text
Guest View 语义树
  -> Guest 自主 measure/layout/draw
  -> 通用 SceneFrame / ScenePatch
  -> 少量宿主渲染节点
  -> HWUI / Canvas / Surface / 平台插件
```

当前 README 中“View 一旦物化为宿主控件，measure/layout 由宿主负责”的约束只适用于迁移期旧路径。新路径以本文为准。

## 2. 宿主最终保留的组件

最终只保留以下宿主组件：

| 宿主组件 | 职责 |
| --- | --- |
| `GuestSceneView` | 通用 View/ViewGroup 场景绘制、裁剪、变换、透明度和输入分发；内部按需创建通用 `SceneCanvasBand` |
| `GuestEditorView` | 仅承担真实 IME、selection、composition 和系统编辑菜单 |
| `GuestSurfaceHostView` | 承载 `SurfaceView`、`TextureView`、视频、GL、WebView 等平台子表面 |
| `GuestAccessibilityBridge` | 虚拟节点、语义、焦点、action 和事件顺序到宿主无障碍 |

`GuestEditorView`、`GuestSurfaceHostView` 只在 Guest 场景显式请求时创建并池化复用。同一节点同一时刻只绑定一个代理；普通 SceneNode 不创建宿主 View。

以下旧宿主类和适配层已删除：

```text
HostListView
HostGridView
HostRecyclerView
HostViewPager2
HostStackView
HostSpinner
HostRadioGroup
HostGridLayout
UiBridgeViewFactory
```

当前绘制职责拆分为 `SceneCanvasRenderer`、`SceneCanvasBand` 和
`GuestSceneView`；MCP 的 Scene 查询/序列化拆分为 `SceneUiQuery`。

## 3. Guest View 语义范围

### 3.1 布局

Guest 的 `View/ViewGroup` 必须自行完成：

- `onMeasure`、`measure`、`MeasureSpec`；
- `onLayout`、`layout`、padding/margin；
- `LinearLayout/FrameLayout/RelativeLayout/ConstraintLayout` 等容器规则；
- `requestLayout` 和增量重排；
- scroll、clip、translation、scale、rotation、alpha 和 z/elevation；
- 窗口、Popup、Dialog 和 Insets 下的最终矩形。

SceneFrame 中的节点矩形是 Guest 最终布局结果。宿主不得再次对普通 SceneNode 执行 measure/layout。

### 3.2 绘制

Guest 负责生成绘制语义：

- View 背景、边框、圆角、渐变、阴影和 tint；
- text layout、font、span、行距、letter spacing；
- image bitmap、matrix、scaleType、clip；
- `onDraw` 的 Canvas 命令；
- display list 顺序和局部/绝对坐标转换；
- 动画中间值、dirty region 和 damage。

现有 `render_contract/draw_model.h` 的 `DrawCommand` 继续使用。Scene 节点只引用节点局部绘制流，不重新定义一套 Canvas。

### 3.3 交互与状态

Guest 负责：

- 命中测试、触摸拦截、click/long-click、drag、fling；
- pressed、focused、selected、activated、enabled；
- 焦点搜索和 nextFocus；
- 滚动阻尼、OverScroller 和嵌套滚动；
- Adapter/Recycler 复用与可见项计算；
- Popup/Dialog 的窗口内层叠。

Host 发送原始坐标事件。Guest 根据当前 Scene 做 hit test 和 dispatch，不依赖“每个 Guest 节点都有一个宿主 View”。

### 3.4 无障碍

Guest 生成语义节点：

```text
role
text/contentDescription
bounds
enabled/checkable/checked/selected
focusable/focused
action list
collection/range info
parent/child order
```

`GuestAccessibilityBridge` 将语义节点映射为宿主 `AccessibilityNodeInfo`，action 回灌 Guest。无障碍不能依赖宿主真实控件类型推断。

Host 通过 `AccessibilityNodeProvider` 或单一 `ExploreByTouchHelper` 暴露虚拟节点。虚拟 ID 由 `(object_id, node_generation)` 生成。MCP `dump_ui` 与无障碍 provider 使用同一 Scene 语义字段；当前 Android 35 镜像的 `uiautomator dump` 仍只序列化宿主壳，已在边界章节记录。

## 4. Scene 数据模型

### 4.1 SceneNode

```cpp
enum class SceneNodeKind : uint8_t {
  kGroup,       // 仅组织子节点、变换、裁剪
  kDraw,        // 引用局部 DrawCommand 流
  kText,        // 可选结构化文本节点
  kImage,       // 引用图片资源
  kSurface,     // Surface/GL/Video 子表面
  kEditable,    // 需要 IME
  kPlugin,      // WebView 等平台插件
};

struct SceneNode {
  uint32_t object_id;
  uint32_t node_generation;
  uint32_t layer_id;
  uint32_t parent_id;
  uint32_t child_index;
  SceneNodeKind kind;
  int32_t bounds[4];
  float matrix[6];
  int32_t clip[4];
  float alpha;
  float elevation;
  uint32_t flags;
  uint32_t draw_stream_id;
  uint32_t content_id;
  uint32_t accessibility_id;
};
```

`object_id` 使用会话内稳定、可复用的 Guest bridge ID，不能直接暴露 `VObject*`。ID 回收后必须递增 `node_generation`，输入和 patch 携带 generation，拒绝旧事件命中新节点。`content_id` 指向图片、文本或资源表；`draw_stream_id` 指向已经去重/缓存的 DrawCommand 段。

节点不再携带可供宿主决策的 `className`。类名只能作为诊断字段，不能驱动宿主渲染或交互。

### 4.2 SceneFrame

```cpp
enum class SceneLayerKind : uint8_t {
  kApp,
  kPopup,
  kDialog,
  kSystemOverlay,
};

struct SceneLayer {
  uint32_t layer_id;
  uint32_t root_id;
  SceneLayerKind kind;
  int32_t z_order;
  float dim;
  uint32_t flags;  // modal、outside-touch、focusable 等
};

struct SceneFrame {
  uint32_t revision;
  int32_t viewport[4];
  std::vector<SceneLayer> layers;
  std::vector<SceneNode> nodes;
  DrawResourceTable draw_resources;
  ContentResourceTable content_resources;
};
```

Node 按先根顺序输出。层顺序为 App → Popup/Dialog → SystemOverlay；层内按 `z_order`。普通节点路径必须保持稳定：

```text
group
  draw
  text
  image
  group
    draw
```

### 4.3 ScenePatch

```text
add_node
remove_node
update_node
reorder_children
replace_draw_stream
set_layers
set_content
upsert_resource
release_resource
set_full_scene
```

每个 patch 携带 `base_revision` 和 `revision`。Host 只能从匹配 baseline 应用 patch；不匹配时请求 full scene。协议设置节点数、draw stream、单资源和总资源字节上限，超限返回结构化错误并请求 full scene。

`ViewSnapshot/ViewPatch` 不作为新渲染路径的兼容编码。旧结构只允许在开发期转换成离线 golden 测试数据，产品链路直接使用 SceneFrame/ScenePatch。

新链路使用独立 Scene API/schema；Host 必须声明 `CAP_SCENE_V1`，不提供旧 snapshot 回退。协议升级与 Host/Guest 切换在同一次发布中完成。

## 5. 宿主渲染

### 5.1 GuestSceneView

新增单个宿主类：

```java
final class GuestSceneView extends FrameLayout {
    // Scene tree, layers, plugin attachments, input dispatch
}
```

职责：

- 保存当前 Scene tree；
- 应用 App/Popup/Dialog/SystemOverlay 多层根和 modal/outside-touch 规则；
- 应用 patch；
- 绘制各 SceneNode 的 draw stream；
- 维护 layer/RenderNode、clip、transform 和 alpha；
- 分派 pointer/key event；
- 管理 Editor/Surface/Plugin 子节点位置；
- 向 MCP/截图输出 Scene 节点快照。

普通 Guest 节点不在宿主动态创建子 View。`GuestSceneView` 使用 Canvas/RenderNode 绘制。

现有 `SceneDrawCommandDrawable` 只负责 draw stream 解码/局部绘制，不作为
“每个 Guest 控件一个 Drawable/View”的物化入口。

### 5.2 DrawCommand 能力门槛

当前 `DrawCommand` 只有 rect/text/bitmap/line/circle/roundRect、矩形 clip 和基础矩阵，不能直接替代当前宿主控件。删除具体控件前至少补齐：

```text
saveLayer / restore（alpha、blend、color filter）
clipRect / clipPath / clipRoundRect
fillPath / strokePath
drawColor
drawTextRun（字形位置、span、ellipsize、双向文字）
drawBitmap（source/content id、采样、tile、filter）
drawNinePatch / drawDrawable
linear/radial/sweep gradient
image shadow / elevation / outline
```

资源类绘制使用稳定的 `DrawResourceId`，不在每帧重复传图片或 path。能力未覆盖的 draw op 必须阻止对应控件迁移并输出结构化缺口，不允许在运行时切回旧物化器。

### 5.3 文字与图片

TextView、Button、ImageView 等不再物化成对应宿主控件，而是：

- `kText` 或 `kDraw` 节点；
- 文字 shaping 结果、span runs 和字体由 Guest 生成；
- 图片以 content resource 提供给 Host，Host 负责解码/纹理缓存；
- Host 只负责像素绘制，不重新执行 Android `TextView` 布局。

### 5.4 Editor 与 IME

TextField 不创建常驻宿主 EditText 树。Guest 激活输入时发送：

```text
EditableSession {
  node_id,
  text,
  selection,
  composing,
  input_type,
  ime_options,
  action,
  bounds
}
```

`GuestEditorView` 在请求矩形上作为输入代理：

- 宿主 IME 产生 commit/composition/selection/action；
- 通过 `ImeEvent` 回灌 Guest；
- Guest 更新文本状态和 Scene；
- 输入结束后销毁或复用 Editor proxy。

### 5.5 Surface 与 Plugin

`SurfaceView`、`TextureView`、Video、GL、WebView 作为插件节点：

- SceneNode 提供最终 bounds、transform、clip 和 z；
- Host 创建对应真实的 Surface/WebView 子节点；
- Host 只负责 frame、input、focus 和生命周期；
- 插件节点数量受限制，不参与普通控件渲染。

插件和普通 Canvas 节点不能假设可以任意交错层叠。实现规则：

- `TextureView`、WebView 和普通 Editor 代理作为 `GuestSceneView` 的受限子 View；
- 需要跨越插件节点改变 z 时，按 z band 拆成少量通用 `SceneCanvasBand` View；
- `SurfaceView` 不能可靠参与任意 View z-order，必须改用 `TextureView`、SurfaceControl 或声明为顶层/底层插件；
- 每个 band 只承载大量 SceneNode，不按 Guest 控件实例创建 View；
- band 数按插件交错边界计算，并设置固定上限；超限时返回结构化“不支持层叠”错误；
- 插件移动、缩放、裁剪和圆角必须由 Guest 场景声明，Host 不根据控件类型猜测。
- Host 按实际 `(layer z, node zOrder, elevation, 场景顺序)` 生成 Canvas band /
  plugin 交错序列；`dump_ui.render` 返回 band、proxy 和 `interleaved` 状态。
  设备回归已覆盖 3 个 Canvas band 与 3 个 proxy 交错。
- Scene v7 为 `SurfaceView/TextureView` 输出稳定 `guest_surface_id` 和
  `surface_external_active`。宿主可提前注册 `TextureView` 的
  `SurfaceTexture`，但只有 Guest 实际建立外部 EGL window surface 后才进入
  可见代理序列，避免空白 GPU 层覆盖 CPU 内容。
- `EGL14.eglCreateWindowSurface` 命中已注册的宿主 `ANativeWindow` 时，直接
  创建 external window surface，`eglSwapBuffers` 将 Guest GL 输出写入宿主
  `SurfaceTexture`；window surface attributes 只传 `EGL_NONE`。
- 未注册宿主 Surface 时回退 pbuffer，`eglSwapBuffers` 通过 `glReadPixels`
  读取、翻转并写回 Guest `SurfaceTexture/Bitmap`，再进入 Scene image 通道。
- 外部 surface 的展示所有权在 `eglDestroySurface/eglTerminate` 后保留到
  Guest 平台视图释放，避免已完成的 GPU 帧被随后生成的空白 CPU 镜像覆盖。
- 显式 `AHardwareBuffer` 导入和 fence 尚未实现，不属于当前零拷贝路径。

### 5.6 runtime-libs View SDK 对齐

`runtime-libs` 的 View/Widget 行为以 Android SDK 公开语义为准，Scene 只消费
最终结果：

- `StateListDrawable` 按首个匹配 state set 维护 `mCurrentDrawable`，并将
  state 继续传给当前 child drawable；
- Guest `View.setPressed/Selected/Activated/Enabled` 和焦点变化会刷新背景
  state，场景编码只投影当前 drawable，不在宿主重新解释选择器；
- `ImageView` 的 background、selected、image alpha、color filter、
  adjustViewBounds 和最大尺寸走真实状态，不再由同名空方法吞掉；
- `TextureView/SurfaceView` 的生命周期、listener、SurfaceTexture 和外部
  EGL 状态由 Guest 维护，宿主只持有注册的 opaque surface id。

## 6. 输入与焦点

输入协议使用：

```cpp
struct InputEvent {
  uint32_t scene_revision;
  uint32_t layer_id;
  int32_t pointer_id;
  int32_t action;
  int32_t action_index;
  float x;
  float y;
  float pressure;
  uint32_t button_state;
  uint32_t meta_state;
  int64_t event_time_ns;
  int32_t source;
  int32_t device_id;
  int32_t tool_type;
};
```

流程：

1. Host 把原始坐标和 action 发送 Guest。
2. Guest 基于最新 Scene 做 hit test。
3. Guest 执行 touch target、parent intercept、gesture detector 和 listener。
4. Guest 更新 Scene。
5. Host 应用 patch。

如果命中 `kSurface/kPlugin`，Guest 返回：

```cpp
struct InputDispatchResult {
  uint32_t layer_id;
  uint32_t target_id;
  uint32_t node_generation;
  SceneNodeKind target_kind;
  bool plugin_consumes;
  float local_x;
  float local_y;
};
```

Host 再把原始事件转换为插件本地坐标交给 WebView/Surface。插件自己的触摸和焦点事件通过协议回送 Guest，不能让 Guest 和插件同时独立解释同一事件。

焦点同理：Host 只转发 key/focus 请求，Guest 决定 focus target、nextFocus 和分发。

MCP 的 `tap_ui/find_ui/dump_ui` 改读 Scene 语义树，继续使用稳定的 `object_id` 和 `guest_view_id`，不依赖宿主 View 层级。

## 7. 资源与性能

### 7.1 Draw stream 去重

- 同一节点未变化时继续复用 `draw_stream_id`。
- 只对 dirty 节点重录 draw stream。
- text shaping、图片解码和 path tessellation 使用带 generation 的缓存。
- text/font/image/nine-patch/path 以 `ResourceId + generation` 引用，支持 upsert、引用计数和 release。
- 节点删除时递减资源引用；无引用资源进入有界 LRU，不能被后续旧 revision 复活。
- 单帧节点数、draw command 数、文本大小、图片尺寸和资源总字节都有硬上限。

### 7.2 帧更新

```text
frame request
  -> Guest measure/layout/draw
  -> ScenePatch + damage rect
  -> Host apply patch
  -> invalidate damage / requestDraw()
```

静止时没有 Scene 扫描、没有全量纹理上传、没有宿主 View 重建。

当 scene revision、layer baseline 或 resource generation 不连续时，Host 丢弃当前 patch 并请求 full scene；不能部分应用后再猜测缺失字段。

### 7.3 坐标与像素

- Scene bounds/matrix 使用 Guest 逻辑像素。
- Host 只做宿主密度换算和最终视口缩放。
- 不必为每个 Guest 控件复制一份宿主测量状态。

## 8. 已实施改造

### 8.1 Guest 帧与输入

- `ExportViewTree` 现在构建 `SceneFrame`，首帧发全量，后续发 `ScenePatch`。
- `SessionState` 保存原始触摸、IME 文本/选择/action 事件；会话线程构造 Guest
  `MotionEvent` 并调用 `dispatchTouchEvent`。
- `framework_view_touch.cc` 从 Guest 布局做 hit test，支持 DOWN/MOVE/UP/CANCEL、
  多指针、父链冒泡、触摸越界取消点击、可滚动祖先、速度采样、惯性 fling、
  长按和 pointer capture。
- 滚动按剩余距离继续传给外层可滚动祖先；raw key event 按 Guest focus 派发。
- ENTER/DPAD_CENTER/SPACE 在 clickable View 上执行默认 `performClick`；View
  链未消费的 key event 继续交给当前 Guest Activity 的 `onKeyDown/onKeyUp`，
  保留菜单键等 Activity 快捷路径。
- `overScrollBy` 在滚动到边界和 fling 越界时调用 Guest
  `onOverScrolled`，并把横向/纵向越界量写入 Scene；宿主只在节点边缘绘制
  通用渐变，不据此创建控件。手指结束后清除越界状态。
- Joystick/gamepad 的 64 个 axis 经 JNI 进入 Guest
  `dispatchGenericMotionEvent`，MCP 提供 `input_gamepad`。
- Hit test、`MotionEvent` 构造、intercept、父链 dispatch、滚动和 fling 已拆分到
  `core/framework_view_touch.cc`，不再继续扩张 `framework_view.cc`。
- `framework_builtins.cc` 补齐 View 触摸后的 pressed/click 语义，EditText 触摸
  自动 `requestFocus`；文本选择写入 Guest 侧表。

### 8.2 Host 呈现

- `GuestSurfaceHost` 只持有 `GuestSceneView`，不再创建或查询 materializer。
- `GuestSceneView` 应用 full/patch，缓存 draw/image/drawable 资源，按层绘制
  dim 和节点，使用“绝对原点 + 局部旋转/缩放”绘制，避免重复应用父变换。
- Draw stream 已支持 `saveLayerAlpha` 和 `clipPath`；Linear/RadialGradient
  通过 Guest → Skia worker 光栅化后进入资源缓存；PorterDuff blend 和
  `PorterDuffColorFilter` 同步进入该光栅化路径。
- 平铺节点会继承祖先 `visibility/alpha`；隐藏页不会覆盖当前页。
- 普通节点不创建宿主 View。只有 Editor、Surface/Plugin 使用受限子 View。
- `GuestSceneView` 将普通节点拆成可复用的 `SceneCanvasBand`，按
  `(layer z, node zOrder, elevation, 场景顺序)` 与插件代理交错排列。
- Draw text 已携带 Paint `textAlign` 和 `letterSpacing`；Host 重放时直接设置到
  Paint，不再统一按左对齐绘制。
- 普通 Scene 文本使用 `StaticLayout`，支持 bidi/shaping、自动换行、maxLines、
  ellipsize、lineSpacing、font padding、gravity 和基础 span。
- 图片、背景 drawable 和 draw stream 缓存按 `(resource_id, generation)` 命中；
  full frame 复用 ID 时按内容变化淘汰，未引用资源随 Scene patch 释放。
- 图片缓存限制 96 项/32 MiB，drawable 和 draw stream 各限制 128/96 项，
  使用访问序 LRU，避免长会话无限增长。
- 普通文本的 `StaticLayout` 按节点、宽度和文本/span/排版属性签名缓存，
  上限 256 项；资源内容变化时同步失效，静止帧不再重复 shaping/layout。
- ScenePatch 计算改动节点的祖先绝对 bounds 并携带 damage 矩形；条目、
  删除和资源变化过大时回退整视口。宿主只 invalidate 对应 SceneCanvasBand
  区域，band 节点集合未变化时不再整层重绘。
- 分离的改动区域保留为多个 damage 矩形；相距 8 像素以内的矩形合并后一起
  下发，宿主逐矩形 invalidate，不再用一个跨屏联合矩形覆盖大量未变节点。

### 8.3 能力代理

- `GuestEditorView`：真实 IME commit/composition/selection/action；文本回灌 Guest。
- `GuestSurfaceHostView`：Video、WebView、Surface 子表面；按 Scene bounds 定位。
- `SurfaceView/TextureView` 的 CPU bitmap 缓冲通过
  `kPropSurfacePixels` 进入 Scene；Video/WebView 仍使用平台子表面。
- 插件代理应用 Scene elevation、zOrder 和矩形 clipBounds；通用 Surface
  fallback 使用 TextureView，避免 SurfaceView 无条件压在其他节点上方。
- 插件命中继续由 Guest Scene 决定；命中 Plugin/Surface 后原始触摸交给对应
  host 子表面，普通节点仍回灌 Guest。
- `GuestAccessibilityBridge`：`AccessibilityNodeProvider` 虚拟节点、text/desc、
  bounds、click/long-click/focus action。
- Scene 节点携带 accessibility role、range、collection/collection-item 语义；
  宿主映射为 `Button/CheckBox/SeekBar/RatingBar/ListView/GridView/EditText`
  等无障碍类名，并设置 `RangeInfo`、`CollectionInfo` 和
  `CollectionItemInfo`。
- 虚拟节点 ID 由 `(object_id, generation)` 稳定复用；Scene patch 不重置仍存活
  节点的 ID。无障碍焦点保留，变化时发送 focus/clear 事件。
- range 节点支持 `ACTION_SET_PROGRESS`，编辑节点支持 `ACTION_SET_TEXT`，
  动作继续回灌 Guest，不修改宿主镜像状态。
- `GuestSceneView` 增加单个透明通用 `SceneAccessibilityAnchor`；provider 的
  source/host 与查询它的真实 View 一致，避免平台丢弃虚拟 source。MCP 的
  `query_count` 可观测 provider 调用。
- `PopupMenuBridge`：用 Scene node bounds 创建透明通用锚点，不再依赖物化 View。

### 8.3.1 runtime-libs SDK 对齐落地

- `TextView` 已从 C++ 内建类迁入 `runtime-libs`，文本、TextWatcher、
  InputFilter、输入类型、尺寸、选择区、换行测量、绘制、compound drawable
  和 padding 由 Guest Java 持有；`Canvas.drawText` 只经窄 intrinsic 输出绘制命令；
  `Button/EditText/Switch/ProgressBar` 构造器不再回调 `VmWidgets` native 初始化；
- `TextView.onMeasure/onDraw` 的 C++ 重复实现已删除；Button/EditText 的
  48dp 最小高度改由 Guest 构造器设置，CompoundButton 恢复
  `Button -> CompoundButton` 的 AOSP 继承关系；
- `View.measure/layout` 补齐 AOSP `LAYOUT_REQUIRED` 生命周期：即使父容器自身
  bounds 未变化，measure 后的 `onLayout` 仍会执行；GONE 页面切到 VISIBLE 时
  不再停留在 `0x0`；
- `StateListDrawable` 使用 Guest 当前 state 选择 child drawable 后编码，
  宿主不重建 Guest selector；pressed/selected/activated/enabled/focused
  变化会刷新 Scene 背景；
- `ImageView` 保留 View 级背景和 selected 语义，并实现 image alpha、
  color filter、adjustViewBounds 与 maxWidth/maxHeight；
- `View.setPressed/isPressed` 使用真实会话状态，状态变化同时驱动
  drawable state 和下一帧 traversal；
- `isClickable/isLongClickable` 读取 Guest listener 登记；
  `isShown` 会检查整条祖先可见性，而不是只读当前 View；
- `Scene` v7 区分“已注册宿主 Surface”和“Guest 已启用外部 EGL surface”，
  外部输出结束时保留最后一次 GPU 帧的展示所有权。

### 8.3.2 AOSP 源码优先级

- View/Widget 语义以本机 `Android SDK sources/android-37.0` 为第一参考；
  能在 public SDK 面编译的方法直接沿用 AOSP 控制流和字段语义。
- 只把 hidden Editor、Autofill、IWMS、native Canvas 等 VM 不存在的依赖替换为
  Guest 状态或 Host bridge 接缝，不重新设计公开 API 行为。
- 当前已按该方式补齐 TextView 的文本、watcher、filter、尺寸、字体、行距、
  字距和基础 measure/draw 语义，以及 CompoundButton、CheckedTextView、
  AdapterView、AbsListView 的基础选择与监听语义。

#### TextView 规模与迁移口径

`android.jar` 提供给应用的是 API 编译桩；AOSP framework 中的 TextView 实现
本身很大，且随 Android 版本持续增长：

| 来源 | 规模 |
| --- | ---: |
| Android 19 `sources/android/widget/TextView.java` | 约 9,219 行 |
| Android 37 `sources/android-37.0/android/widget/TextView.java` | 约 16,870 行 |
| 当前 Guest `runtime-libs/android/widget/TextView.java` | 2,008 行 |

规模差异主要来自 AOSP 内部的 Editor、IME、Autofill、SpellChecker、Emoji、
AutoSize、Marquee、Drag、Accessibility、Layout/Canvas 联动，以及大量 hidden
状态和兼容分支，而不是公开方法数量本身。

主要 View/Widget 的规模对照如下。`View/ViewGroup/ViewParent` 已归入
runtime-libs，C++ 只保留窄操作桥接：

| 类 | Android 37 AOSP | 当前 VM | 当前主体 |
| --- | ---: | ---: | --- |
| `View` | 35,256 | 2,716 | runtime-libs |
| `ViewGroup` | 9,723 | 1,277 | runtime-libs |
| `ViewParent` | 约 150 | 60 | runtime-libs |
| `VmViewHost` | VM seam | 97 | runtime-libs + intrinsic |

当前 `View` 已覆盖 Android 37 的 665 个 public/protected 方法名中的 646 个。
剩余 19 个集中在 ViewTranslation、ContentCapture、DisplayHash、拖拽
和 WindowInsetsAnimation 等 hidden/平台子系统，应通过窄桥接补齐，不复制
Framework 内部实现。

`TextView` 已覆盖 Android 35 `android.jar` 的 312 个 public/protected
方法名和签名。AutoSize、Locale、行距/字距、颜色状态、尺寸、选择区、
compound drawable、IME/Editor 状态、ExtractedText、Highlights、
PrecomputedText.Params 和 KeyListener/MovementMethod 均已有 Guest 状态；
Editor、Autofill、TextClassifier、Translation 等平台能力仍按证据走窄桥接，
不能只以“方法可链接”视为行为完成。

| 类 | Android 37 AOSP | 当前 VM | 当前主体 |
| --- | ---: | ---: | --- |
| `ViewTreeObserver` | 1,356 | 247 | runtime-libs |
| `LayoutInflater` | 1,247 | 91 | runtime-libs |
| `TextView` | 16,870 | 2,008 | runtime-libs |
| `Button` | 236 | 26 | runtime-libs |
| `EditText` | 317 | 33 | runtime-libs |
| `CompoundButton` | 731 | 123 | runtime-libs |
| `Switch` | 1,622 | 20 | runtime-libs |
| `ProgressBar` | 2,456 | 121 | runtime-libs |
| `AbsSeekBar` | 1,177 | 156 | runtime-libs |
| `ImageView` | 1,755 | 234 | runtime-libs |
| `AdapterView` | 1,333 | 217 | runtime-libs |
| `AbsListView` | 8,369 | 210 | runtime-libs |
| `ListView` | 4,253 | 213 | runtime-libs |
| `GridView` | 2,464 | 171 | runtime-libs |
| `LinearLayout` | 2,161 | 408 | runtime-libs |
| `RelativeLayout` | 2,081 | 262 + 90 | runtime-libs |
| `ScrollView` | 2,369 | 205 | runtime-libs |
| `HorizontalScrollView` | 2,003 | 191 | runtime-libs |
| `Toolbar` | 2,522 | 149 | runtime-libs |

`Button/EditText/CheckBox/RadioButton` 等薄包装类本身很小，不能仅按行数判断
完整度；其大量行为来自父类。真正的高优先级缺口是：

1. `View/ViewGroup`：基础状态和事件分发已完成迁移；继续补齐 AOSP public/protected 方法、
   measure/layout/draw 边界和焦点/触摸回调细节。
2. `AbsListView/ListView/GridView`：复用、滚动、选择、触摸和 adapter 生命周期。
3. `ScrollView/HorizontalScrollView`：测量、滚动范围、fling/overscroll 和嵌套滚动。
4. `TextView/Switch/ProgressBar/ImageView/Toolbar`：TextView 基础 layout/draw
   已迁 Guest，继续补 AutoSize、Marquee、Span/Selection、Editor/IME 和剩余
   public/protected API；其余类继续补状态机、drawable、监听器和回调顺序。
5. `LayoutInflater/ViewTreeObserver`：补齐公开 API 和生命周期，布局构建仍可由
   VM resource seam 提供。

VM 的迁移要求是：

- 公开 API 必须完整，不能只保留方法名后返回空值或固定值。
- 能在 public SDK 面编译的方法，优先保留 AOSP 的参数校验、状态转换、回调
  顺序和控制流。
- 字段语义、默认值和监听器行为按 AOSP 对齐；无界面的计算和文本状态放在
  Guest Java 中。
- Editor、IWMS、Autofill、原生 Canvas、ViewRootImpl 等 VM 不具备的 hidden
  子系统，替换为 Guest 状态、Scene 属性或 Host bridge，但不得改变公开 API
  的可观察语义。
- 后续补齐按 API 面逐项推进，不以“类已存在”或“方法可链接”视为完成；
  以 AOSP 行为对照和设备回归共同验收。

#### Public/protected API 与 hidden bridge 边界

View/Widget 的正式分工为：

| 层 | 负责内容 |
| --- | --- |
| `runtime-libs` public API | 公开方法、常量、继承关系、参数校验、默认值、字段状态和监听器 |
| `runtime-libs` protected API | AppCompat/AndroidX 和自定义控件继承所需的 protected 方法、回调钩子 |
| package-private Java | 同包内部协作、状态机、事件分发、drawable 和 adapter 生命周期 |
| VM/Host bridge | measure/layout/draw、traversal、IME、Autofill、ViewRootImpl、IWMS、Accessibility、Canvas、窗口和资源 seam |
| 兼容接缝 | 目标 App/AndroidX 实际依赖的 hidden API，按证据逐项支持 |

执行规则：

- public 和 protected API 必须完整实现，不能用空方法、固定返回值或无条件 no-op
  充当“类已存在”。
- 能在 Guest Java 中完成的逻辑不得下沉到 C++；bridge 只承接 Guest Java
  无法直接访问的 Framework 内部能力。
- bridge 必须保持 AOSP 的公开可观察行为，包括参数校验、状态变化、回调顺序、
  listener 重入规则和异常边界。
- hidden API 不主动扩大为通用 ABI；只有实际目标代码依赖时，才通过显式兼容
  接缝支持，并配套行为测试。
- `View/ViewGroup/ViewParent` 的 public/protected 方法、状态和事件分发已迁入 lib；
  `VmViewHost` 只承接 `requestLayout`、`invalidate`、post、焦点、点击登记、
  insets、动画状态和宿主输入；traversal、hit test 与 Scene 输出直接消费 Guest 状态。

### 8.4 MCP

- `dump_ui/find_ui/tap_ui/input_text` 直接读取 `SceneDecoder.Node`。
- 查询过滤祖先可见性；`tap_ui` 命中可编辑节点时先请求 Guest focus。
- 返回字段包含 `object_id`、layer、generation、bounds、alpha、matrix、kind 和状态。
- `dump_ui` 同时返回 `accessibility_role/range/collection`，以及无障碍 provider
  host root 和 child count；`find_ui` 支持按 `role` 查询。

## 9. 代码位置

```text
Guest
  render_contract/scene_graph.h
  bridge/scene_protocol.h/.cc
  bridge/ui_bridge_protocol.h/.cc
  bridge/ui_bridge_input.h
  core/framework_view.cc
  core/framework_view_state.cc
  core/framework_gles.cc
  core/framework_view_touch.cc
  core/framework_view_ime.cc
  core/framework_builtins.cc
  runtime_session/session_state.h/.cc
  contract/host_jni/runtime_contract.cpp
  diagnostics/device_exam/device_exam.cc

Host
  SceneDecoder.java
  SceneDrawableDecoder.java
  GuestSceneView.java
  GuestEditorView.java
  GuestSurfaceHostView.java
  GuestAccessibilityBridge.java
  GuestSurfaceHost.java
  McpVmGateway.java
  NativeBridge.java

Tests
  app/src/main/cpp/tests/core/scene_protocol_smoke.cc
  tools/scene_protocol_tests.sh
  tools/scene_accessibility_tests.ps1
  tools/scene_overscroll_test.ps1
  tools/scene_runtime_tests.ps1
  tools/runtime_graphics_probe.ps1
```

## 10. 验证

已执行：

```text
SCENE PROTOCOL SMOKE PASS
SCENE RUNTIME TESTS PASS
SCENE ACCESSIBILITY TESTS PASS
SCENE OVERSCROLL TEST PASS
RUNTIME GRAPHICS EXTERNAL WINDOW SURFACE PASS
ui.view_stateful_drawable: PASS
ui.image_view_state: PASS
BUILD SUCCESSFUL (:app:assembleDebug)
device launch com.coke.target: first frame ready
MCP dump_ui: 146+ Scene nodes
MCP screenshot: 720x1280 PNG
raw input_tap: 左侧页面选中项发生 Scene patch 更新
input_swipe: 产生连续 Guest 滚动帧和惯性帧
input_key: KEYCODE_ENTER 到达 Guest dispatchKeyEvent
input_gamepad: 左右摇杆和 hat axis 到达 Guest
input_text(object_id=1355): Guest 文本更新为 SceneIME
accessibility: ProgressBar range、3 个 collection、12 个 collection item
render plan: 3 个 Canvas band / 3 个 proxy / interleaved=true
```

Scene 协议测试同时覆盖 full frame、patch upsert、revision 和资源往返。

## 11. 明确边界

这些是 Android 语义覆盖深度，不是运行时双轨：

- 自定义字体 variation、复杂自定义 TextPaint/shader 组合；
- 已支持外部 EGL window surface 直接写宿主 `SurfaceTexture`；未注册宿主
  Surface 时仍回退 pbuffer GPU readback。显式 `AHardwareBuffer` 导入、fence
  和跨 GPU API 的 buffer ownership 尚未实现。
- Accessibility 与 IME 的跨节点事件顺序、窗口级 announcement；
- 真机 `uiautomator dump` 已确认会调用 provider（`query_count` 增长），但当前
  Android 35 镜像的 XML dump 仍只输出宿主壳；需要继续对该镜像/service 的
  节点过滤和 screen-bounds 投影做外部无障碍验证。
- 超大页面的 damage 矩形数量上限、纹理局部上传和 Scene 对象增量构建性能。
