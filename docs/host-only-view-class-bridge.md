# 宿主独有 View DEX 覆盖样例

该样例验证：View 只由宿主 `app` 定义，`runtime-libs` 与 `target-app` 均不定义
同名类；VM 从宿主 App APK 的 DEX 加载该类，并在 Guest VM 内完成对象、
measure、draw、触摸和点击监听器执行。

## 参与类

| 模块 | 类 | 作用 |
| --- | --- | --- |
| host-view-pack APK | `com.dexvm.host.external.HostOnlyProbeView` | 集成 Button 的 View，仅存在于独立 pack APK |
| host-view-lib | `com.dexvm.host.viewlib.HostClassSource` | 仅负责把 pack APK 物化为 VM 可读文件 |
| target-app | `com.coke.target.HostExternalClassProbe` | Guest 侧加载、构造并加入布局 |

## 流程

1. 宿主把自身 `getPackageCodePath()` 交给 VM。
2. VM 将宿主 APK 中 DEX 作为受控 boot overlay，排在 runtime.dex 之后。
3. `target-app` 使用 `Class.forName` 触发 VM ClassLinker 定义宿主独有类。
4. Guest 在 VM 堆中构造该 View，并加入 Guest 的 ViewGroup。
5. `onMeasure/onDraw/onTouchEvent` 和 target-app 的 `OnClickListener` 全部由 VM 执行。

## 期望结果

```text
linked:guest-vm:com.dexvm.host.external.HostOnlyProbeView:view=true:calls=1
```

## 边界

这不是把宿主 ART `Class`/`ArtMethod`/`View` 对象复制进 VM。导入的是宿主 App
自身 APK 中可执行、可校验的 DEX 类定义；View 对象和运行状态属于 Guest VM。
框架 boot class 仍不能从已加载 `Class` 反向提取，必须继续由 runtime-libs
或单独的 AOSP DEX 提供。
