package android.app;

import android.view.View;

/**
 * 宿主/引擎窗口缝：Dialog.show/dismiss 通知 VM 登记或摘除窗口根。
 *
 * <p>命名按 §1.1 的「纯宿主能力 → VmHost*」档。VM 侧实现把内容树作为独立窗口根
 * 收进 UI 桥快照（kPropWindowDim），宿主据此加遮罩并叠加绘制。
 */
public final class VmHostDialog {

    private VmHostDialog() {
    }

    /**
     * 登记一次弹窗：{@code width/height} 取 Window.setLayout 的意图
     * （MATCH_PARENT=-1 / WRAP_CONTENT=-2 / px），{@code gravity} 取
     * Window.setGravity，{@code dim} 为遮罩浓度 0..0.9。
     */
    public static native void show(Object dialog, View content, int width, int height,
                                   int gravity, float dim, boolean cancelable);

    /** 摘除该弹窗登记的窗口根。 */
    public static native void dismiss(Object dialog);

    /**
     * 窗口显示后属性变更（AOSP WindowManager.updateViewLayout 语义）：
     * 应用常先 show 再在 onStart 里调整 WindowManager.LayoutParams，窗口根需要
     * 按新尺寸/gravity 重新 measure/layout。按 Window 实例定位已登记窗口，
     * 窗口未登记（show 之前）时忽略。
     */
    public static native void updateWindow(Object window, int width, int height, int gravity,
                                           float dim);
}
