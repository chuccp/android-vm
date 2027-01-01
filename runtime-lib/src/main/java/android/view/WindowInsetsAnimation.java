package android.view;

/**
 * Guest 侧 android.view.WindowInsetsAnimation（AOSP 公开面）。
 *
 * <p>AOSP 的 Bounds/Callback 都是静态嵌套类；Callback(int) 是应用（如 Compose）
 * 构造 WindowInsetsAnimation 回调的公开构造形态。
 */
public final class WindowInsetsAnimation {

    private final int mTypeMask;
    private final android.view.animation.Interpolator mInterpolator;
    private final long mDurationMillis;
    private float mFraction;
    private float mAlpha = 1.0f;

    public WindowInsetsAnimation() {
        this(0, null, 0L);
    }

    public WindowInsetsAnimation(int typeMask, android.view.animation.Interpolator interpolator,
                                 long durationMillis) {
        mTypeMask = typeMask;
        mInterpolator = interpolator;
        mDurationMillis = durationMillis;
    }

    public int getTypeMask() {
        return mTypeMask;
    }

    public float getFraction() {
        return mFraction;
    }

    public float getInterpolatedFraction() {
        if (mInterpolator != null) {
            return mInterpolator.getInterpolation(mFraction);
        }
        return mFraction;
    }

    public android.view.animation.Interpolator getInterpolator() {
        return mInterpolator;
    }

    public long getDurationMillis() {
        return mDurationMillis;
    }

    public void setFraction(float fraction) {
        mFraction = fraction;
    }

    public float getAlpha() {
        return mAlpha;
    }

    public void setAlpha(float alpha) {
        mAlpha = alpha;
    }

    public static final class Bounds {
        private final android.graphics.Insets mLowerBound;
        private final android.graphics.Insets mUpperBound;

        public Bounds() {
            this(android.graphics.Insets.NONE, android.graphics.Insets.NONE);
        }

        public Bounds(android.graphics.Insets lowerBound, android.graphics.Insets upperBound) {
            mLowerBound = lowerBound == null ? android.graphics.Insets.NONE : lowerBound;
            mUpperBound = upperBound == null ? android.graphics.Insets.NONE : upperBound;
        }

        public android.graphics.Insets getLowerBound() {
            return mLowerBound;
        }

        public android.graphics.Insets getUpperBound() {
            return mUpperBound;
        }

        public android.view.WindowInsetsAnimation.Bounds inset(android.graphics.Insets insets) {
            if (insets == null) return this;
            return new Bounds(
                    android.graphics.Insets.of(
                            mLowerBound.left - insets.left, mLowerBound.top - insets.top,
                            mLowerBound.right - insets.right, mLowerBound.bottom - insets.bottom),
                    android.graphics.Insets.of(
                            mUpperBound.left - insets.left, mUpperBound.top - insets.top,
                            mUpperBound.right - insets.right, mUpperBound.bottom - insets.bottom));
        }

        public java.lang.String toString() {
            return "Bounds{lower=" + mLowerBound + ", upper=" + mUpperBound + "}";
        }
    }

    public static class Callback {

        public static final int DISPATCH_MODE_CONTINUE_ON_SUBTREE = 1;
        public static final int DISPATCH_MODE_STOP = 0;

        private final int mDispatchMode;

        public Callback() {
            this(DISPATCH_MODE_CONTINUE_ON_SUBTREE);
        }

        public Callback(int dispatchMode) {
            mDispatchMode = dispatchMode;
        }

        public int getDispatchMode() {
            return mDispatchMode;
        }

        public void onPrepare(android.view.WindowInsetsAnimation animation) {
        }

        public android.view.WindowInsetsAnimation.Bounds onStart(
                android.view.WindowInsetsAnimation animation,
                android.view.WindowInsetsAnimation.Bounds bounds) {
            return bounds;
        }

        public android.view.WindowInsets onProgress(android.view.WindowInsets insets,
                                                    java.util.List<WindowInsetsAnimation> runningAnimations) {
            return insets;
        }

        public void onEnd(android.view.WindowInsetsAnimation animation) {
        }
    }
}
