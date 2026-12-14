# 宿主缝一次性重构（依据 vm-host-seam-architecture LOCKED v1.8）

- 基准：`docs/vm-host-seam-architecture.md`（LOCKED v1.8），冲突以基准为准（§0）；v1.6–v1.8 = 命名按能力来源（基准 §1.1、§16.1 REV-1.6～REV-1.8：VM 与混合能力用 `Vm*`，纯宿主能力用 `VmHost*`）。
- 效力：改 LOCKED 项必须先有 §16 修订记录；没有记录时实现 MUST 回到基准形式（§16 末句）。
- 做法：不分期，一次清完；每项都可复算（§5）。
- 取证环境：MuMu `127.0.0.1:16384`（Android 15 / x86_64），宿主 `com.dexvm.host`，guest `com.coke.target`。
- 状态：已落地 R1–R9；C3/C4/C6–C9/C11/C13 待清除；D1–D3 已定；§7 有 1 项待你定；2026-12-14 渲染对齐引出的 N1–N3 见 §9。**改动未提交 git。**

## 1. 目标形态

~~~text
Guest Java（runtime-lib）  公开状态 + measure/layout/draw 组合 + listener
   │ static native（描述符 + 完整签名）
窄 facade  VmContext（① VM：装配 + 解析 APK 资源 ② 宿主：display 密度；无公开状态）
   │ BindWellKnownNatives 在 LinkClass 后绑定
C++ VM backend  句柄表 + JNI；无公开类注册、无字段解析
   │ opaque long handle
宿主 Java  HostUiBridge / HostObjectBridge / HostClassResolver
~~~

三条硬约束：Guest Java 不得持 host jobject（§12 第 6 条）；C++ 不得按字段名访问公开类（§1.5、§6.3）；未实现语义必须显式失败（§1.10）。

## 2. 已落地

| # | 内容 | 验证 |
| --- | --- | --- |
| R1 | `android/widget/TextView` 的 302 条 C++ 桩 | `api_stubs.inc` 计数 **0** |
| R2 | `render.cc` 的 `text_view` 查找 + 7 条 intrinsic + 5 个实现 + `SetTextColor` | 计数 **0** |
| R3 | 停建宿主 View 的 `ShouldCreateHostObject` 及空操作语义 | 计数 **0** |
| R4 | 影子文本表 / `GuestMeasureText` / `GuestMeasureChildren` / `guest_view_text.h` | 计数 **0**，文件不存在 |
| R5 | 资源 id 参数的声明与解析移到上下文层：`core/framework_api/resource_args.h` + `core/framework_resource_args.cc` | 派发文件里 `Landroid/widget/TextView;` 计数 **0** |
| R7 | 业务路径不再懒查宿主类：`HostBridgeClass`/`HostObjectBridgeClass`/`HostClassResolverClass` 只取 `JNI_OnLoad` 的 global ref，缺失即失败 | `functions->FindClass` 计数 **4**（全部在 `JNI_OnLoad`）；`:app:assembleDebug` 通过 |
| R6 | inflate 不再按字段名写文本：`text`/`textSize`/`textColor` 改走 `InvokeVirtualByName` 调 `setText`/`setTextSize`/`setTextColor`（`core/framework_inflate.cc`） | `mText"\|mTextSize"\|mTextColor"` 计数 **0**；`:app:assembleDebug` 通过 |

| R8 | C10 迁出：`TextView$OnEditorActionListener` 从 builtin manifest 与 `kInterfaces` 骨架删除，改由通用反射解析 | `builtin_classes.def` / `framework_builtins.cc` 计数 **0** |

| R9 | C14：在**既有** `runtime-lib/.../android/content/VmContext.java`（原 `getResources`/`dataDir`/`subdir`）上新增 native 能力面：`resolveString`/`resolveDimension`/`themeColorAttribute`/`density`/`scaledDensity`/`densityDpi`；`BindVmContextMethods` 在 LinkClass 绑定（`Landroid/content/VmContext;`）；解析助手在 `core/framework_inflate.cc`（guest 资源表）；`Context.getText(int)` 与 `Resources.getDisplayMetrics()` 已接线 | `:app:assembleDebug` 通过；`builtins.cc` 绑定分支描述符为 `Landroid/content/VmContext;` |

## 3. 待清除（一次清完）

| # | 清除对象 | 位置 | 现在 → 目标 | 替代 |
| --- | --- | --- | --- | --- |
| C3 | 按字段名读写 View | `core/framework_view.cc` | 193 → 0 | guest getter/setter 或 seam 参数 |
| C4 | 导出侧字段读取 | `bridge/ui_bridge_protocol.cc` | 105 → 0 | `getText()` / `getPadding*` 等 |
| C6 | View/ViewGroup/LinearLayout 的 measure/layout/draw intrinsic | `framework/render.cc` | 9 → 0（其余 49 条保留） | 组合逻辑迁 `runtime-lib`；无实现即显式失败 |
| C7 | 公开类 `MakeClass` | `core/framework_builtins.cc` | 53 → 0 | 宿主反射（§4.4）或 runtime DEX |
| C8 | manifest 公开类条目 | `core/builtin_classes.def` | 70 条逐条确认 → 公开类 0 | 同上 |
| C9 | 伪造成功的 API 桩 | `core/api_stubs.inc` | 2302 → 分类清零 | 安全 no-op 标注保留，其余显式抛 |
| C11 | `Canvas` 的 C++ 注册（`MakeCanvasClass`，约 47 条 intrinsic） | `framework/render.cc` | 1 → runtime DEX owner | 新增 guest `Canvas.java` + 窄 facade `VmCanvas`，同一次改动删除 C++ 注册；**必须原子完成**，否则同 descriptor 双 owner（§1.7） |
| C13 | 宿主 View facade：`VmHostView`（4 条、0 调用）**已删除**（REV-1.10）；`VmViewHost`（40 条 static native、`View.java` 37 处调用）待迁 | `runtime-lib/.../android/view/VmViewHost.java`、`core/builtins_vm_view_host.cc`、`core/builtins.cc`、`core/host_view_seams.h` | `VmHostView` 1 → 0；`VmViewHost` 待 → 0 | 能力回 guest 自绘/自管，窗口类能力落 `VmContext`；映射见 §3.1 |

指标口径修正：`framework/` 层的 21 处 `FindClass` 是 **VM 侧** `linker->FindClass`（guest 类解析），不是宿主 JNI，不算债务；该层宿主 `functions->FindClass` 为 **0**。原 C1/C2 已按此更正并完成（R7）。

### 3.1 C13 能力迁移映射（VmViewHost 的 40 条按归属分组）

| 能力组 | 方法（示例） | 新归属 |
| --- | --- | --- |
| 测量/绘制/动画 | `measureHost`、`invalidate`、`requestLayout`、`startAnimation`/`clearAnimation`/`getAnimation` | guest `View.java` + 自绘管线（场景协议），不经宿主 |
| 触摸/按键 | `dispatchTouchEvent`、`dispatchKeyEvent`、`dispatchGenericMotionEvent` | guest `View.java` 组合逻辑；宿主只送事件 |
| 视图状态 | `setEnabled`、`setSelected`/`isSelected`、`setActivated`/`isActivated`、`setRotation`/`getRotation`、`performClick`/`performLongClick`、`setClickableListener`/`setLongClickableListener` | guest `View.java` 状态字段与回调（§9.1） |
| 背景 | `setBackground`/`getBackground`、`setBackgroundResource` | guest `Drawable` + Canvas；资源 id 由 guest `Resources` 解析（能力面在 `VmContext`） |
| 无障碍/描述 | `setContentDescription`/`getContentDescription`、`setImportantForAccessibility`/`get`、`setAccessibilityLiveRegion`/`get` | guest 状态 + 场景导出（已有 `kPropContentDescription`） |
| 消息 | `post`、`removeCallbacks` | guest Handler/Looper |
| 焦点/窗口 | `requestFocus`、`clearFocus`、`isFocused`、`hasWindowFocus`、`getRootWindowInsets`、`requestApplyInsets`、`setOnApplyWindowInsetsListener`、`setFitsSystemWindows`/`getFitsSystemWindows` | `VmContext`（窗口上下文），not 宿主 View |

**不可删、只能迁**：`VmViewHost`/`VmHostView`（facade owner）、`core/guest_metrics.h`（读宿主值，非字段解析）、`Canvas`（迁 owner 到 runtime DEX）、宿主助手类（只清 C++ 业务路径上的 `FindClass`）。

## 4. 一次性执行顺序

1. ~~C14~~ 已完成（R9）：facade 与绑定就位；尚未被 `Context`/`Resources` 调用，等 C13 一并接。
2. C13：先把 `View.java` 的 37 处 `VmViewHost.*` 调用换到 guest 实现 / `VmContext`，再删两个 facade 与 C++ 绑定（含 `g_guest_host_views`）。
2. ~~C1/C2~~ 已完成（R7）：业务路径零宿主 `FindClass`，只在 `JNI_OnLoad` 解析。
3. C4：导出改 guest getter。
4. C3：先删 `VGGenerateLayoutParams` 的 `width/height/leftMargin` 解析，再按 getter 分批清 193 处。
5. C6：`ViewGroup.java` 落地递归 draw 后，删 measure/layout/draw intrinsic，改显式失败。
6. C7/C8：公开类 `MakeClass` 与 manifest 逐条迁出或改反射。
7. C9：桩分「安全 no-op / 必须显式失败」两类，分批改。
8. 每清一类跑一次 §5 验收。

## 5. 验收（仓库根执行，括号为当前值）

~~~powershell
(Select-String -Path 'app/src/main/cpp/core/framework_view.cc' -Pattern 'FindInstanceField|GetIField|SetIField|GetFField|SetFField|GetRefField|SetRefField' -AllMatches).Count   # 193 -> 0
(Select-String -Path 'app/src/main/cpp/bridge/ui_bridge_protocol.cc' -Pattern 'ViewRef(|ViewI(|ViewF(' -AllMatches).Count                                              # 105 -> 0
(Select-String -Path 'app/src/main/cpp/core/framework_inflate.cc' -Pattern 'mTextSize|mTextColor' -AllMatches).Count                                                    # 3 -> 0
(Select-String -Path 'app/src/main/cpp/contract/host_jni/runtime_contract.cpp' -Pattern 'functions->FindClass' -AllMatches).Count                                       # 4（全在 JNI_OnLoad，R7 后）
(Select-String -Path 'app/src/main/cpp/framework/render.cc' -Pattern 'AddIntrinsic((view|view_group|linear_layout), "(measure|onMeasure|layout|onLayout|draw|onDraw|dispatchDraw)"' -AllMatches).Count   # 9 -> 0
(Select-String -Path 'app/src/main/cpp/core/framework_builtins.cc' -Pattern 'MakeClass(linker, &all, "Landroid/' -AllMatches).Count                                     # 53 -> 0
(Select-String -Path 'app/src/main/cpp/core/builtin_classes.def' -Pattern 'DEXVM_FRAMEWORK_BUILTIN_CLASS').Count                                                        # 70 -> 结论清单
(Select-String -Path 'app/src/main/cpp/core/api_stubs.inc' -Pattern 'DEXVM_STUB').Count                                                                                # 2302 -> 分类表
(Select-String -Path 'app/src/main/cpp/contract/host_jni/runtime_contract.cpp' -Pattern 'widget/TextView' -AllMatches).Count                                           # 0（R5 后）
.\gradlew.bat :app:assembleDebug --console=plain
~~~

完成定义：上列数字达标 + §13.1–§13.5 门禁通过 + 设备冷启动 5 轮无 abort + `dump_ui` 与基线一致。


## 9. 渲染对齐引出的新增项（2026-12-14）

- 已完成（纯宿主侧实现，未触及锁定项）：把 `kPropGravity` 写到物化 `TextView`、工具栏两行改为 20sp/16sp 并按墨迹中心定位、导航与溢出图标按 AOSP `MaterialToolbar` 口径 + 直装实测墨迹占比重绘、模态手势不再下发原始触摸、`PopupWindow` 按锚点落位。逐项数据见 `docs/view-seam-remediation.md` 附录 K。
- ~~N1（`runtime-lib`）：`TextView` 补 AOSP allCaps 变换语义~~ **已完成（2026-12-14）**：`TextView` 新增 `setAllCaps/getAllCaps` 与显示文本变换，`Button` 构造默认 `true`，inflate 支持 `android:textAllCaps`；同页截图按钮文字包围盒与直装一致。实施与数据见合规清单 §10.3。
- ~~N2（协议）：图标 tint 进场景帧~~ **已完成（2026-12-14）**：`kPropIconTint`（id 94，注意与 `kPropViewInputType` 的 84 撞号事故）+ 节点 `icon_tint`，full/patch 两条编码、C++ 与 Java 解码同步，`kSceneProtocolVersion` 8→9、Java `VERSION` 同步；宿主改由帧内值驱动。数据见合规清单 §10.5。
- ~~N3（宿主呈现）：抽屉开合掉帧~~ **已核实为非缺陷（2026-12-14）**：宿主埋点实测 `setScene` 平均 6–7ms（解码 ~0、同步 6–7），`dispatchDraw` 间隔最小 16ms（60Hz），无 >12ms 慢帧；guest 帧循环 16–17ms。录屏中的 33ms 间隔属采集侧节奏，宿主帧生产正常。


## 6. 已定决策

- **D1 `TextView` 走通用反射。** 不自建 guest 类、不写专用拒绝项或桥接特例。类解析顺序是「先 runtime-lib，再反射补剩余类」（`class_linker.cc:491-497`）。代价：文本语义与渲染回调由宿主执行，空文本节点量出 0 高。
- **D2 宿主 View facade 删除，改自绘 + `VmContext`。** `VmViewHost`（40 native、37 调用点）与 `VmHostView`（4 native、0 调用点）都删除；测量/绘制/触摸/状态/背景/无障碍回 guest 自绘或自管，窗口类能力落新增的 `VmContext`。改的是基准 §9.2/§9.3/§9.4，**必须先有 §16 记录**，草案见 §6.1。
- **D3 资源 id 参数归上下文层。** id 由 guest Context/Resources 解析后再跨 seam；同类 API 只在 `kStringResourceArgs` 登记一行，不写 widget 分支。

### 6.1 §16 修订记录草案 HOST-1（宿主 View facade → 自绘 + VmContext）

- 要改变的 LOCKED 决策：§9.2（`VmViewHost` 定位）、§9.3（`VmHostView` 定位）、§9.4 已收敛项。
- 无法在当前架构下维持的证据：`VmViewHost` 40 条 static native、`View.java` 37 处调用，全部指向宿主 View 能力；`VmHostView` 4 条 static native、调用点 **0**；两套 facade 的实现（`core/builtins_vm_view_host.cc`、`runtime_contract.cpp:2789-2935`）都围绕宿主 handle，与「自绘、方便移植升级」冲突。
- 新 owner：runtime-lib `android.content.VmContext`（static native，经 `BindVmContextMethods` 按描述符 + 完整签名绑定）；绘制/测量/触摸/视图状态/背景/无障碍回 Guest Java；窗口类能力进 `VmContext`。
- handle / GC / JNI / 线程 / 异常影响：删除 `g_guest_host_views`（4 处引用）；宿主 handle 只保留 bridge 对象的 `__hostHandle`；JNI 调用面缩到 `VmContext`；异常维持显式抛（§1.10）；carrier attach 语义不变（附录 I）。
- 迁移与回滚：C14（加 facade + 绑定）→ C13a（`View.java` 37 处替换）→ C13b（删 facade 与 C++ 绑定）；三步独立提交；回滚保留旧 facade 于开关后。
- 双 ABI 与 binding 验收：arm64-v8a / x86_64 构建通过；DEX native 数 = 绑定表数；§13.1–§13.5 门禁；设备冷启动 5 轮无 abort。

## 7. 待你定

1. `core/guest_metrics.h` 是否视为 §1.4（复制公开状态机），需 §16 记录。

## 8. 红线（不得新增）

1. 公开类 `MakeClass` 注册（§1.7）。
2. 按字段名/偏移访问公开类（§1.5、§6.3）。
3. `handle == 0` 的静默空操作或「返回空对象」兜底（§1.10、§12 第 10 条）。
4. 会改语义的默认返回桩（§12 第 10 条）。
5. fiber 栈上 `AttachCurrentThread`（ART 栈界校验会 abort）。

## 附录

- 证据：`docs/view-seam-remediation.md` 附录 I（栈界 abort）、附录 J（JNI 无效引用）。
- 验证记录：本轮曾误覆盖 `android/content/VmContext.java`（写入返回 `created=false` 未及时识别），已用 `git show HEAD:` 取回原文并与新 native 面合并，构建恢复通过。
- 验证记录：构建与 NDK 校验通过；冷启动 6 轮无 `FindStackTop` / `invalid JNI transition frame` abort（2 轮 `node_count=32`/`text=19`，其余 `guest UI is not ready`）；inflate 的 `HostClassResolver` abort 仍在（属 C1 范围）。

| 版本 | 变更 |
| --- | --- |
| v1–v4 | 条款映射、量化、清除清单、复核修正 |
| v5 | 去掉分期，压成一次性重构 |
| v6 | TextView 决策定案，C6 与执行顺序同步 |
| v8 | D2 改为宿主 View facade 删除 + 自绘 + `VmContext`；新增 C13/C14、§3.1 能力映射、§6.1 §16 草案 |
| v9 | 两个 facade 改名（`git mv` 保留历史）：`VmHostContext` → `VmContext`、`VmHostResources` → `VmResources`。类注释与本文档区分两组来源：**① VM 提供**——`getResources`/`dataDir`/`subdir`（纯 guest Java），以及 `resolveString`/`resolveDimension`/`themeColorAttribute`（native，但值来自 VM 自己解析的 APK 资源表，不经宿主 ART）；**② 宿主提供**——`density`/`scaledDensity`/`densityDpi`（只有宿主知道：宿主 display 密度）。同步面：`BindVmContextMethods`、`Landroid/content/VmContext;`、`Landroid/content/res/VmResources;`（`framework_builtins.cc` 两处 `MakeClass`） |
| v10 | 命名去 Host（第一步）：先把 `VmHost*` 门面统一成 `Vm*`（`VmContext`/`VmResources` 等 13 类），C++ 描述符、intrinsic 名与 `builtin_classes.def` 同步；顺带修掉重复类 `VmHostWindowInsets`/`VmWindowInsets`（六个 native 相同、只有旧名被绑定）。纯宿主门面按来源区分见 v11 |
| v11 | 命名口径定稿（基准 `LOCKED v1.8`）：VM 提供与混合能力用 `Vm*`，纯宿主能力用 `VmHost*`。7 个纯宿主门面改回 `VmHost*`（`VmHostFonts`/`VmHostSkiaPath`/`VmHostSensors`/`VmHostNotifications`/`VmHostToast`/`VmHostActivity`/`VmHostWindowInsets`，`target-app` 探针同步）；执行机门面去 Host（`VmThread`/`VmMonitor`/`VmPark`/`VmFile`） |
| v12 | 删 `VmHostView` 全链（Java 类 / builtins 分支 / seams 结构 / 绑定 / 4 实现 / `JNI_OnLoad` 安装，REV-1.10）；修 inflate abort（`HostLocalFrameScope` 于 `HostClassResolverStringCall`）；设备恢复可运行：`session: live`、32 节点、触摸 handled |
| v7 | 结构重排：已落地 R1–R5 独立成节、待清除 C1–C11、决策拆为 D1–D3 与 §7 待定、红线独立成节、补验收命令与验证记录 |
