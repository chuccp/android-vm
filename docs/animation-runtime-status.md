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
| XML PathInterpolator | 支持 controlX/Y 控制点和 `pathData`；覆盖 M/L/H/V/Q/T/C/S/A/Z 及相对命令 |
| `PathMotion` | 提供 `PathMotion` 与 `PatternPathMotion`，可在任意起终点之间生成曲线路径 |
| `AnimatorSet` 依赖图 | 支持 Builder `before/after/with`、多前驱依赖、总时长、`setCurrentPlayTime` 和 time scale |
| `TypeEvaluator/ofObject` | 提供 `TypeEvaluator`、Float/Int/ArgbEvaluator；`ValueAnimator.ofObject` 和 `ObjectAnimator.ofObject` 均执行真实插值 |
| 非 View ObjectAnimator | 通过 `setXxx(...)` setter 或 public field 反射写入普通对象，数值参数自动转换 |
| Path/PathMeasure | `Canvas.drawPath` 支持填充/描边；PathMeasure 支持 length、posTan、matrix、segment 和多 contour |
| Path 布尔运算 | `Path.op` 使用线段求交、边界分类和轮廓重建，支持 UNION/INTERSECT/DIFFERENCE/REVERSE_DIFFERENCE/XOR/REPLACE |
| `android.util.Property<T,V>` | 支持 `Property.of/ofInt/ofFloat/ofObject`、字符串 setter/public field 回退，以及 ObjectAnimator/PropertyValuesHolder 重载 |
| 宿主 Skia 对齐 | `Path.op` 和 `Canvas.drawPath` 优先经设备内 Skia worker；布尔结果由 Skia `Path.op` 生成，绘制由宿主 Canvas/Paint 实际光栅化 |

设备回归：`tools/imported_apk_tests.sh`

## 仍存在的缺口

| 缺口 | 影响 |
| --- | --- |
以上动画/路径能力当前没有已知 API 空壳。后续工作属于压力测试和性能优化，不阻塞功能使用。
