package android.view;

import android.graphics.Rect;

/**
 * Guest 侧 android.view.WindowMetrics（AOSP API 30 公开面）。
 *
 * <p>承载当前窗口的 bounds / insets / density。数据来自 VM 单窗口的
 * Display 度量，供应用做屏幕尺寸/边距计算。
 */
public final class WindowMetrics {
    private final Rect bounds;
    private final WindowInsets insets;
    private final float density;

    public WindowMetrics() {
        this(new Rect(), new WindowInsets(), 1.0f);
    }

    public WindowMetrics(android.graphics.Rect bounds, android.view.WindowInsets insets) {
        this(bounds, insets, 1.0f);
    }

    public WindowMetrics(android.graphics.Rect bounds, android.view.WindowInsets insets, float density) {
        this.bounds = bounds != null ? new Rect(bounds) : new Rect();
        this.insets = insets != null ? insets : new WindowInsets();
        this.density = density > 0.0f ? density : 1.0f;
    }

    public android.graphics.Rect getBounds() {
        return new Rect(bounds);
    }

    public android.view.WindowInsets getWindowInsets() {
        return insets;
    }

    public float getDensity() {
        return density;
    }

    public java.lang.String toString() {
        return "WindowMetrics{bounds=" + bounds + ", density=" + density + "}";
    }
}
