package android.view;

/**
 * Guest 侧 android.view.WindowMetrics（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class WindowMetrics {

    public WindowMetrics() {
    }

    public WindowMetrics(android.graphics.Rect a0, android.view.WindowInsets a1) {
    }

    public WindowMetrics(android.graphics.Rect a0, android.view.WindowInsets a1, float a2) {
    }

    public android.graphics.Rect getBounds() {
        return null;
    }

    public android.view.WindowInsets getWindowInsets() {
        return null;
    }

    public float getDensity() {
        return 0.0f;
    }

    public java.lang.String toString() {
        return null;
    }
}
