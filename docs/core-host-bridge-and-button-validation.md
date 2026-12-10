# 核心宿主桥接与内置 Button 验证

宿主侧只保留一个最小的桥接库 `host-view-lib`。该库不定义任何 View 或 Widget
语义，只负责向 VM 提供宿主类来源等核心桥接信息。

`host-view-pack` 是独立测试 APK，不定义自定义 View。它的 `ProbeActivity`
直接创建 Android 自带的 `android.widget.Button`，用于确认独立 APK 在 VM 内
可以完成 Activity 生命周期、View measure/layout/draw、点击回调和重绘。

## 模块边界

| 模块 | 职责 |
| --- | --- |
| `host-view-lib` | 唯一的宿主桥接库，仅提供核心类来源解析 |
| `host-view-pack` | 独立测试 APK，直接使用 Android `Button` |
| `target-app` | Guest 应用，仅使用标准 Android View/Widget |
| `runtime-libs` | Guest boot classpath 的 Android 兼容接口 |

## 验证结果

```text
package=com.dexvm.host.viewpack
class=android.widget.Button
role=button
text=Android Button
clicked=Clicked 2
```

Button 对象、点击监听器和状态更新均在 Guest VM 内执行。宿主只提供必要的
类来源、Surface 和平台服务桥接。
