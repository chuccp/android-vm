# 核心宿主 Seam 与内置 Button 验证

宿主壳直接提供窄 `Vm*Host` seam，不再维护独立 `host-view-lib` 或
`host-view-pack` 模块。Guest View/Button 的类与对象生命周期由 VM 管理；
宿主只负责真实 Android View 物化、Surface、输入和平台服务。

## 模块边界

| 模块 | 职责 |
| --- | --- |
| `app` | 宿主壳、窄 `Vm*Host` seam 和真实 Android UI 桥 |
| `target-app` | Guest 应用，仅使用标准 Android View/Widget |
| `runtime-lib` | Guest boot classpath 的 Android 兼容接口与 VM facade |

完整分层见
[`vm-host-seam-architecture.md`](vm-host-seam-architecture.md)。

## 验证结果

```text
package=com.dexvm.host
class=android.widget.Button
role=button
text=Android Button
clicked=Clicked 2
```

Button 对象、点击监听器和状态更新均在 Guest VM 内执行。宿主只提供必要的
真实 View 物化、Surface 和平台服务 seam。
