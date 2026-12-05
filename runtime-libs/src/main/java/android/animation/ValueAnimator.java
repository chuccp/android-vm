package android.animation;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.util.ArrayList;

/**
 * Guest-side value animation driven by the main Looper.
 *
 * This keeps the AOSP public surface used by guest apps while the VM owns the
 * frame pacing. Infinite animations are stopped by cancel()/end(), or by the
 * owner when its view is detached.
 */
public class ValueAnimator extends Animator {
    public static final int RESTART = 1;
    public static final int REVERSE = 2;
    public static final int INFINITE = -1;

    private static final long FRAME_DELAY_MS = 16L;

    public interface AnimatorUpdateListener {
        void onAnimationUpdate(ValueAnimator animation);
    }

    public interface TypeEvaluator<T> {
        T evaluate(float fraction, T startValue, T endValue);
    }

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final ArrayList<AnimatorUpdateListener> mUpdateListeners =
            new ArrayList<AnimatorUpdateListener>();
    private final ArrayList<AnimatorListener> mListeners =
            new ArrayList<AnimatorListener>();
    private final Runnable mPulse = new Runnable() {
        @Override
        public void run() {
            pulse();
        }
    };

    private float[] mValues;
    private Object mAnimatedValue;
    private long mDuration = 300L;
    private long mStartDelay;
    private long mStartTime;
    private TimeInterpolator mInterpolator;
    private int mRepeatCount;
    private int mRepeatMode = RESTART;
    private int mLastRepeatCycle = -1;
    private float mAnimatedFraction;
    private boolean mRunning;
    private boolean mStarted;

    public ValueAnimator() {
    }

    public static ValueAnimator ofFloat(float... values) {
        ValueAnimator a = new ValueAnimator();
        a.setValues(values);
        return a;
    }

    public static ValueAnimator ofInt(int... values) {
        ValueAnimator a = new ValueAnimator();
        if (values == null) {
            a.setValues();
        } else {
            float[] converted = new float[values.length];
            for (int i = 0; i < values.length; i++) {
                converted[i] = values[i];
            }
            a.setValues(converted);
        }
        return a;
    }

    public static ValueAnimator ofObject(TypeEvaluator evaluator, Object... values) {
        return new ValueAnimator();
    }

    public void setValues(float... values) {
        mValues = values;
    }

    public float[] getValues() {
        return mValues;
    }

    public Object getAnimatedValue() {
        return mAnimatedValue;
    }

    public Object getAnimatedValue(int index) {
        return mAnimatedValue;
    }

    @Override
    public ValueAnimator setDuration(long duration) {
        mDuration = Math.max(1L, duration);
        return this;
    }

    @Override
    public long getDuration() {
        return mDuration;
    }

    @Override
    public void setInterpolator(TimeInterpolator value) {
        mInterpolator = value;
    }

    @Override
    public TimeInterpolator getInterpolator() {
        return mInterpolator;
    }

    public void setCurrentFraction(float fraction) {
        applyFraction(fraction, false);
    }

    public float getAnimatedFraction() {
        return mAnimatedFraction;
    }

    public void addUpdateListener(AnimatorUpdateListener listener) {
        if (listener != null && !mUpdateListeners.contains(listener)) {
            mUpdateListeners.add(listener);
        }
    }

    public void removeUpdateListener(AnimatorUpdateListener listener) {
        mUpdateListeners.remove(listener);
    }

    public void removeAllUpdateListeners() {
        mUpdateListeners.clear();
    }

    @Override
    public void setStartDelay(long startDelay) {
        mStartDelay = Math.max(0L, startDelay);
    }

    @Override
    public long getStartDelay() {
        return mStartDelay;
    }

    public void setRepeatCount(int value) {
        mRepeatCount = value < 0 ? INFINITE : value;
    }

    public int getRepeatCount() {
        return mRepeatCount;
    }

    public void setRepeatMode(int value) {
        mRepeatMode = value == REVERSE ? REVERSE : RESTART;
    }

    public int getRepeatMode() {
        return mRepeatMode;
    }

    public static void setFrameDelay(long frameDelay) {
        // Frame pacing is owned by the VM main Looper.
    }

    @Override
    public void addListener(AnimatorListener listener) {
        if (listener != null && !mListeners.contains(listener)) {
            mListeners.add(listener);
        }
    }

    @Override
    public void removeListener(AnimatorListener listener) {
        mListeners.remove(listener);
    }

    @Override
    public ArrayList<AnimatorListener> getListeners() {
        return new ArrayList<AnimatorListener>(mListeners);
    }

    @Override
    public void start() {
        if (mRunning) {
            return;
        }
        mRunning = true;
        mStarted = true;
        mLastRepeatCycle = -1;
        mStartTime = SystemClock.uptimeMillis() + mStartDelay;
        notifyStart();
        mHandler.post(mPulse);
    }

    @Override
    public void cancel() {
        if (!mRunning && !mStarted) {
            return;
        }
        boolean wasRunning = mRunning;
        mRunning = false;
        mStarted = false;
        mHandler.removeCallbacks(mPulse);
        if (wasRunning) {
            notifyCancel();
        }
        notifyEnd();
    }

    @Override
    public void end() {
        if (!mStarted) {
            return;
        }
        applyFraction(1f, false);
        mRunning = false;
        mStarted = false;
        mHandler.removeCallbacks(mPulse);
        notifyEnd();
    }

    @Override
    public boolean isRunning() {
        return mRunning;
    }

    @Override
    public boolean isStarted() {
        return mStarted;
    }

    private void pulse() {
        if (!mRunning) {
            return;
        }
        long now = SystemClock.uptimeMillis();
        if (now < mStartTime) {
            mHandler.postDelayed(mPulse, Math.max(1L, mStartTime - now));
            return;
        }

        long elapsed = now - mStartTime;
        long boundedDuration = Math.max(1L, mDuration);
        int cycle = (int) (elapsed / boundedDuration);
        long cycleElapsed = elapsed % boundedDuration;
        float fraction = cycleElapsed / (float) boundedDuration;

        if (cycle > mRepeatCount && mRepeatCount != INFINITE) {
            applyFraction(1f, true);
            mRunning = false;
            mStarted = false;
            notifyEnd();
            return;
        }

        if (cycle > 0 && cycle != mLastRepeatCycle) {
            mLastRepeatCycle = cycle;
            notifyRepeat();
        }
        if (mRepeatMode == REVERSE && (cycle & 1) == 1) {
            fraction = 1f - fraction;
        }
        applyFraction(fraction, true);
        if (mRunning) {
            mHandler.postDelayed(mPulse, FRAME_DELAY_MS);
        }
    }

    private void applyFraction(float rawFraction, boolean notifyUpdates) {
        float fraction = Math.max(0f, Math.min(1f, rawFraction));
        if (mInterpolator != null) {
            fraction = mInterpolator.getInterpolation(fraction);
        }
        mAnimatedFraction = fraction;
        mAnimatedValue = valueAt(fraction);
        if (notifyUpdates) {
            ArrayList<AnimatorUpdateListener> listeners =
                    new ArrayList<AnimatorUpdateListener>(mUpdateListeners);
            for (int i = 0; i < listeners.size(); i++) {
                listeners.get(i).onAnimationUpdate(this);
            }
        }
    }

    private Object valueAt(float fraction) {
        if (mValues == null || mValues.length == 0) {
            return fraction;
        }
        if (mValues.length == 1) {
            return mValues[0];
        }
        float scaled = fraction * (mValues.length - 1);
        int index = (int) scaled;
        if (index >= mValues.length - 1) {
            return mValues[mValues.length - 1];
        }
        float local = scaled - index;
        return mValues[index] + (mValues[index + 1] - mValues[index]) * local;
    }

    private void notifyStart() {
        ArrayList<AnimatorListener> listeners = new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationStart(this);
        }
    }

    private void notifyRepeat() {
        ArrayList<AnimatorListener> listeners = new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationRepeat(this);
        }
    }

    private void notifyCancel() {
        ArrayList<AnimatorListener> listeners = new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationCancel(this);
        }
    }

    private void notifyEnd() {
        ArrayList<AnimatorListener> listeners = new ArrayList<AnimatorListener>(mListeners);
        for (int i = 0; i < listeners.size(); i++) {
            listeners.get(i).onAnimationEnd(this);
        }
    }
}
