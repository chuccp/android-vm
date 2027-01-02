package android.animation;

import android.os.SystemClock;

/**
 * Animator that reports elapsed time updates to a TimeListener on every frame.
 * AOSP TimeAnimator 没有固定时长，由 Choreographer 每帧回调 onTimeUpdate；
 * 若沿用 ValueAnimator 的有限时长逻辑，监听者收不到任何帧，选择动画会停在起始值。
 */
public class TimeAnimator extends ValueAnimator {
    public interface TimeListener {
        void onTimeUpdate(TimeAnimator animation, long totalTime, long deltaTime);
    }

    private TimeListener mListener;
    private long mAnimationStartTime;
    private long mLastFrameTime = -1;

    public TimeAnimator() {
        super();
    }

    public void setTimeListener(TimeListener listener) {
        mListener = listener;
    }

    public TimeListener getTimeListener() {
        return mListener;
    }

    @Override
    public void start() {
        mAnimationStartTime = SystemClock.uptimeMillis();
        mLastFrameTime = -1;
        super.start();
    }

    @Override
    protected boolean onTimeFrame(long nowMs) {
        long totalTime;
        long deltaTime;
        if (mLastFrameTime < 0) {
            mLastFrameTime = nowMs;
            totalTime = 0;
            deltaTime = 0;
        } else {
            totalTime = nowMs - mAnimationStartTime;
            deltaTime = nowMs - mLastFrameTime;
            mLastFrameTime = nowMs;
        }
        TimeListener listener = mListener;
        if (listener != null) {
            listener.onTimeUpdate(this, totalTime, deltaTime);
        }
        return true;
    }
}
