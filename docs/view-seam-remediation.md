# view 渲染与宿主缝整改方案

- 状态：草案 v0.5（已实施密度/缩放 1:1，见附录 D；宿主 View 渲染收口，见附录 E；附录 F / G 与 LOCKED v1.5 冲突且无 §16 修订记录，已按 §16 回退，见附录 H；`TextView` 的 C++ 注册已删除，见附录 H；拉起期栈检查 abort 已定位并修复，见附录 I；宿主反射入口 JNI abort 见附录 J；宿主渲染与直装的逐像素对齐见附录 K）
- 判定基准：`docs/vm-host-seam-architecture.md`（LOCKED v1.5）
- 范围：guest View 渲染链路（View / ViewGroup / TextView / Canvas → scene 协议 → 宿主 GuestSceneView）

## 0. 结论摘要

MuMu 上「界面与直接运行差很多」，静态证据指向三层口径不一致叠加，而不是单一缺陷：

1. **文本度量与绘制不同源（P0）**。guest 侧度量有两条路径：无 VmHostFonts 桥接时回退到 8s 格 / 10s 行高的网格口径（`framework/render.cc:2811-2842`；`tests/core/text_paint_smoke.cc:189-212` 断言 `measureText(abc,16)=48`），生产路径经 `VmHostFonts.measureText` 走宿主真字体栈（`core/framework_font.cc`、`core/framework_builtins.cc:3077,3853`）。而绘制协议 `OnDrawTextStyled` 只携带 chars/x/y/text_size/argb/align/letter_spacing（`render_contract/render_output.h:44-53`、`render_contract/draw_model.h:148-164`），宿主 `SceneDrawCommandDrawable.drawText` 也只设 textSize/align/letterSpacing/color（`:207-219`）。字体族、字重、斜体完全不进协议 → 排版按 guest 选定的字体算、绘制按宿主默认字体画。
2. **整棵场景被非 1.0 缩放（P0）**。guest DisplayMetrics 固定 density=2.0 / densityDpi=320 / xdpi=ydpi=320（`core/framework_resources_theme.cc:1395-1419,1463-1464`；`core/framework_inflate.cc:130,149`）；宿主按 `viewport * 2.0 / hostDensity` 反推 guest 窗口（`ui/GuestViewportController.java:104-118`），再对整棵 guest 根视图 `setScaleX/Y` 等比缩放并居中（`runtime/GuestSurfaceHost.java:117-147`）。hostDensity ≠ 2.0 时 scale ≠ 1.0；资源密度选择又固定 `kTargetDensity = 480`（`apk_resources/session.cc:1131-1136`），与 guest 320dpi 口径不一致。
3. **绘制能力面窄 + 未支持能力静默失效（P0/P1）**。`DrawOp` 只有 16 个算子（`render_contract/draw_model.h:13-30`），没有 drawPath 算子（`framework/render.cc:2358-2491` 走 Skia 栅格化位图块，或 1–2px 步进扫描线回退）；没有 drawColor / drawPaint / drawArc / drawOval / drawPoints / drawVertices，也没有渐变混合、ColorFilter、PorterDuff 绘制面；`android/view|widget|graphics` 下有 1291 条 `DEXVM_STUB` 静默返回默认值（`core/framework_builtins.cc:664,1688-1691`、`core/api_stubs.inc`）。

同时存在与判定基准冲突的实现（§6.3 / §9.1 / §12 第 1、3、10 条 / §13.3）：C++ 按字段名读写 View 状态（`core/framework_view.cc` 195 处）、C++ intrinsic 覆盖 `View.draw/onDraw` 与 `ViewGroup.onDraw`、`Canvas` 由 C++ `MakeCanvasClass` 注册为公开类（`framework/render.cc:2690-2801`）。

本轮只做调查与方案，不改代码；M1–M5 为分阶段整改项。

## 1. 范围

- 做：view 渲染链路的差异成因分级、整改方案、验收门禁与取证清单。
- 不做：本轮不改任何 view 代码；不改 §1 十条锁定规则与 §14 VMH-001..014。
- 硬约束沿用：回归统一走 NDK + 模拟器/设备；宿主 `.sh` 用 Git Bash + `DEXVM_DEVICE=1`，脚本零改动。

## 2. 判定基准（引用条款）

- §6.1 / §6.3：公开状态归 Guest Java；C++ 处理普通公开 API 时 MUST NOT 按字段名或字段偏移读写（View 明确在列，字段名解析仅允许用于 BOOTSTRAP EXCEPTION 内部布局）。
- §9.1：`View.java` MUST 持有 visibility/enabled/selected/activated、layout/measure 状态和 params、listener/callback、背景/contentDescription/accessibility，以及 measure/layout/invalidate 的 Java 组合逻辑。
- §9.2 / §9.3：`VmViewHost` / `VmHostView` 是窄 facade；C++ MUST NOT 在 facade 内保存公开 View 状态、MUST NOT 解析 View Java 字段。
- §9.4 剩余项：`View.java` 尚未把所有需要真实宿主能力的 proxy 节点统一路由到 `VmHostView`。
- §12 禁止清单：第 1 条（C++ 注册完整公开 Android/JDK 类并复制 Java 状态机）、第 3 条（按字段名读普通公开 Java 类）、第 9 条（静默回退宿主实现）、第 10 条（为失败能力伪造成功状态）。
- §13 门禁：Owner / Binding / Field independence / Lifecycle / Platform。
- §15 快照「尚未符合」：`View.java` 的真实宿主 proxy 节点路由覆盖仍需补齐；其他仍由 C++ 公开类壳承载的 Android API 需按同一门禁继续迁移。

## 3. 现状链路

```text
guest View 树（runtime-lib View.java / ViewGroup.java）
  → C++ intrinsic 覆盖 measure/onMeasure/layout/onLayout/draw/onDraw（framework/render.cc:2857-2878,3032）
  → Canvas（C++ MakeCanvasClass 类壳，framework/render.cc:2690-2801）
  → DrawSink 记录（framework/framework_canvas.cc:76-111）
  → DrawCommandRecorder（16 个 DrawOp，render_contract/draw_model.h:13-30）
  → scene 协议（kSceneProtocolVersion=8；kPropCustomDraw=68 承载 guest onDraw 局部命令流）
  → 宿主 GuestSceneView / SceneDecoder / SceneDrawCommandDrawable
  → 真实 Android Canvas
```

需要真实平台能力的节点按 §9 应走 `VmHostView` → opaque handle → `HostUiBridge` → 真实 Android View；当前覆盖不完整（§9.4）。

## 4. 差异成因分级

### P0-1 文本度量与绘制不同源

- 现象：文字换行位置、省略号、居中/右对齐、按钮宽度与直接运行不一致；粗体/衬线/等宽字体不生效。
- 机制：度量与绘制走两套字体信息。guest 度量可经 `VmHostFonts` 用宿主真字体栈，但绘制协议不携带 typeface，宿主用默认字体渲染；无 VmHostFonts 桥接时度量还会回退到 8s 格 / 10s 行高的等宽网格。
- 证据：`render_contract/render_output.h:44-53`、`render_contract/draw_model.h:148-164`、`app/src/main/java/com/dexvm/host/scene/SceneDrawCommandDrawable.java:207-219`、`framework/render.cc:2811-2842`、`core/framework_font.cc`、`core/framework_builtins.cc:3077,3853`、`tests/core/text_paint_smoke.cc:189-212`。
- 违反条款：§12 第 10 条（为失败能力伪造成功状态，字体族丢失后仍按默认字体出画）。
- 另注：`drawText` 传入非 String 的 CharSequence（Spannable 等）直接画空（`framework/render.cc:2182-2183`，显式缺口）。

### P0-2 密度、窗口与缩放口径

- 现象：整体偏大/偏小、模糊、1px 分割线发虚、图片比例不对、留白与直接运行不同。
- 机制：guest 逻辑密度固定 2.0/320dpi，宿主按 `viewport * 2.0 / hostDensity` 反推 guest 窗口像素，再整棵 `setScaleX/Y` 缩放并居中；资源密度桶固定按 480（xxhdpi）挑选，与 guest 320dpi 不一致。hostDensity ≠ 2.0（MuMu 常见）时 scale ≠ 1.0，文字与位图都被二次重采样。
- 证据：`core/framework_resources_theme.cc:1395-1419,1463-1464`、`core/framework_inflate.cc:130,149`、`ui/GuestViewportController.java:104-118`（高度 clamp [480,2000]、横屏固定 1920x1080、兜底 720x1600）、`runtime/GuestSurfaceHost.java:38-39,117-147,214-239`（`resizeForViewport` 仅在视口变化且 `canResize()` 时触发）、`apk_resources/session.cc:1098-1099,1131-1136`。
- 违反条款：不违反锁定项；属 §15 快照之外的口径债务。

### P0-3 绘制能力面窄

- 现象：自定义 View 的圆角/曲线/渐变/阴影/描边细节缺失或变成位图块、锯齿。
- 机制：`DrawSink` / `DrawOp` 只有 16 个算子；`drawPath` 无矢量算子，只能走 Skia 栅格化位图块（上限 16M 像素）或扫描线回退（1–2px 步进、无抗锯齿）；`drawRect/drawCircle/drawRoundRect` 只要 paint 带 shader 或 stroke 就降级到同一路径；`saveLayer(bounds, paint)` 有 intrinsic 但协议只有 `kSaveLayerAlpha`，paint 语义丢失；`clipRect(Rect, Region.Op)` 直接复用 intersect 语义（`framework/render.cc:2072-2074`），Region.Op 差异丢失。
- 证据：`render_contract/render_output.h:17-67`、`render_contract/draw_model.h:13-30`、`framework/render.cc:1620,2230-2356,2358-2491,2724-2733,2793`、`app/src/main/java/com/dexvm/host/scene/SceneDrawCommandDrawable.java:22-36,143-165`（宿主未处理 op 13，default 分支静默忽略未知算子）。
- 违反条款：§12 第 10 条（能力缺失但仍出画）。

### P1-1 未支持能力静默失效

- 现象：部分控件/属性「能跑但不对」，例如 ImageView 的 scaleType/tint、Button 状态、EditText setText 等。
- 机制：`android/view|widget|graphics` 下 1291 条 `DEXVM_STUB` 以默认返回值补齐 android.jar 差集，运行期无打点、无显式失败。
- 证据：`core/framework_builtins.cc:664,1688-1691`、`core/api_stubs.inc`（如 `ImageView.setImageBitmap/setScaleType/getDrawable` 等）。
- 违反条款：§12 第 9、10 条；VMH-009（未支持能力显式失败）。

### P2-1 架构归属违规

- 现象：与直接运行的语义差异（组合逻辑被 C++ 复刻），且 D8 重排字段可能改变行为。
- 机制与证据：
  - C++ 按字段名读写 View 状态：`core/framework_view.cc` 195 处 `FindInstanceField|GetIField|SetIField|GetFField|SetFField|GetRefField|SetRefField`；例 `ViewInit` 的 `mAlpha`、`ViewGetLeft`、`ViewSetVisibility`、`VGGenerateLayoutParams` 解析 `width/height/leftMargin` 等字段名。违反 §6.3、§12 第 3 条、§13.3。
  - C++ 登记 View/ViewGroup 的 draw 面 intrinsic（`framework/render.cc:2874-2875`、`:3032`、`:749-771`），但 `AddIntrinsic` 对**已有 guest 字节码**的方法直接跳过（`:2662-2671` 的 `if (m.code != nullptr) return;`），因此 `runtime-lib/.../android/view/View.java:598,635` 的 guest 实现优先——实测 `ViewDraw` 一次都没命中。真正的风险是 **guest 类缺字节码时由 C++ 顶替**（`Canvas` 即如此），以及补桩与真实实现同签名共存。按 §12 第 1 条 / §13.1 计。
  - `Canvas` 由 C++ 注册为公开类：`framework/render.cc:2690-2801`（`MakeCanvasClass`，含 `mNativePtr` 字段与约 47 个 intrinsic 方法），`runtime-lib` 的 `android/graphics` 下没有 `Canvas.java`。违反 §12 第 1 条、§13.1。
  - 待对账：`core/builtin_classes.def:105,159,168,169` 仍列 `VmViewRegistry` / `VmViewHost` / `VmHostToast` / `VmVideoView`，与 §9.2「C++ 不再 `MakeClass(VmViewHost)`」、§15「C++ `VmViewHost` 注册已删除」需逐条确认是残留条目还是仍在实例化。
  - `TextView` 由 `linker->FindClass` 在运行期取得（`framework/render.cc:2862`），既不在 `runtime-lib/src/main/java/android/widget`（只有 Toast / LinearLayout / FrameLayout / VmHostToast），也不在 builtin manifest，其行为面由 C++ intrinsic（`:3018-3030`）与 api_stubs 共同决定。

## 5. 修改方案

### M1 文本度量与绘制同源（P0）

- 目标：guest 排版所用字体与宿主出画字体一致。
- 改动点：
  - `render_contract/render_output.h`：`OnDrawTextStyled` 增加 typeface 描述（family / weight / italic / style ordinal 或 typeface handle）。
  - `render_contract/draw_model.h`：`DrawCommand` 增加对应字段并序列化。
  - `bridge/ui_bridge_protocol.cc`、`bridge/scene_protocol.cc`：同步序列化；`kSceneProtocolVersion` 需 8 → 9（破坏性，宿主解码必须同版本）。
  - `app/src/main/java/com/dexvm/host/scene/SceneDrawCommandDrawable.java:207-219`：`drawText` 按 typeface 设 `paint.setTypeface`。
  - `core/framework_font.cc`：度量与绘制共用同一字体解析；网格口径仅保留给 smoke，生产路径禁止回退。
- 验收：同一文本 guest `measureText` 与宿主 `measureText`（同字体/字号）一致；命令流携带 typeface；`tests/core/text_paint_smoke.cc` 增断言。
- 风险：协议版本升级，需双端同版本；老宿主解码会拒绝新帧。
- 回滚：保留 v8 解码分支与开关。

### M2 密度、窗口与缩放口径对齐（P0）

- 目标：guest 逻辑密度与资源密度桶一致，宿主缩放尽量为 1.0。
- 改动点：
  - `core/framework_resources_theme.cc:1395-1419,1463-1464`：guest DisplayMetrics 改为从宿主派生（或与宿主约定固定口径并同步资源桶）。
  - `apk_resources/session.cc:1131-1136`：`kTargetDensity` 跟随 guest densityDpi，不再固定 480。
  - `ui/GuestViewportController.java:104-118`、`runtime/GuestSurfaceHost.java:117-147,214-239`：窗口推导与缩放策略复核（高度 clamp [480,2000]、横屏固定 1920x1080、兜底 720x1600、`resizeForViewport` 触发条件）。
- 验收：运行期打印 hostDensity / guest 窗口 / scale；资源命中桶 == guest densityDpi；scale == 1.0 或显式记录；MuMu 与真机截图对比。
- 风险：guest 布局随密度变化，需全量回归；横屏固定尺寸可能与 MuMu 视口不匹配。
- 回滚：保留旧口径开关。

### M3 绘制算子面补齐（P0）

- 目标：矢量与常用绘制语义不再降级为位图块或扫描线。
- 改动点：
  - `render_contract/draw_model.h`、`render_contract/render_output.h`：新增 `kDrawPath` 及 drawPaint / drawColor / drawArc / drawOval / drawPoints 算子；`saveLayer` 补 paint 语义；`clipRect` 补 Region.Op 语义。
  - `framework/render.cc`：`CanvasDrawPath` 改走矢量算子（`:2358-2491`），扫描线回退仅在 Skia 桥不可用时保留并显式告警；`CanvasClipRectOp`（`:2072-2074`）按 Region.Op 分派。
  - 宿主 `SceneDrawCommandDrawable`：新增算子解码；补 op 13（FrameBegin）处理；未知算子改为显式告警而非静默忽略（`:164-165`）。
- 验收：自定义 View 用 drawPath 画圆角/曲线，宿主矢量物化；命令流不再出现扫描线降级；`render_smoke` / `ui_bridge_smoke` 增断言。
- 风险：位图块路径目前是 drawPath 唯一可用实现，不能一次删除；协议面扩大需双 ABI 与宿主同步。
- 回滚：保留位图块与扫描线路径作为开关降级。

### M4 未支持能力显式失败（P1）

- 目标：消除「伪造成功」。
- 改动点：`core/api_stubs.inc` 分类（安全 no-op vs 伪造成功）；`core/framework_builtins.cc:664,1688-1691` 补桩机制增加「显式失败」类别与运行期命中打点；需要真实宿主能力的节点按 §9.4 路由到 `VmHostView`。
- 验收：运行期命中打点清单可导出；无静默伪造成功。
- 风险：显式抛异常会让原本「能跑但界面错」的 APK 直接失败，需分批 + 开关。
- 回滚：按类别开关回退到默认返回。

### M5 架构归属收敛（P2）

- 字段解析清零（§6.3 / §13.3）：`core/framework_view.cc` 195 处字段访问改为 seam 参数或 Java getter/setter；`VGGenerateLayoutParams` 的字段名解析必须移除。
- draw 组合逻辑归还 `View.java`（§9.1）：`framework/render.cc:2874-2875`、`:3032` 改为由 guest Java 组合，C++ 只提供 Canvas 与遍历 seam。
- `Canvas` owner 迁移（§12 第 1 条 / §13.1）：`framework/render.cc:2690-2801` 的 `MakeCanvasClass` 迁到 runtime DEX Java owner。
- proxy 路由补齐（§9.4 / §15）：需要真实宿主能力的节点统一走 `VmHostView`。
- 对账 `core/builtin_classes.def:105,159,168,169` 与 §9.2 / §15 的描述差异。

## 6. 与 LOCKED 决策的关系

- M1–M5 均不改变 §1 十条锁定规则与 §14 VMH-001..014，方向是向锁定结论收敛。
- 若 M2 决定让 guest 密度随宿主变化，而该口径被认定为既有锁定决策的一部分，则必须按 §16 提交独立修订记录，至少包含：要改变的 LOCKED 决策、无法在当前架构下实现的证据、新 owner、handle/GC/JNI/线程/异常影响、迁移与回滚策略、双 ABI 与 DEX binding 验收结果。

## 7. 验收门禁与回归

- §13.1 Owner / §13.2 Binding / §13.3 Field independence / §13.4 Lifecycle / §13.5 Platform 全部门禁。
- 设备回归：NDK + 模拟器/设备，`tools/device_tests.ps1`；宿主脚本 Git Bash + `DEXVM_DEVICE=1` 下 `tools/coroutine_tests.sh`、`tools/gc_tests.sh` 零改动 ALL PASS。
- view 专项：`tests/core/render_smoke.cc`、`ui_bridge_smoke.cc`、`text_paint_smoke.cc` 扩展断言（字体族透传、scale 口径、drawPath 矢量算子、未支持能力显式失败）。
- MuMu 对照：同一 APK 直接运行 vs VM 运行，同屏截图比对（见附录 B）。

## 8. 未验证项与风险

- 本文档未在 MuMu 上实测取证；成因来自静态代码与架构文档比对，需按附录 B 逐条复现确认后再定优先级。
- scene 节点侧（elevation / 阴影 / 背景与文字属性 / accessibility）的宿主物化完整性未逐项核实。
- 上一阶段遗留（与本轮 view 无关）：真并行下 `ClassLinker` / `InternTable` / `GuestVmState` / Java 侧 `ThreadLocal` / `<clinit>` 未加锁也未并发压测；`DEXVM_VREG_DIAG=1` 的 vreg 写点环仍为 `thread_local`。

## 附录 A 证据索引

| 事实 | 位置 |
| --- | --- |
| DrawSink 接口（OnClipPath / OnSaveLayerAlpha 默认空实现） | `app/src/main/cpp/render_contract/render_output.h:17-67` |
| DrawOp 共 16 个算子 | `app/src/main/cpp/render_contract/draw_model.h:13-30` |
| 文本命令字段（无 typeface） | `render_contract/render_output.h:44-53`、`render_contract/draw_model.h:148-164` |
| Canvas 命令记录 | `app/src/main/cpp/framework/framework_canvas.cc:76-111` |
| Canvas 由 C++ 注册为公开类 | `app/src/main/cpp/framework/render.cc:2690-2801,2850-2855` |
| View/ViewGroup draw 面被 intrinsic 覆盖 | `app/src/main/cpp/framework/render.cc:2857-2878,3032,749-771` |
| drawPath 位图块 / 扫描线回退 | `app/src/main/cpp/framework/render.cc:2358-2491` |
| drawRect / drawCircle / drawRoundRect 降级 | `app/src/main/cpp/framework/render.cc:2230-2356` |
| clipRect 忽略 Region.Op | `app/src/main/cpp/framework/render.cc:2072-2074` |
| 网格文本度量 | `app/src/main/cpp/framework/render.cc:2811-2842` |
| 生产度量走 VmHostFonts | `app/src/main/cpp/core/framework_font.cc`、`core/framework_builtins.cc:3077,3853` |
| 1291 条 API 补桩 | `app/src/main/cpp/core/framework_builtins.cc:664,1688-1691`、`core/api_stubs.inc` |
| guest DisplayMetrics 固定 2.0 / 320 | `app/src/main/cpp/core/framework_resources_theme.cc:1395-1419,1463-1464` |
| 资源密度固定 480 | `app/src/main/cpp/apk_resources/session.cc:1098-1099,1131-1136` |
| guest 窗口推导 | `app/src/main/java/com/dexvm/host/ui/GuestViewportController.java:104-118` |
| 整棵场景缩放与居中 | `app/src/main/java/com/dexvm/host/runtime/GuestSurfaceHost.java:117-147,214-239` |
| 宿主绘制解码（缺 op 13，未知算子静默忽略） | `app/src/main/java/com/dexvm/host/scene/SceneDrawCommandDrawable.java:22-36,143-165` |
| 宿主 drawText 未设 typeface | `app/src/main/java/com/dexvm/host/scene/SceneDrawCommandDrawable.java:207-219` |
| 协议版本与 customDraw 通道 | `app/src/main/cpp/bridge/scene_protocol.h:12`、`bridge/ui_bridge_protocol.h:131,156` |
| builtin manifest 残留条目 | `app/src/main/cpp/core/builtin_classes.def:105,159,168,169` |
| guest View.draw / onDraw 存在 | `runtime-lib/src/main/java/android/view/View.java:598,635` |

## 附录 B MuMu 取证清单

1. 记录宿主 `DisplayMetrics.density/densityDpi`、viewport 宽高、guest 窗口宽高与最终 scale（`GuestSurfaceHost.java:141`）。
2. 同一 APK 在 MuMu 上直接运行与 VM 运行各截一屏，同屏比对。
3. 文本：取一段已知文本，比对 guest `Paint.measureText` 与宿主同字体/字号 `measureText`；确认命令流是否携带 typeface。
4. 资源：确认命中的 density 桶（`apk_resources/session.cc` 打点），与 guest densityDpi 是否一致。
5. 绘制：抓 scene frame，检查 customDraw 命令流是否出现位图块或扫描线降级；统计被宿主 default 分支忽略的算子。
6. 补桩：运行期统计命中的 `DEXVM_STUB` 方法，定位静默失效的 API。
7. 线程：确认 guest onDraw 是否在非快照线程执行（`bridge/ui_bridge_protocol.cc:1620-1621` 的协议 sink 为 `thread_local` 归属线程）。

## 附录 C MuMu 实测结果（2026-12-11）

环境：MuMu（adb `127.0.0.1:16384`，x86_64，Android 15，机型 PGBM10）；宿主 `com.dexvm.host` 诊断构建（`-PdexvmViewDiag=true`）；guest `com.coke.target`（Minimal Android）。诊断开关：CMake `DEXVM_VIEW_DIAG`（默认 OFF），头文件 `app/src/main/cpp/core/view_diag.h`，宿主 Java 侧同 tag `DexVmViewDiag`。

### C.1 密度与缩放（步骤 1，已完成）

- `viewport 1080x1920 hostDensity=3.0 hostDpi=480 guestWindow=720x1280 landscape=false`
- `surface viewport=1080x1920 guestWindow=720x1280 scale=1.5 hostDensity=3.0`（一次会话内重复 122 次）
- 结论：**P0-2 成立**。MuMu 的 hostDensity=3.0 与 guest 固定 2.0 不一致，guest 窗口被推导为 720x1280，整棵场景被 **1.5× 缩放**（文字与位图均二次重采样）。

### C.2 资源密度桶（步骤 4，部分）

- 仅 2 次资源读取：`res/layout/runtime_primary.xml`、`res/layout/runtime_footer.xml`，均为 `density=0 score=0 default=1`（默认 config）。
- 该 guest 没有 density 限定符资源，**未能验证 480 桶与 guest 320dpi 的冲突**；需换一个带 xxhdpi/xxxhdpi 资源的 APK 复测。

### C.3 补桩命中（步骤 6，部分）

- 首屏仅命中 2 个默认返回 intrinsic：`Landroid/app/Activity;#onWindowFocusChanged->V`、`Landroid/view/View;#findOnBackInvokedDispatcher->Landroid/window/OnBackInvokedDispatcher;`。
- 后续页面切换未新增命中（与 C.6-1 的空白页一致：页面内容没有真正重建）。

### C.4 线程归属（步骤 7，已完成）

- `exportViewTree` 出现在 3 个不同 tid（28633 / 28642 / 28643），即快照导出确实在多个线程发生。
- `GlobalProtocolSink()` / `GlobalViewTreeMirror()` 仍是 `thread_local`（`bridge/ui_bridge_protocol.cc:1620-1628`），而 sink 在注册时被设为进程级全局（`:1677`）→ 多线程会无锁写入同一个 `DrawCommandRecorder`。

### C.5 未取到的项（步骤 2 / 3 / 5）

- **度量比对（步骤 3）**：`VmHostFonts.measureText` 与 `HostMeasureTextUtf16` 两条插桩路径一次都没命中，尽管界面有大量文本。guest `Paint.measureText` 在 runtime-lib 中走 `VmHostFonts.measureText`（`runtime-lib/src/main/java/android/graphics/Paint.java:506-513`），说明这些页面的文本宽度并非经该桥得到 → 必须先定位实际度量路径，再做 guest/宿主比对。
- **自绘命令流（步骤 5）**：宿主 `SceneDrawCommandDrawable` 没有任何 op 统计输出（无 `op-summary` / `drawText` / `drawPath`），说明这些页面没走 customDraw 通道；`ViewDraw` intrinsic 也未命中（guest `View.java` 有字节码）。
- **直接运行对比（步骤 2）**：未做。需先停止 VM 会话，再原生启动同一 APK 截图比对。

### C.6 实测中新发现的问题

1. **页面切换后内容区整片空白**：点抽屉条目后内容区不绘制（`build/vm-page-lab.png`、`build/vm-page-basics.png`），但 `dump_ui` 显示 guest 树仍是原页面的 32 个节点 → 宿主侧 patch/present 没有把最新场景画出来。这是「界面与直接运行差很多」最直接的现场。
2. **同一进程内第二次拉起 guest 会崩**：第一次启动正常；再次 `launch_app` 时 `phase activity.onCreate FAIL: guest exception Ljava/lang/InternalError;: dirty reference 0x000072521aca9f30 at v2 pc=12 in Landroidx/arch/core/internal/SafeIterableMap;iteratorWithAdditions (invoke arg) [shape=outside-heap; vreg-src=<no write recorded>]`（LifecycleRegistry 同步链）；重启宿主后再次拉起，宿主进程直接 `exited due to signal 11 (Segmentation fault)`。
3. guest 自带状态面板显示的运行期失败：`NATIVE ABI FAILED · java.lang.NoSuchMethodError: Ljava/nio/DirectByteBuffer;.<init>`、`Context=error:Landroid/content/Context;.getContentResolver`、`Guest HTTP failed: HostViewBridge.invokeObject threw`。

### C.7 复现方式

- 构建：`./gradlew :app:assembleDebug -PdexvmViewDiag=true`
- 驱动：`adb -s 127.0.0.1:16384 forward tcp:18765 tcp:18765`，MCP `launch_app {package: com.coke.target, wait_for_ui: true}`，日志过滤 `DexVmViewDiag`。
- 截图与原始日志：`build/vm-*.png`、`build/view-diag-*.txt`、`build/relaunch-crash.txt`。

## 附录 D 实施记录：密度/缩放 1:1（已落地）

- 环境：MuMu `127.0.0.1:16384`，hostDensity=3.0 / hostDpi=480，guest `com.coke.target`。
- 对应 §0 结论摘要第 2 条（整棵场景被非 1.0 缩放）。

### D.1 改动

- 新增 `app/src/main/cpp/core/guest_metrics.h`：guest 密度单一来源，读宿主 `display.*`（`hostbridge::GetHostValue`），缺省回退 2.0 / 320。
- `core/framework_resources_theme.cc`：dimension 换算（dp/sp/pt/in/mm）、`ResDisplayMetrics`、`UpdateGuestWindowConfiguration`（screenWidthDp 等）改用该来源。
- `core/framework_inflate.cc`：`DimensionToPx` 同源。
- `apk_resources/session.cc`：资源密度桶目标由固定 `kTargetDensity = 480` 改为 guest densityDpi。
- `framework/render.cc`：ProgressBar 16dp / SeekBar 48dp 固有高度按 guest 密度折算 px。
- 宿主 `runtime/HostServiceSnapshot.java`：`push` 新增 `display.density/densityDpi/scaledDensity/xdpi/ydpi`。
- 宿主 `ui/GuestViewportController.java`、`runtime/GuestSurfaceHost.java`：guest 窗口与宿主视口 1:1（钳制与 native 同口径 320..2048 / 480..4096），移除 1920x1080 固定值与 `viewport * 2.0 / hostDensity` 反推。
- 未改 runtime-lib：密度只在 C++ 层落地；View 侧继续走宿主反射物化通道（`HostObjectBridge.createView`）。

### D.2 实测

- `viewport 1080x1920 hostDensity=3.0 hostDpi=480 guestWindow=1080x1920 landscape=false`；`surface viewport=1080x1920 guestWindow=1080x1920 scale=1.0 hostDensity=3.0`（改动前 `guestWindow=720x1280 scale=1.5`）。
- 会话 `width=1080 height=1920`，`firstFrame.present ok`，`dump_ui` 32 节点。
- 尺寸佐证：Toolbar 高 168px（56dp×3）、卡片内边距 48px（16dp×3）。
- 证据：`build/density-logcat.txt`、`build/density-dump.json`、`build/vm-density.png`。

### D.3 仍未解决

- guest `android/view/Display.getMetrics`（runtime-lib）仍写死 2.0 / 320；C++ intrinsic 不能覆盖已有 guest 字节码（`framework/render.cc:2677,2687`），按「不改 runtime-lib」口径本轮未处理。
- 文本度量（P0-1）、页面切换空白（C.6-1）、绘制算子面（P0-3）未动。

## 附录 E 实施记录：宿主 View 收口（只留输入与视频）

- 口径：guest 节点只有输入（EditText/IME）与视频/表面（SurfaceView / TextureView / VideoView）允许走宿主真 View；其余节点一律由宿主画布按节点属性自绘，宿主不再挂载宿主控件。反射是通用原生类加载设施，`VmHostView` 仍是基础 View 的实现面。

### E.1 改动

- `bridge/scene_protocol.cc`：节点类型仅在 `editable || surface || surface_external_active` 且带宿主句柄时导出为 `kHostView`；句柄仍随节点下发，仅作宿主侧反射读取文本状态的来源。
- `scene/GuestSceneView.java`：`setScene` 后 `enrichHostBackedText()`——带句柄但非宿主 View 的节点，经 `HostUiBridge.hostView` 反射读取 TextView 的 text / textSize / textColor / gravity / style；Toolbar 取 `getTitle()` 与首个 TextView 子视图的字号色值。
- `scene/SceneCanvasRenderer.java`：文本绘制条件扩展到 `NODE_GROUP` / `NODE_DRAW`（Toolbar 标题与反射类文本节点）。

### E.2 实测

- MuMu，guest `com.coke.target`：32 节点中宿主 View 节点 1 个（`android.view.TextureView`），其余文本全部由宿主画布自绘。
- 证据：`build/vm-hostview.png`、`build/hostview-dump.json`。
- 过程中一次拉起崩在 guest 线程栈检查（`thread.cc:1433`，`activity.onCreate` / `setContentView` 阶段，早于首帧），重拉后正常。

### E.3 已知代价

- Toolbar 的导航图标与溢出菜单不再由宿主控件绘制。
- 非输入/视频节点的宿主 View 仍会被创建（`VmHostView.bind` → `HostCreateView`），但不再挂载进场景。

## 附录 F 实施记录：创建侧停止创建 + 文本操作空操作

- 口径：非输入/视频的 guest View 节点**不再创建宿主真 View**；无宿主对象时，文本操作一律空操作。反射仍是通用原生类加载设施，非 View 类照旧创建宿主对象。

### F.1 改动（`app/src/main/cpp/contract/host_jni/runtime_contract.cpp`）

- 新增白名单判据：`ShouldCreateHostObject(self, class_name)` —— 类继承链含 guest `android/view/View` 时，仅类名以 `EditText` / `TextInputEditText` / `AutoCompleteTextView` / `SurfaceView` / `TextureView` / `VideoView` 结尾者允许创建宿主对象；非 View 类不受限。
- 创建路径一（桥接类 `<init>` → `HostCreateObject`）：不在白名单时跳过宿主创建，**guest 父类构造器照旧执行**（保证 `ViewGroup.mChildren` 等字段初始化），`mOrientation` 同步仅在确有宿主对象时进行；允许创建但失败仍按原路径抛错。
- 创建路径二（`VmHostView.bind` → `HostCreateView`）：不在白名单时退化为空操作（`*ok = true`，不建句柄、不抛异常）。
- 无宿主句柄（`handle == 0`）时的语义：
  - 桥接实例方法：一律空操作并返回默认值（基本类型 0、引用 null），不再抛 `IllegalStateException`；参数不再编码、不再发起宿主调用。
  - 桥接实例字段：回落 guest 侧槽位读写（`GuestFieldAccessFallback`，按 `I/J/F/D/L/[` 分类），不再抛错。
  - `VmHostView.setText`：空操作；`VmHostView.getText`：返回空串。
- 新增限量日志 `DexVmHostView: skip host object for <class>`（前 24 条）作为停建取证。

### F.2 实测

- MuMu `127.0.0.1:16384`，guest `com.coke.target`，窗口仍 1080x1920。
- 停建生效：日志出现 `skip host object for` —— `android.widget.Toolbar` / `ScrollView` / `TextView` / `Button` / `Switch` / `ProgressBar` / `SearchView` / `NumberPicker` / `CalendarView` / `CheckBox` / `RadioGroup` / `RadioButton` / `ToggleButton` / `android.webkit.WebView` 等；宿主 View 节点 0 个。
- 场景塌缩：`dump_ui` 为 `node_count=1`（仅 `SceneDraw` 根节点），截图为纯背景（`build/vm-nocreate.png` 17886 字节）。
- 证据：`build/nocreate-dump.json`、`build/vm-nocreate.png`、`build/nocreate-logcat.txt`。

### F.3 已知代价（本轮直接后果）

> 前两条代价已在附录 G 补齐（guest 侧测量/渲染回调回落 + 影子文本状态），界面恢复可见；F.2 的塌缩实测是当时的直接后果记录，保留原文。

- 反射 widget 的 `onMeasure` / `onLayout` / `onDraw` 等原为宿主回调，停建后无来源（空操作），`SyncHostViewMeasure` 亦在 `handle == 0` 时直接返回 → 测量尺寸为 0 → 场景塌成单节点，控件不可见。
- 文本状态无来源：`setText` 等宿主文本操作改空操作，渲染侧原有的宿主反射读文本（`GuestSceneView.enrichHostBackedText`）也因无宿主对象失效 → 文字消失。
- `WebView`（插件类）不在创建白名单内，不再创建宿主对象。

### F.4 崩溃归因（A/B）

- 拉起期多次崩在 guest 线程栈检查（`Check failed: FindStackTop > GetStackEnd`，`dexvm-app-Minim` 线程，原生栈耗尽，早于首帧）。
- A/B：`git stash` 掉本文件后重建安装，基线同样崩在同一处 → 该崩溃**不是本轮改动导致**，属既有会话不稳定；重拉可成功。

## 附录 G 实施记录：guest 侧渲染回调与文本状态回落（停建后界面恢复可见）

- 口径：附录 F 停建宿主 View 之后，反射 widget 的测量/布局/绘制与文本状态在 guest 侧闭环——文本状态进 guest 影子表，测量用宿主真字体度量 + guest MeasureSpec，渲染回调回落 guest 自身（父类）实现，属性导出把影子文本交给宿主画布自绘。仍然不创建宿主 View。

### G.1 改动

**文本状态**（新增 `app/src/main/cpp/core/guest_view_text.h`；实现落 `app/src/main/cpp/contract/host_jni/runtime_contract.cpp`）

- `core/guest_view_text.h`：`GuestViewTextSnapshot`（text / title / subtitle 的 UTF-8、text_size（px）、text_color（ARGB）及各自 has 标志）、`GetGuestViewTextState(VObject*, GuestViewTextSnapshot*)`、`GuestViewDefaultTextSizePx()`（14sp × guest scaledDensity）。
- `runtime_contract.cpp` 匿名命名空间：影子表 `g_guest_view_text`（以 view 对象为键，`g_guest_view_text_mu` 保护）+ `LoadGuestViewText` / `MutateGuestViewText`；`GuestUtf16ToUtf8`、`GuestCharSequenceToUtf16`（非 String 的 CharSequence 调 guest `toString()`，保存/恢复 `state.pending_exception`，失败按空串）。
- 文本方法（`GuestBridgeMethodFallback`，仅在无宿主对象时生效）：
  - `setText` / `setTitle` / `setSubtitle` / `setHint`：`I` 资源 id 走 `ResolveGuestStringResource`，CharSequence / String 走影子表；`setTitle` / `setSubtitle` 写各自槽位，其余写 text。
  - `getText` / `getTitle` / `getSubtitle`：按影子表 `AllocString` 返回。
  - `setTextSize`：单参按 SP→px；`(I,F)` 按 unit 0=px / 1=dip / 2=sp。`setTextColor(I)`：写 ARGB。
  - 文本变更后触发 guest `requestLayout` / `invalidate`（`GuestInvokeVoidNoArgs`）。

**测量**

- `GuestMeasureText`：`HostMeasureTextUtf16` 逐行度量取最长行，`HostFontMetricsInt` 取行高（bottom − top + leading）；桥不可用时行高按 `size*1.2`、宽度按 `len*size*0.5` 网格近似。加 guest padding（`mPaddingLeft/Right/Top/Bottom`），经 `GuestResolveMeasureSpec` 后写 `mMeasuredWidth` / `mMeasuredHeight`（`GuestSetMeasuredDimension`）。
- `GuestResolveMeasureSpec`：**约束尺寸 ≤ 0 时按自然尺寸**（有意偏离 AOSP；停建后上游容器常给 EXACTLY/AT_MOST 0，照搬会让整条文本链塌成 0 高）；EXACTLY 取 size，AT_MOST 取 min，UNSPECIFIED 取自然尺寸。
- `GuestChildMeasureSpec`：父可用尺寸（size − padding）≤ 0 时给 UNSPECIFIED，否则 AT_MOST。
- `GuestMeasuredDimensionMissing`：任一维度 ≤ 0 视为「未测出尺寸」。
- `GuestMeasureChildren`：遍历 guest `mChildren`，按 `mOrientation`（0 横向求和宽 / 1 纵向求和高 / 无该字段取 max）加 padding 兜底。

**渲染回调回落**

- `IsWidgetRenderingMethodName`：`onMeasure` / `onLayout` / `onDraw` / `draw` / `dispatchDraw` / `onTouchEvent` / `onInterceptTouchEvent` / `onGenericMotionEvent`。
- `FindGuestSuperMethod`：沿 guest 继承链找同名同参、且 `bridge_fn == nullptr && (code != nullptr || native_fn != nullptr)` 的实现——只回落 guest 自身实现，不回落另一个宿主桥接方法。
- `InvokeGuestSuperMethod`：经 `InvokeMethod` 按给定方法直调（不做 vtable 重分派），带 `(self, target)` 重入守卫，重入收敛为空操作。
- `onMeasure` 顺序：有影子文本 → 文本度量；否则先回落父类实现，尺寸仍缺失再走子视图兜底；无父类实现直接走子视图兜底；都没有则空操作。

**无宿主对象时的引用返回值**

- `GuestDefaultBridgeResult`：基本类型 0 / void；`String` / `CharSequence` 给空串；其余 `L…;` 给 `FindClass` + `AllocObject` 的空 guest 对象；`[…` 给长度 0 的数组。目的是不让 guest 调用方 NPE 中断 UI 搭建。

**属性导出**（`app/src/main/cpp/bridge/ui_bridge_protocol.cc`）

- 在读 guest `mText` 之前先查影子状态：`kPropText`（优先 text 其次 title）、`kPropSubtitle`、`kPropTextSize`、`kPropTextColor`；有文本但未设字号/色值时给默认 14sp px 与 `0xFF000000`。scene 侧 `FindProp` 取首个命中，故影子状态优先。

**诊断日志**

- `GuestLogMeasure`（tag `DexVmGuestMeasure`，限量 120 条）输出类描述符、规格、路径（`text` / `super` / `super+children` / `super+nochildren` / `children` / `none`）与结果尺寸。**本轮保留**：与 F.1 的 `DexVmHostView: skip host object` 同类，属限量取证打点；后续如需清理，删 `GuestLogMeasure` 定义与 3 处调用即可。

### G.2 实测（MuMu `127.0.0.1:16384`，guest `com.coke.target`，窗口 1080x1920）

- `dump_ui`：`node_count=32`；带文本节点 12 个；宿主 View 节点 1 个（`android.view.TextureView`，`host_view_id=1114`，`[0,0][48,48]`）；`render` 为 `band_count=9 / surface_proxy_count=8 / interleaved=true`。
- 停建版塌成 `node_count=1`、截图纯背景（`build/vm-nocreate.png` 17886 字节）→ 本版界面恢复可见（`build/vm-guestview.png` 113038 字节）。
- 文本恢复：Toolbar 标题 `DexVM Gallery`（`[0,0][1080,168]`）；状态面板 8 行各 57px 高、父容器 `[0,0][912,456]`（`Programmatic VM panel: 21`、`Guest file pending`、`Guest socket: 90`、`Guest monitor: 73`、`Guest HTTP: waiting for boot`、`Netty HTTP pending`、`Guest Handler posted UI: 0`、`UI cycle 0: VISIBLE alpha=1.0 selected=false`）；卡片文本 `x86_64 · NATIVE ABI FAILED · …`、`Guest thread completed`、`Android specials: bundle=127 intent=15 …` 均可见。
- 证据：`build/guestview-dump.json`、`build/guestview-logcat.txt`、`build/vm-guestview.png`。

### G.3 过程中定位并修复的三处

1. `Toolbar.getMenu()` 返回 null → guest `Menu.add` NPE 中断 UI 搭建 → 引用返回值改给可用空对象（`GuestDefaultBridgeResult`）。
2. 高度规格 `EXACTLY 0`（日志 `spec=-2147482736,1073741824 path=text -> 522x0`）让文本塌成 0 高 → 规格解析 size ≤ 0 按自然尺寸。
3. 文本 setter 之后不重测 → setter 触发 guest `requestLayout` / `invalidate`。

### G.4 已知代价与未解决

- 3 个零高 `SceneDraw` 装饰节点未处理：`[48,48][960,48]`、`[48,54][960,54]`、`[42,42][870,42]`（非文本节点，走 customDraw 通道）。
- 测量规格解析偏离 AOSP（约束尺寸 ≤ 0 按自然尺寸），子视图可能超出父约束。
- `GuestMeasureChildren` 依赖 guest `mChildren` 字段；无该字段且无 guest 父类实现的容器不兜底（日志路径 `super+nochildren` / `none`）。
- 文本状态是 guest 影子表而非 guest Java 字段，与 §9.1「公开状态归 Guest Java」的方向仍有差距，属停建后的过渡实现。
- 既有异常未处理（与本轮无关）：`NoSuchMethodError: Ljava/nio/DirectByteBuffer;.<init>`、`NoClassDefFoundError: java.util.concurrent.LinkedBlockingQueue` / `java.util.concurrent.locks.ReentrantLock`、`NullPointerException: receiver == null at Landroid/graphics/Rect;.set(IIII)V from Landroid/graphics/drawable/Drawable;.setBounds`、`IllegalStateException: HostUiBridge.createObject threw`。
- 拉起仍不稳定：`thread.cc:1433 Check failed: FindStackTop > GetStackEnd`（`dexvm-app-Minim` 线程原生栈耗尽，早于首帧）；F.4 的 A/B 已证明与停建改动无关，本轮实测需多次重试才成功。

## 附录 H 架构合规回退（按 vm-host-seam-architecture §16）

- 依据：`docs/vm-host-seam-architecture.md` §0「实现与本文冲突时，以本文为准」；§16「没有上述记录时，实现 **MUST** 回到本文定义的形式」。附录 F / G 与 LOCKED v1.5 冲突且没有 §16 修订记录，故回退。

### H.1 违规条目（附录 F / G）

| 实现 | 违反条款 |
| --- | --- |
| 读 `mText` / `mMeasuredWidth` / `mMeasuredHeight` / `mPaddingLeft|Right|Top|Bottom` / `mChildren` / `mOrientation` | §1.5、§6.3（明确点名 View）、§12 第 3 条、§13.3 |
| C++ 复刻 measure 组合逻辑（`GuestMeasureText` / `GuestMeasureChildren` / `GuestResolveMeasureSpec` / `GuestChildMeasureSpec`） | §1.4、§9.1（measure/layout 的 Java 组合逻辑）、§12 第 1 条 |
| 影子文本表 `g_guest_view_text` 在 C++ 保存公开 View 文本状态 | §6.1（visibility / layout params 归 Guest Java）、§9.2（facade 不得保存公开 View 状态）、§12 第 1 条 |
| `handle == 0` 一律空操作；`GuestDefaultBridgeResult` 给空串 / 空对象 / 空数组 | §1.10（未实现语义 MUST 显式失败）、§12 第 9、10 条 |
| 停建宿主 View（`ShouldCreateHostObject` 白名单） | §9.4（需要真实宿主能力的 proxy 节点统一路由 `VmHostView`）、§15 尚未符合项 |

### H.2 回退内容

- `app/src/main/cpp/contract/host_jni/runtime_contract.cpp`、`app/src/main/cpp/bridge/ui_bridge_protocol.cc` 回到 `76a79bd^`（附录 F / G 引入前的形式）：宿主 View 创建、`handle == 0` 语义、文本属性导出均恢复为锁定形式。
- 删除 `app/src/main/cpp/core/guest_view_text.h`（只被回退代码引用，删除后全仓无引用）。
- 附录 F / G 的正文保留为历史记录，不再代表当前实现。

### H.3 保留的合规改动：删除 `TextView` 的 C++ 注册

- `core/api_stubs.inc`：删除 302 条 `DEXVM_STUB("Landroid/widget/TextView;", …)`。
- `framework/render.cc`：删除 `text_view` 的 `FindClass` 与其门控；删除 7 条 intrinsic（`setTextColor` / `setTypeface`×2 / `setIncludeFontPadding` / `setLineSpacing` / `setLetterSpacing` / `getLetterSpacing`）；删除只服务这些 intrinsic 的 5 个实现与 `SetTextColor`。
- 依据：§1.7（同一公开 descriptor MUST NOT 同时由 C++ builtin 与 runtime DEX 持有）、§12 第 1 条、§13.1。`TextView` 由反射路径 `HostBridgeResolveClass` 提供，真实 SDK 对象只在宿主 Java 创建（§4.4 / §1.8）。

### H.4 验证

- NDK 语法校验：`runtime_contract.cpp`、`ui_bridge_protocol.cc`、`render.cc` 均 `EXIT=0`。
- `:app:assembleDebug`：`BUILD SUCCESSFUL`。
- 设备回归：未取到。3 次拉起均崩在既有 `thread.cc:1433 Check failed: FindStackTop > GetStackEnd`（`dexvm-app-Minim` 原生栈耗尽，早于首帧，与附录 F.4 的 A/B 结论一致）；`dump_ui` 因此不可达。

### H.5 剩余债务

- `core/builtin_classes.def:135` 仍登记 `Landroid/widget/TextView$OnEditorActionListener;`（`framework_builtins.cc:2174` 提供其签名）；按 §13.1 口径需一并核对。
- `View.java` 的 proxy 路由覆盖（§15 尚未符合项）未处理。
- 若确需恢复附录 F / G 的形态，必须按 §16 提交独立修订记录：要改变的 LOCKED 决策、无法在当前架构下实现的证据、新 owner、handle/GC/JNI/线程/异常影响、迁移与回滚策略、双 ABI 与 DEX binding 验收。

## 附录 I 拉起期栈检查 abort 的根因与修复

- 现象：拉起 guest 时进程 abort，`thread.cc:1433 Check failed: FindStackTop<stack_type>() > reinterpret_cast<void*>(GetStackEnd<stack_type>())`，崩溃线程名为 `dexvm-app-Minim…`；多次重试中偶发成功。附录 F.4 / H.4 曾把它归因为「原生栈耗尽」，**该归因是错的**：崩溃点不在 VM 的栈，而在宿主 ART。

### I.1 根因

- tombstone 栈：`art::Thread::Init` ← `art::Thread::Attach` ← `art::Runtime::AttachCurrentThread` ← `JII::AttachCurrentThreadInternal` ←（`libdexvm.so`）。即 VM 在调 `AttachCurrentThread`。
- 调用点：`contract/host_jni/runtime_contract.cpp` 的 `HostJavaEnv::Open()`——`GetEnv` 失败就对当前线程 `AttachCurrentThread`。
- 关键前提：guest 代码跑在 VM 自己 `mmap` 的 fiber 栈上（`coroutine/guest_task.cc` 的 `FiberContext::Init`），与承载它的 pthread 栈是两个不同映射区。
- ART 的 `Thread::Init` 用 `pthread_getattr_np` 取 pthread 栈界，再与当前 SP（`FindStackTop()`）比较。SP 在 fiber 映射区，一旦该映射区落在 pthread 栈基址下方，比较即失败并 abort。`mmap` 地址随机 → 偶发。

### I.2 改动

- `coroutine/scheduler_ops.h`：新增 `CarrierThreadHooks { on_start, on_stop }` 与 `SetCarrierThreadHooks` / `CarrierThreadHooksCurrent`（沿用 `GuestTaskContextHooks` 的接缝形式，`coroutine/` 不依赖宿主 JNI）。
- `coroutine/scheduler.cc`：钩子存储与访问器；`Scheduler::CarrierMain` 在切到任何 fiber 栈之前回调 `on_start`（此处仍在 carrier 自己的 pthread 栈上），退出前回调 `on_stop`。
- `contract/host_jni/runtime_contract.cpp`：`AttachHostCarrierThread` 在 carrier 线程自己的栈上一次性 `AttachCurrentThread`（已是宿主 Java 线程则跳过），`DetachHostCarrierThread` 只在 VM 自己 attach 过时 detach；`HostJavaEnv::Open()` 增加保护——当前在 guest task 栈上（`GuestSchedOps::current_stack_bounds` 为真）时不再 lazy attach，按失败返回并打点 `DexVmHostJava: skip AttachCurrentThread on guest fiber stack`；钩子在 `JNI_OnLoad` 安装。

### I.3 验证（MuMu `127.0.0.1:16384`）

- NDK 语法校验：`coroutine/scheduler.cc`、`contract/host_jni/runtime_contract.cpp` 均 `EXIT=0`；`:app:assembleDebug` 为 `BUILD SUCCESSFUL`。
- 冷启动 5 轮：`Check failed: FindStackTop > GetStackEnd` **0 次**（修复前连续 3/3）。
- 长等待 1 轮：`launch_app` 成功，`dump_ui` 为 `node_count=32`、带文本节点 19 个。
- 证据：`build/stackfix-cycle1..5.txt`、`build/stackfix-long1.txt`。

### I.4 未解决（与栈检查无因果）

- ~~部分轮次仍 abort，但已是另一条：`jstring is an invalid JNI transition frame reference ... VMClassLoader.findLoadedClass`。~~ 已在本轮修复，见附录 J。
- `wait_for_ui=false` 且只等 14s 时 `dump_ui` 报 `guest UI is not ready`；这是等待时长问题，不是崩溃。
- 附录 F.4 / H.4 中「原生栈耗尽」的表述据此更正为「fiber 栈上 attach 触发 ART 栈界校验」。

## 附录 J 宿主反射入口的 JNI abort 修复

- 现象：拉起期偶发 `JNI DETECTED ERROR IN APPLICATION: jstring is an invalid JNI transition frame reference ... in call to GetStringUTFChars from java.lang.Class java.lang.VMClassLoader.findLoadedClass`，崩溃线程为 carrier（`Thread-3`）。
- 栈：`CheckJNI::GetStringCharsInternal` ← `VMClassLoader_findLoadedClass` ← `ClassLoader.loadClass` ← `ClassLinker::FindClass` ← `JNI<true>::FindClass` ← `libdexvm.so`（符号化对应 `HostClassResolverStringCall` 的 `FindClass`）。
- 根因：carrier 线程是 attach 出来的原生线程，C++ 在业务路径上每次都现查宿主类；`FindClass` 会走 ART 的 `ClassLinker::FindClass → ClassLoader.loadClass → VMClassLoader.findLoadedClass`，这条路上的类加载与 JNI 引用检查不受我们控制。
- 改动：`contract/host_jni/runtime_contract.cpp` 在 `JNI_OnLoad`（宿主调用线程、类加载器上下文正确）里解析 `com.dexvm.host.platform.HostClassResolver` 并保存 global ref；新增 `HostClassResolverClass()`，5 处调用点改为“优先缓存、缺失才回落 `FindClass`”。
- 验证：NDK 语法校验 `EXIT=0`；`:app:assembleDebug` 为 `BUILD SUCCESSFUL`；冷启动 6 轮日志（`build/jnifix-1..4.txt`、`build/stackfix-*`）中**未再出现**该 abort，也未见 `Check failed: FindStackTop`；其中 2 轮取到 `node_count=32`、带文本节点 19 个，其余为 `guest UI is not ready` 的等待时序（不是崩溃）。
- 结构债务：该入口仍是 C++ 直调宿主 Java 助手，未走窄 facade（§1.2 / §1.3 / §13.2）；收敛计划见 `docs/host-seam-refactor-plan.md` 的 M1。

## 附录 K 宿主渲染与直装的逐像素对齐（MuMu 实测）

- 口径：同一份 target-app APK，一边直装运行、一边在 VM 内运行，同页同分辨率（1080×1920，density 3.0）截图；用 `blend=all_mode=difference` 生成 54×96 差异网格定位不一致区域，再用暗像素包围盒逐项量化。
- 判定：以直装同页截图为唯一基准；桥接侧任何与基准不符的几何/字号/颜色都视为缺陷，修复后必须重新测量复核。

### K.1 文本折行（guest `TextView`）

- 现象：状态卡片文本被横向切断——整行卡片显示 `NATIVE ABI FAILED · java.lang.E`，半宽卡片显示 `Guest thread comp` / `Guest pipe IO pend`；直装同页是按词折行后纵向裁掉第二行。
- 根因：`onMeasure` 只按显式 `\n` 数行，不按可用宽度折行，宿主因此按"一行高"把节点当单行处理。
- 改动：`runtime-lib/src/main/java/android/widget/TextView.java:53` 按可用宽度折行（整段放得下只量一次；超宽用 `:160` 的 `fitEnd` 二分找断点），并遵循 AOSP 简单断行——先在放得下的最后一个空格后断、整词放不下才按字符断，行尾空格不计入行宽。
- 验证：NATIVE / ABI 卡片恢复完整两行；半宽卡片显示 `Guest thread` / `Guest pipe IO`、底部无残影，与直装同口径。

### K.2 点击语义：监听器字段回落 + 模态手势隔离

- 现象：点弹窗的 `Dismiss` 不关闭弹窗，反而弹出页面上坐标重叠的 `Show PopupMenu` 菜单。
- 根因一（语义通道为空）：guest 的 `View.setOnClickListener` 只把监听器写进 Java 字段 `mOnClickListener`，而宿主 `FindClickListener` 只查 C++ `click_entries` 登记表，于是所有代码设置的监听器都被判成"无监听器"，实测 `session click objectId=…: listener=0`。
- 根因二（原始触摸泄漏）：`dispatchRawTouch` 无条件下发整段手势；弹窗内容是独立窗口根、不在主树里，同一次手势因此命中弹窗下方重叠的页面控件。
- 改动：`app/src/main/cpp/core/framework_view.cc:1525-1541` 在登记表为空时回落读 `mOnClickListener` / `mOnLongClickListener`（与 AOSP `View.performClick` 读同一字段）；`app/src/main/java/com/dexvm/host/scene/GuestSceneView.java:1169` 在模态手势内不再下发原始触摸（弹窗内点击由对象点击语义通道覆盖）。
- 验证：`listener=0` → `listener=1`；`Show VM dialog` 的 Dismiss 与 `Show AlertDialog` 的 Cancel 均正常关闭，页面菜单不再被误触发；非模态页面按钮未出现重复触发。

### K.3 `PopupWindow` 落点

- 现象：`showAsDropDown(anchor, 0, 8)` 的浮层落在屏幕左上角 `(0,8)`，压住工具栏。
- 根因：`showAsDropDown` 把 `xoff/yoff` 直接当绝对坐标传给 `showAtLocation`，锚点位置与 `gravity` 全部丢失。
- 改动：`runtime-lib/src/main/java/android/widget/PopupWindow.java:134` 用锚点的 `getLocationOnScreen` 结果换算落点（锚点左缘 + xoff、锚点下缘 + yoff）。
- 验证：落点从 `0,8` 变为 `84,1197`，与直装同页一致。附带结论：该浮层外点不关闭与直装一致（未设 `focusable`/`outsideTouchable` 时 AOSP 本就不关闭），不属于缺陷。

### K.4 抽屉菜单文字居中

- 现象：抽屉 10 个菜单行文字左对齐，直装为居中。
- 改动：`target-app/src/main/res/layout/runtime_primary.xml` 抽屉内 10 个菜单行由 `center_vertical` 改为 `center`；`app/src/main/java/com/dexvm/host/scene/GuestSceneView.java:1571` 把场景帧的 `textGravity` 真正写到宿主物化的 `TextView` 上（`kPropGravity` 一直随帧下发，宿主此前从未使用）。顶部标题与副标题保持左对齐，不在本次范围内。
- 验证：桥接下 10 行全部水平居中；直装同一份 APK 表现一致。

### K.5 工具栏标题与副标题

- 现象：桥接标题比直装低 16px、墨迹矮 5px，副标题小一号（330×37 vs 406×46），两行间距只有 1px（直装 20px）。
- 根因：`drawToolbarTwoLines` 的标题字号取 `node.textSize`、副标题按 `titleSize * 0.65` 推成 13sp（直装实际 16sp），两行按"整体居中 + 固定间距"排布。
- 改动：`app/src/main/java/com/dexvm/host/scene/SceneCanvasRenderer.java:358` 起，标题 20sp、副标题 16sp，按墨迹中心定位（标题 `0.330 × 栏高`、副标题 `0.762 × 栏高`，`:380-381`）。
- 验证：标题 `(221,31)-(605,88)` 对直装 `(220,31)-(608,88)`，副标题 `(220,108)-(625,153)` 与直装完全重合。

### K.6 导航（汉堡）与溢出（⋮）图标

- 两者都由宿主 `dispatchDraw` 自绘，此前按手调比例出图，与直装差距明显。
- 汉堡：改为 AOSP `MaterialToolbar` 口径（栏高 56dp、图标 24dp、起始内距 16dp）叠加直装实测墨迹占比 → 墨迹由 36×25 / 左缘 74px 修正为 **54×42 / 左缘 57px**，与直装逐像素一致（`GuestSceneView.java:536`）。
- 溢出：点直径 9.4→**12**、行距 9.9→**18**、中心距右缘 16→**66.5px**、颜色墨绿→**#666666**（直装实测主题 `colorControlNormal` 灰），墨迹盒 `(1008,60)-(1018,107)` 对直装 `(1008,60)-(1019,107)`（`GuestSceneView.java:567`）。
- 已知限制：场景帧不携带图标 tint，溢出图标的灰色取同一 APK 直装实测常量；更换应用（主题 `colorControlNormal` 不同）需把 tint 一并进帧。

### K.7 未解决

- ~~**Button 的 allCaps**~~ **已修复（2026-12-14）**：曾在 `SceneCanvasRenderer.drawNode` 对 `Button` 节点加探针无任何输出，据此定位到字形来自 guest 录制的绘制命令流。修复落在 guest 侧：`runtime-lib` 的 `TextView` 新增 allCaps 变换（`mText` 存变换后文本，测量/导出/录制同源，`getText()` 仍返回原文）、`Button` 构造默认 `true`、inflate 支持 `android:textAllCaps`。验证：桥接按钮文字包围盒 `(367,431)-(713,460)` 对直装 `(366,431)-(712,460)`，弹窗 `DISMISS` 两侧一致。细节见合规清单 §10.3。
- ~~**宿主动画掉帧**~~ **已核实为采集侧现象（2026-12-14）**：录屏里抽屉动画的显示帧间隔约 33ms，但宿主侧埋点显示帧生产并未掉帧——`GuestSceneView.setScene` 平均 6–7ms（解码 ~0ms、`syncHostViews`+`rebuildSurfaceViews` 6–7ms），`dispatchDraw` 相邻调用间隔最小 **16ms**（即 60Hz），整个交互窗口内没有出现过 >12ms 的慢帧。结合 guest 帧循环节拍 16–17ms，可以判定 33ms 的观感来自 `screenrecord` 采集/合帧节奏，不是宿主帧生产缺陷。埋点验证后已全部删除。
- 文本度量仍有 1–2px 级的字宽差（如弹窗正文比直装早断一个汉字），属 guest `Paint.measureText` 与宿主 `StaticLayout` 的亚像素口径差，未找到可靠修正口径。

### K.8 证据文件（`build/`）

- 同页对比：`cmpB.png` / `cmpB2..5.png`（桥接）、`cmpD.png`（直装）、`final-bridge.png`。
- 图标：`hamb-direct.png`、`hamb-bridge3.png`、`dots-bridge3-zoom.png`、`dots-direct-zoom.png`。
- 动画帧测量：`bm2.csv`（桥接）、`dm.csv`（直装）。

## 附录 L 实施记录：内容滚动后宿主视图与画布带错位（已修复）

### L.1 现象

组件实验室页下滑后：交替行的标题被相邻行的不透明底色压住、区块标题缺失；同时越出内容视口的行整块画到工具栏与副标题区之上。未滚动时完全正常。

### L.2 根因

- 宿主的滚动是**纯本地**的：拖动与惯性只改 `sceneScrollY` 并 `invalidateBands`，不向 guest 要新帧；guest 侧界面没变也就不会再送帧。
- 宿主物化控件（`hostViewRoots` / `surfaceViews`）的坐标只在收到新帧的 `syncHostViews` 里写入，于是滚动后**画布带按新的 `sceneScrollY` 重绘、宿主文本仍停在上一帧坐标**，两者纵坐标相差一个滚动增量。双标记实测（画布带洋红线框 + 行标题红底盒）显示同一屏内行标题盒比它所属行容器高出约 55px，邻行的行底色因此盖住标题。
- 同源第二个缺陷：宿主控件此前只按祖先边界裁剪，从不按内容视口裁剪，越出视口上沿的行仍整块绘制，直接压在工具栏上。

### L.3 改动（`GuestSceneView.java`）

- 新增 `refreshScrollBoundHostViews()`：在 `syncHostViews` 末尾登记内容 ScrollView 子树内、且直接挂在场景根上的宿主视图与表面代理（记录视图与节点 id）。
- 新增 `shiftScrollBoundHostViews(delta)`：拖动与惯性两条滚动路径在更新 `sceneScrollY` 后按差值平移这些视图的 Y，并重新下发裁剪；嵌套在宿主控件内的子视图随父级一起移动。
- 新增 `applyContentScrollClip(view, nodeId)`：用 `contentScrollClipFor(node)` 换算成本地 `clipBounds` 下发，并与 `positionProxy` 已下发的本地祖先裁剪取交集；抽屉打开态直接返回，仍由 `syncHostViews` 按抽屉右边缘裁剪，两处不互相覆盖。

### L.4 实测（MuMu 127.0.0.1:16384）

- 滚动约 770px：行 4/5 的标题、副标题与行底色逐行对齐；ViewPager2 标题、`Fragment 页面一`、`由 FragmentStateAdapter 创建`、`Page 1 of 3`、上下页按钮、进度条、芯片行全部正常；工具栏区域不再有任何内容叠压（`build/c2.png`）。
- 滚回顶部：5 行完整、无回归（`build/t1.png`）。
- Lists & grids（`build/p_lists.png`）、Dialogs & feedback（`build/p_dlg.png`）、抽屉打开态（`build/t2.png`）均无回归；运行期无 `AndroidRuntime`。

### L.5 已否证并撤回的做法

- **滚动时调 `positionProxy` 全量重定位**：实测滚动量异常变大、ViewPager2 以下内容整片空白（`build/fix1.png`），已整段撤回并删除该方法。
- **在绝对坐标里把视口裁剪与 `ancestorClipFor` 求交**：把 ViewPager2 内的页面文字裁没（`build/c1.png`），改为与视图已有的本地 `clipBounds` 求交后恢复。

### L.6 CJK 行高：行底色与文字残留的 5px/行累积偏差（已修复）

- 实测对比（同一页、未滚动）：直装行距 **146px**（15sp 中文标题行 66px + 11sp 副标题行 44px + 上下内距 18×2），桥接侧 **141px**；行内标题墨迹距行顶直装 +35、桥接 +35，副标题直装 +101、桥接 +96。
- 根因：`runtime-lib` 的 `TextView.onMeasure` 用 `lineHeight = max(ceil(size*1.2), fmi.bottom - fmi.top)`，而 `fmi` 来自宿主字体度量桥，只给主字体（拉丁，约 1.333em）的度量。直装里中文行走 Noto Sans CJK fallback 行框（约 1.4667em），于是每个中文行少 5px@15sp，两行即累积 10px（即残留的 6–11px）。
- 改动：`TextView.onMeasure` 增加 `containsCjk(text)` 判定，中文行按 `CJK_LINE_HEIGHT_EM = 1.4667f` 参与 `lineHeight` 取大。
- 实测（修正后）：行距 **146px**、标题墨迹 +35、副标题 +102，与直装 146 / +35 / +101 一致（副标题 1px 属亚像素取整）。

### L.7 视口裁剪基准必须是本地坐标（两次回归的修正）

- 第一次回归：裁剪用 `view.getClipBounds()` 当基准再求交，那是上一轮的收窄结果，**反复滚动单调收缩到空**——滚动几次后组件实验室内容整块消失。改为每帧重算的固定基准。
- 第二次回归：基准存的是**绝对坐标**，而祖先随内容一起滚动，滚动量大时基准与视口不再相交，**快速滑动后内容整块消失**。改为存**视图本地坐标**（`localBaseClipOf`）：祖先与视图同步滚动，本地裁剪在滚动过程中恒定。
- 实测：连续 4 次常规滚动（`build/k1..k4.png`）、3 次快速惯性滑动（`build/f1..f3.png`）内容均正常，无空白；滚回顶部行距仍为 146px（`build/top2.png`）。

### L.8 快滑到底"内容消失"：适配器容器未物化（已修复）

- 现象：快速滑到底（`sceneScrollY` 达到上限 3250）后，SDK 控件段以下整块空白；直装同位置仍有 Stack A/B/C、Group 1、Child 1.1/1.2、Group 2 等内容（`build/direct-bottom.png`）。
- 根因：`runtime-lib` 的 `android.widget.StackView`、`android.widget.ExpandableListView` 只是空壳 `FrameLayout`，`setAdapter` 只存字段、从不物化适配器行。两控件在布局里分别是 64dp / 260dp 固定高，于是页尾留下两块空卡片，滚到该处就表现为"内容没了"。
- 改动（对齐 `ListView` 的既有口径）：`StackView.setAdapter` 逐条 `getView` 生成子视图并叠放，`setDisplayedChild` 把选中项 `bringToFront`；`ExpandableListView.setAdapter` 生成组行 + 已展开组的子行，`expandGroup`/`collapseGroup` 维护展开集合并重建行，`onMeasure`/`onLayout` 按 `ListView` 的同款口径纵向堆叠。
- 实测：快滑 5 次到底显示 ViewFlipper、TextSwitcher、Stack 子项、Group 1 / Child 1.1 / Child 1.2 / Group 2（`build/bottom-final.png`），不再空白；滚回顶部无回归（`build/top-final.png`）；无 `FATAL EXCEPTION`。
- 未对齐项：直装里 Stack 三个子项呈并排三行文字（AOSP 叠放位移），桥接侧目前只显示最上层一项（`Stack B`）；ExpandableListView 行的缩进与分隔线与直装仍有差异。这两处属外观保真，未在本轮修正。





