package android.view;

/** Minimal WindowManager implementation (VM single-window bridge surface). */
public class WindowManagerImpl implements WindowManager {
    @Override
    public boolean hasWindowExtensionsEnabled() {
        return false;
    }
    public WindowManagerImpl() {
    }

    @Override
    public Display getDefaultDisplay() {
        return new Display(android.content.VmContext.widthPixels(),
                android.content.VmContext.heightPixels());
    }

    @Override
    public WindowMetrics getCurrentWindowMetrics() {
        Display d = getDefaultDisplay();
        return new WindowMetrics(new android.graphics.Rect(0, 0, d.getWidth(), d.getHeight()),
                new WindowInsets(), d.getResourcesDensity());
    }

    @Override
    public WindowMetrics getMaximumWindowMetrics() {
        return getCurrentWindowMetrics();
    }

    @Override
    public void addView(View view, ViewGroup.LayoutParams params) {
    }

    @Override
    public void updateViewLayout(View view, ViewGroup.LayoutParams params) {
    }

    @Override
    public void removeView(View view) {
    }

    @Override
    public void removeViewImmediate(View view) {
    }
}
