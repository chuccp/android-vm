package android.widget;

import android.view.View;

/**
 * 宿主/引擎浮层缝：PopupWindow.showAtLocation/showAsDropDown 通知 VM 登记浮层。
 *
 * <p>命名按 §1.1 的「纯宿主能力 → VmHost*」档。VM 侧把内容树与位置/尺寸交给
 * 宿主，由宿主物化浮层卡片（含外点关闭回灌）。
 */
public final class VmHostPopupWindow {

    private VmHostPopupWindow() {
    }

    /** 登记浮层：x/y 为 guest 坐标，width/height 取 Window 布局意图（px 或 -1/-2）。 */
    public static native void showWindow(Object popup, View content, int x, int y,
                                         int width, int height);

    /** 摘除该浮层。 */
    public static native void dismissWindow(Object popup);
}
