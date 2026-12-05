package android.view;

import android.graphics.Rect;

/** Window bounds, insets, and current display density. */
public final class WindowMetrics {
    private final Rect bounds;
    private final WindowInsets insets;
    private final float density;

    public WindowMetrics(Rect bounds, WindowInsets insets) {
        this(bounds, insets, 1f);
    }

    public WindowMetrics(Rect bounds, WindowInsets insets, float density) {
        this.bounds = bounds == null ? new Rect() : new Rect(bounds);
        this.insets = insets;
        this.density = density;
    }

    public Rect getBounds() { return new Rect(bounds); }
    public WindowInsets getWindowInsets() { return insets; }
    public float getDensity() { return density; }
    @Override public String toString() {
        return "WindowMetrics{bounds=" + bounds + ", insets=" + insets
                + ", density=" + density + '}';
    }
}
