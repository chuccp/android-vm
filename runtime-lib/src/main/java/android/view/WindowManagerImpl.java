package android.view;

/** Minimal WindowManager implementation (VM single-window bridge surface). */
public class WindowManagerImpl implements WindowManager {
    public WindowManagerImpl() {
    }

    @Override
    public Display getDefaultDisplay() {
        return new Display(540, 960);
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
