package android.view;

import android.view.animation.Interpolator;

/** Window inset animation state and callback contracts. */
public final class WindowInsetsAnimation {
    public abstract static class Callback {
        public static final int SHOW = 1;
        public static final int HIDE = 2;
        public static final int DISPATCH_MODE_CONTINUE_ON_SUBTREE = 1;
        public static final int DISPATCH_MODE_STOP = 0;
        private final int dispatchMode;

        public Callback(int dispatchMode) {
            this.dispatchMode = dispatchMode;
        }
        public final int getDispatchMode() { return dispatchMode; }
        public WindowInsetsAnimation onStart(WindowInsetsAnimation animation,
                                             Bounds bounds) { return animation; }
        public abstract WindowInsets onProgress(WindowInsets insets,
                java.util.List<WindowInsetsAnimation> runningAnimations);
        public void onEnd(WindowInsetsAnimation animation) { }
        public void onPrepare(WindowInsetsAnimation animation) { }
    }

    public static final class Bounds {
        private final android.graphics.Insets lower;
        private final android.graphics.Insets upper;
        public Bounds(android.graphics.Insets lower, android.graphics.Insets upper) {
            this.lower = lower;
            this.upper = upper;
        }
        public android.graphics.Insets getLowerBound() { return lower; }
        public android.graphics.Insets getUpperBound() { return upper; }
    }

    private final int typeMask;
    private final Interpolator interpolator;
    private final long durationMillis;
    private float fraction;
    private float alpha;

    public WindowInsetsAnimation(int typeMask, Interpolator interpolator, long durationMillis) {
        this.typeMask = typeMask;
        this.interpolator = interpolator;
        this.durationMillis = durationMillis;
    }

    public int getTypeMask() { return typeMask; }
    public Interpolator getInterpolator() { return interpolator; }
    public long getDurationMillis() { return durationMillis; }
    public float getFraction() { return fraction; }
    public float getInterpolatedFraction() {
        return interpolator == null ? fraction : interpolator.getInterpolation(fraction);
    }
    public void setFraction(float fraction) { this.fraction = Math.max(0f, Math.min(1f, fraction)); }
    public float getAlpha() { return alpha; }
    public void setAlpha(float alpha) { this.alpha = Math.max(0f, Math.min(1f, alpha)); }
}
