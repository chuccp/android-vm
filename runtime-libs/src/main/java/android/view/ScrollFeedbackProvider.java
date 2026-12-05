package android.view;

/** Haptic feedback sink for scroll and snap boundaries. */
public interface ScrollFeedbackProvider {
    static ScrollFeedbackProvider createProvider(View view) {
        return new PlatformScrollFeedbackProvider(view);
    }
    void onScrollLimit(int axis, int direction, int type, boolean isMoved);
    void onScrollProgress(int axis, int direction, int type, int delta);
    void onSnapToItem(int axis, int direction, int type);
}

final class PlatformScrollFeedbackProvider implements ScrollFeedbackProvider {
    private final View view;

    PlatformScrollFeedbackProvider(View view) {
        if (view == null) throw new NullPointerException("view");
        this.view = view;
    }

    @Override public void onScrollLimit(int axis, int direction, int type, boolean isMoved) {
        if (!isMoved) return;
        view.performHapticFeedback(HapticFeedbackConstants.SEGMENT_FREQUENT_TICK);
    }

    @Override public void onScrollProgress(int axis, int direction, int type, int delta) {
        if (delta != 0) view.performHapticFeedback(HapticFeedbackConstants.SEGMENT_TICK);
    }

    @Override public void onSnapToItem(int axis, int direction, int type) {
        view.performHapticFeedback(HapticFeedbackConstants.CONFIRM);
    }
}
