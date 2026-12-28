package android.os;

import android.util.Log;

/**
 * AOSP android.os.CountDownTimer 语义实现：基于 Handler 定时回调
 * onTick(millisUntilFinished)，到期回调 onFinish()，支持 cancel/start。
 */
public abstract class CountDownTimer {
    private final long mMillisInFuture;
    private final long mCountdownInterval;
    private long mStopTimeInFuture;
    private boolean mCancelled = false;
    private final Handler mHandler;

    private final Runnable mTick = new Runnable() {
        @Override
        public void run() {
            synchronized (CountDownTimer.this) {
                if (mCancelled) return;
                final long millisLeft = mStopTimeInFuture - SystemClock.elapsedRealtime();
                Log.i("NestVmCDT", "tick id=" + System.identityHashCode(CountDownTimer.this)
                        + " left=" + millisLeft + " interval=" + mCountdownInterval);
                if (millisLeft <= 0) {
                    Log.i("NestVmCDT", "finish id=" + System.identityHashCode(CountDownTimer.this));
                    onFinish();
                } else if (millisLeft < mCountdownInterval) {
                    mHandler.postDelayed(this, millisLeft);
                } else {
                    onTick(millisLeft);
                    long lastTickStart = SystemClock.elapsedRealtime();
                    long delay = mCountdownInterval - (SystemClock.elapsedRealtime() - lastTickStart);
                    if (delay < 0) delay = 0;
                    mHandler.postDelayed(this, delay);
                }
            }
        }
    };

    public CountDownTimer(long millisInFuture, long countDownInterval) {
        mMillisInFuture = millisInFuture;
        mCountdownInterval = countDownInterval;
        mHandler = new Handler();
    }

    public final synchronized CountDownTimer start() {
        Log.i("NestVmCDT", "start id=" + System.identityHashCode(this)
                + " future=" + mMillisInFuture + " interval=" + mCountdownInterval);
        mCancelled = false;
        if (mMillisInFuture <= 0) {
            onFinish();
            return this;
        }
        mStopTimeInFuture = SystemClock.elapsedRealtime() + mMillisInFuture;
        mHandler.post(mTick);
        return this;
    }

    public final void cancel() {
        synchronized (this) {
            Log.i("NestVmCDT", "cancel id=" + System.identityHashCode(this));
            mCancelled = true;
            mHandler.removeCallbacks(mTick);
        }
    }

    public abstract void onTick(long millisUntilFinished);

    public abstract void onFinish();
}
