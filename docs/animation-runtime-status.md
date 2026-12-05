# Guest Animation Runtime Status

更新时间：2026-12-05

## 已实现

| API | 当前行为 |
| --- | --- |
| `ValueAnimator` | Guest 主 Looper 每 16ms 推进；支持 `ofFloat/ofInt`、时长、插值器、更新监听、Animator 监听、开始延迟、有限/无限重复、RESTART/REVERSE、cancel/end |
| `ObjectAnimator` | 复用 `ValueAnimator`；支持常见 View 属性 `alpha`、translation、scale、rotation、x/y/z |
| `ViewPropertyAnimator` | 链式目标值在 start 时读取起始值，逐帧插值；支持 duration、delay、interpolator、listener、start/end action、cancel |
| `StateListAnimator` | 保存状态集合，按注册顺序选择首个匹配项，取消旧动画并启动目标 Animator |
| `AnimatorSet` | 支持 together/sequentially、子 Animator 统一 target、cancel/end 和完成监听 |
| `PropertyValuesHolder` | 支持多段 float 插值，并可通过 `ObjectAnimator.ofPropertyValuesHolder` 同时驱动多个 View 属性 |
| `Keyframe` / ARGB | 支持浮点关键帧、`ValueAnimator.ofArgb`，并可与 `AnimatorSet` 并行执行 |
| `AnimatorInflater` | 支持 AXML `<animator>`、`<objectAnimator>`、`<set>`、PropertyValuesHolder 和目标属性解析 |
| Tween `Animation` | 支持 XML/Java Alpha、Translate、Scale、Rotate、AnimationSet、listener、duration、delay 和 repeat |
| `AnimationUtils` / LayoutAnimation | 支持常见资源加载、`makeInAnimation`、`LayoutAnimationController` 和 `LayoutTransition` |
| `AnimationDrawable` | 支持 Java/XML 帧表、单次/循环播放和定时推进 |
| View getters/transform bridge | translation、scale、rotation、elevation、translationZ 均可回写宿主真实 View |
| 自绘加载控件 | `DotsView` + 无限 `ValueAnimator`，两个 `LoadingIndicatorView` 实例通过 UI Bridge 连续出帧 |

设备回归：`tools/imported_apk_tests.sh`

## 仍存在的缺口

| 缺口 | 影响 |
| --- | --- |
| XML interpolator / path | 任意自定义 interpolator 与 PathMotion 尚未完整覆盖 |
| `Animator` 高级编排 | 复杂多节点依赖、time scale 和 seek 语义仍不完整 |
| `ValueAnimator.ofObject` | 通用对象 TypeEvaluator 仍未完整接线 |
| 路径动画、`PathMeasure` 动画 | 绘制与路径测量仍有近似面，未做完整 Path 几何桥 |
| `ObjectAnimator` 非 View 目标 | 目前只对常见 View 属性做真实写入，普通对象的 property setter/reflection 尚未接线 |

当前高优先级建议：补 XML interpolator、`ofObject`、完整 Path/PathMeasure，以及多个独立
Animator 之间的复杂编排语义。
