package android.widget;

import android.view.View;

/**
 * 宿主/引擎弹层缝：PopupMenu.show/dismiss 通知 VM 登记或摘除浮层菜单。
 *
 * <p>命名按 §1.1 的「纯宿主能力 → VmHost*」档。VM 侧把锚点视图与菜单项文本
 * 交给宿主，由宿主物化真弹层菜单（含外点关闭回灌）。
 */
public final class VmHostPopupMenu {

    private VmHostPopupMenu() {
    }

    /** 登记浮层菜单：{@code items} 为按显示顺序排列的菜单项文本。 */
    public static native void showMenu(Object popup, View anchor, String[] items);

    /** 摘除该浮层菜单。 */
    public static native void dismissMenu(Object popup);
}
