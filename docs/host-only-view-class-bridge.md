# 宿主独有 View 外部类样例

该样例验证：View 只由宿主 `app` 定义，`runtime-libs` 与 `target-app` 均不定义
同名类；Guest VM 通过类名字符串请求宿主 ART 构造 View 并执行自定义方法。

## 参与类

| 模块 | 类 | 作用 |
| --- | --- | --- |
| Host app | `com.dexvm.host.external.HostOnlyProbeView` | 真正的宿主 View 实现 |
| Host app | `com.dexvm.host.external.HostClassBridge` | 宿主 worker，执行反射构造和方法调用 |
| runtime-libs | `android.view.VmHostClass` | Guest 外部类请求的窄接口，不是 View |
| target-app | `com.coke.target.HostExternalClassProbe` | Guest 侧调用方，只持有类名字符串 |

## 流程

1. Guest 调用 `VmHostClass.probeHostViewClass(className)`。
2. C++ intrinsic 把类名放入 native 请求队列，在 Guest fiber 上等待结果。
3. 宿主 `dexvm-host-class` worker 从队列取出类名。
4. worker 用宿主 ClassLoader 找到类，校验它继承 `android.view.View`。
5. worker 构造宿主 View，并通过反射调用 `probeHostViewMethod()`。
6. 仅把字符串结果返回 Guest；View 和宿主对象不进入 VM 堆。

## 期望结果

```text
host-art:com.dexvm.host.external.HostOnlyProbeView:view=true:calls=1
```

## 边界

这不是把 ART `Class`/`ArtMethod`/`View` 对象复制进 VM。类结构和对象始终属于
宿主 ART，只有请求与结果跨边界。如果要求 Guest VM 自己解释执行该类，仍需提供
DEX 或 Guest 侧实现，不能从已加载的宿主 `Class` 反向提取方法体。
