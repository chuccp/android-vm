package android.view;

/**
 * Guest 侧 android.view.FocusFinder（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class FocusFinder {

    public FocusFinder() {
    }

    public static android.view.FocusFinder getInstance() {
        return null;
    }

    public android.view.View findNextFocus(android.view.ViewGroup a0, android.view.View a1, int a2) {
        return null;
    }

    public android.view.View findNextFocusFromRect(android.view.ViewGroup a0, android.graphics.Rect a1, int a2) {
        return null;
    }

    public android.view.View findNextKeyboardNavigationCluster(android.view.View a0, android.view.View a1, int a2) {
        return null;
    }

    public android.view.View findNearestTouchable(android.view.ViewGroup a0, int a1, int a2, int a3, int[] a4) {
        return null;
    }
}
