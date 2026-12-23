package android.view.animation;

import android.content.Context;
import android.os.SystemClock;
import android.view.View;
import android.view.Choreographer;

/**
 * Guest tween animation with a main-Looper frame pump.
 */
public abstract class Animation {
    public interface AnimationListener {
        void onAnimationStart(Animation animation);
        void onAnimationEnd(Animation animation);
        void onAnimationRepeat(Animation animation);
    }

    public static final int ABSOLUTE = 0;
    public static final int RELATIVE_TO_SELF = 1;
    public static final int RELATIVE_TO_PARENT = 2;
    public static final int INFINITE = -1;
    public static final int RESTART = 1;
    public static final int REVERSE = 2;
    public static final int START_ON_FIRST_FRAME = -1;

    protected long mStartOffset;
    protected long mDuration = 300L;
    protected boolean mFillAfter;
    protected boolean mFillBefore = true;
    protected boolean mFillEnabled;
    protected int mRepeatCount;
    protected int mRepeatMode = RESTART;
    protected Interpolator mInterpolator;
    protected int mWidth;
    protected int mHeight;
    protected int mParentWidth;
    protected int mParentHeight;

    private Choreographer mChoreographer;
    private final Choreographer.FrameCallback mFrameCallback =
            new Choreographer.FrameCallback() {
        @Override
        public void doFrame(long frameTimeNanos) {
            pulse();
        }
    };
    private AnimationListener mListener;
    private View mView;
    private long mStartTime = -1L;
    private boolean mStarted;
    private boolean mEnded;
    private boolean mViewStartDispatched;
    private int mLastRepeat = -1;

    public Animation() {
    }

    public void reset() {
        if (mChoreographer != null) {
            mChoreographer.removeFrameCallback(mFrameCallback);
        }
        mView = null;
        mStartTime = -1L;
        mStarted = false;
        mEnded = false;
        mViewStartDispatched = false;
        mLastRepeat = -1;
    }

    public void cancel() {
        if (!mStarted) return;
        if (mChoreographer != null) {
            mChoreographer.removeFrameCallback(mFrameCallback);
        }
        mStarted = false;
        mEnded = true;
        if (mListener != null) mListener.onAnimationEnd(this);
    }

    public void start(View view) {
        reset();
        mView = view;
        mStarted = true;
        mStartTime = SystemClock.uptimeMillis() + mStartOffset;
        initialize(view.getWidth(), view.getHeight(),
                view.getParent() instanceof View ? ((View) view.getParent()).getWidth() : 0,
                view.getParent() instanceof View ? ((View) view.getParent()).getHeight() : 0);
        if (mListener != null) mListener.onAnimationStart(this);
        mChoreographer = Choreographer.getMainInstance();
        mChoreographer.postFrameCallback(mFrameCallback);
    }

    public long getStartOffset() {
        return mStartOffset;
    }

    public void setStartOffset(long startOffset) {
        mStartOffset = startOffset;
    }

    public long getDuration() {
        return mDuration;
    }

    public void setDuration(long durationMillis) {
        mDuration = Math.max(0L, durationMillis);
    }

    public long getStartTime() {
        return mStartTime;
    }

    public void setStartTime(long startTimeMillis) {
        mStartTime = startTimeMillis;
    }

    public void restrictDuration(long durationMillis) {
        if (mDuration > durationMillis) mDuration = durationMillis;
    }

    public void scaleCurrentDuration(float scale) {
        mDuration = (long) (mDuration * scale);
        mStartOffset = (long) (mStartOffset * scale);
    }

    public void setFillBefore(boolean fillBefore) {
        mFillBefore = fillBefore;
    }

    public void setFillAfter(boolean fillAfter) {
        mFillAfter = fillAfter;
    }

    public void setFillEnabled(boolean fillEnabled) {
        mFillEnabled = fillEnabled;
    }

    public void setRepeatMode(int repeatMode) {
        mRepeatMode = repeatMode;
    }

    public void setRepeatCount(int repeatCount) {
        mRepeatCount = repeatCount;
    }

    public boolean isFillEnabled() {
        return mFillEnabled;
    }

    public boolean isInitialized() {
        return mStarted;
    }

    public void initialize(int width, int height, int parentWidth, int parentHeight) {
        mWidth = width;
        mHeight = height;
        mParentWidth = parentWidth;
        mParentHeight = parentHeight;
    }

    public void setInterpolator(Interpolator i) {
        mInterpolator = i;
    }

    public void setInterpolator(Context context, int resID) {
        mInterpolator = AnimationUtils.loadInterpolator(context, resID);
    }

    public Interpolator getInterpolator() {
        return mInterpolator;
    }

    public void setAnimationListener(AnimationListener listener) {
        mListener = listener;
    }

    protected void applyTransformation(float interpolatedTime, Transformation t) {
    }

    protected void applyToView(View view, float interpolatedTime) {
        Transformation t = new Transformation();
        applyTransformation(interpolatedTime, t);
        view.setAlpha(t.getAlpha());
    }

    /** Applies this animation's interpolator and then its View transformation. */
    protected void applyFractionToView(View view, float fraction) {
        float value = Math.max(0f, Math.min(1f, fraction));
        if (mInterpolator != null) value = mInterpolator.getInterpolation(value);
        applyToView(view, value);
    }

    public boolean willChangeBounds() {
        return true;
    }

    public boolean willChangeTransformationMatrix() {
        return true;
    }

    public boolean hasStarted() {
        return mStarted;
    }

    public boolean hasEnded() {
        return mEnded;
    }

    private void pulse() {
        if (!mStarted || mView == null) return;
        long now = SystemClock.uptimeMillis();
        if (now < mStartTime) {
            mChoreographer.postFrameCallback(mFrameCallback);
            return;
        }
        if (!mViewStartDispatched) {
            mViewStartDispatched = true;
            mView.dispatchLegacyAnimationStart();
        }
        long elapsed = now - mStartTime;
        long duration = Math.max(1L, mDuration);
        int repeat = (int) (elapsed / duration);
        if (mRepeatCount != INFINITE && repeat > mRepeatCount) {
            applyToView(mView, mRepeatMode == REVERSE && (repeat & 1) == 1 ? 0f : 1f);
            mStarted = false;
            mEnded = true;
            View view = mView;
            if (view != null) view.dispatchLegacyAnimationEnd();
            if (mListener != null) mListener.onAnimationEnd(this);
            return;
        }
        if (repeat > 0 && repeat != mLastRepeat) {
            mLastRepeat = repeat;
            if (mListener != null) mListener.onAnimationRepeat(this);
        }
        float fraction = (elapsed % duration) / (float) duration;
        if (mRepeatMode == REVERSE && (repeat & 1) == 1) fraction = 1f - fraction;
        applyFractionToView(mView, fraction);
        mView.invalidate();
        mChoreographer.postFrameCallback(mFrameCallback);
    }

    public static class Transformation {
        protected float mAlpha = 1.0f;
        protected android.graphics.Matrix mMatrix = new android.graphics.Matrix();

        public Transformation() {
        }

        public void clear() {
            mAlpha = 1.0f;
            mMatrix = new android.graphics.Matrix();
        }

        public float getAlpha() {
            return mAlpha;
        }

        public void setAlpha(float alpha) {
            mAlpha = alpha;
        }

        public android.graphics.Matrix getMatrix() {
            return mMatrix;
        }

        public int getTransformationType() {
            return 0;
        }
    }
}
