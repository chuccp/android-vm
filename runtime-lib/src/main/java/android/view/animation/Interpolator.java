package android.view.animation;

import android.animation.TimeInterpolator;

/**
 * Guest 侧 android.view.animation.Interpolator（lib owner）。
 *
 * <p>AOSP 同形：视图动画的时间插值器接口，继承
 * {@link android.animation.TimeInterpolator}，不新增方法面。
 *
 * <p>该类是 framework 接口而非实现：匿名内部类
 * （如 ViewDragHelper$1、RecyclerView$3）实现的正是它，缺定义会让宿主类链上
 * 的匿名子类在 DefineClass 阶段直接失败。
 */
public interface Interpolator extends TimeInterpolator {
}
