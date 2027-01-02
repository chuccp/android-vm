package android.animation;

import android.os.SystemClock;
import android.view.Choreographer;

import java.util.ArrayList;

/**
 * Guest-side value animation driven by the main Choreographer frame loop.
 *
 * This keeps the AOSP public surface used by guest apps while the VM owns the
 * frame pacing. Infinite animations are stopped by cancel()/end(), or by the
 * owner when its view is detached.
 */
public class ValueAnimator extends Animator {
    public static final int RESTART = 1;
    public static final int REVERSE = 2;
    public static final int INFINITE = -1;
    // AOSP ValueAnimator：全局动画开关（areAnimatorsEnabled API 26 公开；
    // setAreAnimatorsEnabled 为 @hide，框架/应用经兼容包装调用）
    private static volatile boolean sAnimatorsEnabled = true;
    // AOSP 隐藏字段：部分兼容库会反射它设置全局动画时长倍率（0 表示立即完成）。
    private static volatile float sDurationScale = 1.0f;

    public static boolean areAnimatorsEnabled() {
        return sAnimatorsEnabled;
    }

    public static void setAreAnimatorsEnabled(boolean enabled) {
        sAnimatorsEnabled = enabled;
    }

    private static final int VALUE_FLOAT = 0;
    private static final int VALUE_ARGB = 1;
    private static final int VALUE_OBJECT = 2;
    private static final int VALUE_INT = 3;

    public interface AnimatorUpdateListener {
        void onAnimationUpdate(ValueAnimator animation);
    }

    private Choreographer mChoreographer;
    private final ArrayList<AnimatorUpdateListener> mUpdateListeners =
            new ArrayList<AnimatorUpdateListener>();
    private final ArrayList<AnimatorListener> mListeners =
            new ArrayList<AnimatorListener>();
    private final Choreographer.FrameCallback mFrameCallback =
            new Choreographer.FrameCallback() {
        @Override
        public void doFrame(long frameTimeNanos) {
            pulse();
        }
    };

    private float[] mFloatValues;
    private PropertyValuesHolder[] mHolderValues;
    private int[] mIntValues;
    private Object[] mObjectValues;
    private TypeEvaluator mEvaluator;

    /** AOSP ValueAnimator.setEvaluator：替换对象动画求值器。 */
    public void setEvaluator(TypeEvaluator evaluator) {
        mEvaluator = evaluator;
    }
    private int mValueMode = VALUE_FLOAT;
    private Object mAnimatedValue;
    private long mDuration = 300L;
    private long mStartDelay;
    private long mStartTime;
    private TimeInterpolator mInterpolator;
    private int mRepeatCount;
    private int mRepeatMode = RESTART;
    private int mLastRepeatCycle = -1;
    private float mAnimatedFraction;
    private float mTimeScale = 1f;
    private long mCurrentPlayTime;
    private boolean mRunning;
    private boolean mStarted;
    private int mDebugPulse;

    public ValueAnimator() {
    }

    public static ValueAnimator ofFloat(float... values) {
        ValueAnimator a = new ValueAnimator();
        a.mValueMode = VALUE_FLOAT;
        a.setValues(values);
        return a;
    }

    public static ValueAnimator ofInt(int... values) {
        ValueAnimator a = new ValueAnimator();
        a.mValueMode = VALUE_INT;
        a.mIntValues = values;
        return a;
    }

    public static ValueAnimator ofObject(TypeEvaluator evaluator, Object... values) {
        ValueAnimator a = new ValueAnimator();
        a.mValueMode = VALUE_OBJECT;
        a.mEvaluator = evaluator;
        a.mObjectValues = values;
        return a;
    }

    protected void configureObjectValues(TypeEvaluator evaluator, Object... values) {
        mValueMode = VALUE_OBJECT;
        mEvaluator = evaluator;
        mObjectValues = values;
    }

    public static ValueAnimator ofArgb(int... values) {
        ValueAnimator a = new ValueAnimator();
        a.mValueMode = VALUE_ARGB;
        a.mIntValues = values;
        return a;
    }

    /** 内部浮点动画值设置（不是 AOSP 公开签名，保留兼容已有调用）。 */
    public void setValues(float... values) {
        mValueMode = VALUE_FLOAT;
        mFloatValues = values;
        mHolderValues = values != null
                ? new PropertyValuesHolder[] { PropertyValuesHolder.ofFloat("", values) }
                : null;
    }

    public void setFloatValues(float... values) {
        setValues(values);
    }

    public void setIntValues(int... values) {
        mValueMode = VALUE_INT;
        mIntValues = values;
        mHolderValues = values != null
                ? new PropertyValuesHolder[] { PropertyValuesHolder.ofInt("", values) }
                : null;
    }

    /** AOSP 公开签名：ValueAnimator.setValues(PropertyValuesHolder...)。 */
    public void setValues(PropertyValuesHolder... values) {
        mHolderValues = values;
        if (values != null && values.length > 0 && values[0] != null) {
            mValueMode = VALUE_OBJECT;
        } else {
            mFloatValues = null;
            mIntValues = null;
            mObjectValues = null;
        }
    }

    /** AOSP 公开签名：返回 PropertyValuesHolder[]，不是 float[]。 */
    public PropertyValuesHolder[] getValues() {
        if (mHolderValues == null && mFloatValues != null) {
            mHolderValues = new PropertyValuesHolder[] {
                    PropertyValuesHolder.ofFloat("", mFloatValues) };
        }
        return mHolderValues;
    }

    public Object getAnimatedValue() {
        return mAnimatedValue;
    }

    public Object getAnimatedValue(int index) {
        return mAnimatedValue;
    }

    /** AOSP 公开签名：按属性名取当前动画值（ObjectAnimator/PropertyValuesHolder 使用）。 */
    public Object getAnimatedValue(String propertyName) {
        if (mHolderValues != null) {
            for (PropertyValuesHolder holder : mHolderValues) {
                if (holder != null && propertyName != null
                        && propertyName.equals(holder.getPropertyName())) {
                    Object value = holder.valueAtFraction(mAnimatedFraction);
                    if (value != null) return value;
                }
            }
        }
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
    public long getTotalDuration() {
        if (mRepeatCount == INFINITE) return -1;
        return mStartDelay + mDuration * (mRepeatCount + 1L);
    }

    @Override
    public void setCurrentPlayTime(long playTime) {
        mCurrentPlayTime = Math.max(0L, playTime);
        long active = Math.max(0L, mCurrentPlayTime - mStartDelay);
        long total = mDuration * (mRepeatCount == INFINITE
                ? 1L : Math.max(1L, mRepeatCount + 1L));
        if (mRepeatCount != INFINITE && active >= total) {
            applyFraction(1f, true);
        } else {
            long cycle = active / Math.max(1L, mDuration);
            float fraction = (active % Math.max(1L, mDuration)) / (float) mDuration;
            if (mRepeatMode == REVERSE && (cycle & 1L) == 1L) fraction = 1f - fraction;
            applyFraction(fraction, true);
        }
        if (mRunning) {
            mStartTime = SystemClock.uptimeMillis() - (long) (mCurrentPlayTime / mTimeScale);
        }
    }

    @Override
    public long getCurrentPlayTime() {
        if (!mRunning || mStartTime == 0L) return mCurrentPlayTime;
        long elapsed = (long) ((SystemClock.uptimeMillis() - mStartTime) * mTimeScale);
        return Math.max(0L, Math.min(getTotalDuration() < 0 ? Long.MAX_VALUE
                : getTotalDuration(), elapsed));
    }

    @Override
    public void setTimeScale(float timeScale) {
        mTimeScale = Math.max(0.0001f, timeScale);
    }

    @Override
    public float getTimeScale() {
        return mTimeScale;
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
        setCurrentPlayTime((long) (Math.max(0f, Math.min(1f, fraction)) * mDuration));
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
    public void removeAllListeners() {
        mListeners.clear();
        mUpdateListeners.clear();
    }

    @Override
    public ArrayList<AnimatorListener> getListeners() {
        return new ArrayList<AnimatorListener>(mListeners);
    }

    private boolean dbgPag() {
        for (int i = 0; i < mUpdateListeners.size(); i++) {
            Object l = mUpdateListeners.get(i);
            if (l != null && l.getClass().getName().contains("libpag")) return true;
        }
        return false;
    }

    @Override
    public void start() {
        if (mRunning) {
            if (dbgPag()) android.util.Log.i("NestVmAnimDbg", "start ignored running");
            return;
        }
        if (dbgPag()) android.util.Log.i("NestVmAnimDbg", "start dur=" + mDuration + " rep=" + mRepeatCount + " delay=" + mStartDelay);
        mRunning = true;
        mStarted = true;
        mLastRepeatCycle = -1;
        mStartTime = SystemClock.uptimeMillis() + mStartDelay;
        notifyStart();
        mChoreographer = Choreographer.getMainInstance();
        mChoreographer.postFrameCallback(mFrameCallback);
        if (dbgPag()) android.util.Log.i("NestVmAnimDbg", "posted cb now=" + System.nanoTime());
    }

    @Override
    public void cancel() {
        if (!mRunning && !mStarted) {
            return;
        }
        if (dbgPag()) android.util.Log.i("NestVmAnimDbg", "cancel");
        boolean wasRunning = mRunning;
        mRunning = false;
        mStarted = false;
        if (mChoreographer != null) {
            mChoreographer.removeFrameCallback(mFrameCallback);
        }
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
        if (mChoreographer != null) {
            mChoreographer.removeFrameCallback(mFrameCallback);
        }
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

    /** TimeAnimator 等按帧驱动子类扩展点：返回 true 表示本帧已处理。 */
    protected boolean onTimeFrame(long nowMs) {
        return false;
    }

    private void pulse() {
        if (!mRunning) {
            return;
        }
        if (dbgPag() && mDebugPulse < 8) {
            mDebugPulse++;
            android.util.Log.i("NestVmAnimDbg", "pulse " + mDebugPulse + " now=" + SystemClock.uptimeMillis() + " start=" + mStartTime);
        }
        long now = SystemClock.uptimeMillis();
        if (onTimeFrame(now)) {
            if (mRunning) mChoreographer.postFrameCallback(mFrameCallback);
            return;
        }
        if (now < mStartTime) {
            mChoreographer.postFrameCallback(mFrameCallback);
            return;
        }

        final float durationScale = sDurationScale;
        if (durationScale <= 0.0f) {
            applyFraction(1.0f, true);
            mRunning = false;
            mStarted = false;
            if (mChoreographer != null) {
                mChoreographer.removeFrameCallback(mFrameCallback);
            }
            notifyEnd();
            return;
        }
        long elapsed = (long) ((now - mStartTime) * mTimeScale / durationScale);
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
            mChoreographer.postFrameCallback(mFrameCallback);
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
        if (mValueMode == VALUE_OBJECT) {
            if (mHolderValues != null && mHolderValues.length > 0
                    && mHolderValues[0] != null) {
                Object v = mHolderValues[0].valueAtFraction(fraction);
                if (v != null) return v;
            }
            if (mObjectValues != null && mObjectValues.length > 0 && mEvaluator != null) {
                if (mObjectValues.length == 1) return mObjectValues[0];
                float scaled = fraction * (mObjectValues.length - 1);
                int index = (int) scaled;
                if (index >= mObjectValues.length - 1) {
                    return mObjectValues[mObjectValues.length - 1];
                }
                return mEvaluator.evaluate(scaled - index,
                        mObjectValues[index], mObjectValues[index + 1]);
            }
        }
        if (mValueMode == VALUE_INT) {
            if (mIntValues == null || mIntValues.length == 0) return Integer.valueOf(0);
            if (mIntValues.length == 1) return Integer.valueOf(mIntValues[0]);
            float scaled = fraction * (mIntValues.length - 1);
            int index = (int) scaled;
            if (index >= mIntValues.length - 1) {
                return Integer.valueOf(mIntValues[mIntValues.length - 1]);
            }
            float local = scaled - index;
            return Integer.valueOf((int) (mIntValues[index]
                    + (mIntValues[index + 1] - mIntValues[index]) * local));
        }
        if (mValueMode == VALUE_ARGB && mIntValues != null && mIntValues.length > 0) {
            if (mIntValues.length == 1) return mIntValues[0];
            float scaled = fraction * (mIntValues.length - 1);
            int index = (int) scaled;
            if (index >= mIntValues.length - 1) return mIntValues[mIntValues.length - 1];
            return interpolateColor(mIntValues[index], mIntValues[index + 1],
                    scaled - index);
        }
        if (mFloatValues == null || mFloatValues.length == 0) {
            return fraction;
        }
        if (mFloatValues.length == 1) {
            return mFloatValues[0];
        }
        float scaled = fraction * (mFloatValues.length - 1);
        int index = (int) scaled;
        if (index >= mFloatValues.length - 1) {
            return mFloatValues[mFloatValues.length - 1];
        }
        float local = scaled - index;
        return mFloatValues[index]
                + (mFloatValues[index + 1] - mFloatValues[index]) * local;
    }

    private static int interpolateColor(int start, int end, float fraction) {
        int a = interpolateChannel(start >>> 24, end >>> 24, fraction);
        int r = interpolateChannel(start >>> 16, end >>> 16, fraction);
        int g = interpolateChannel(start >>> 8, end >>> 8, fraction);
        int b = interpolateChannel(start, end, fraction);
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    private static int interpolateChannel(int start, int end, float fraction) {
        return (start & 0xFF)
                + (int) (((end & 0xFF) - (start & 0xFF)) * fraction + 0.5f);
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
