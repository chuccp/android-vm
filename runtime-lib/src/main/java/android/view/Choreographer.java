package android.view;

import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;

/**
 * Guest frame callback scheduler.
 *
 * <p>The main UI Choreographer is driven by the VM session frame loop through
 * {@link #dispatchMainFrame(long)}. Other Looper threads use their own Handler
 * to dispatch callbacks on that thread.
 */
public final class Choreographer {
    public interface FrameCallback {
        void doFrame(long frameTimeNanos);
    }

    private static final long DEFAULT_FRAME_DELAY_MS = 16L;
    private static final Object sLock = new Object();
    private static Choreographer sMainInstance;
    // AOSP VSYNC 节拍：即使有 FrameCallback 连续请求下一帧，也只按显示刷新
    // 周期（约 16ms）派发一次，避免宿主事件循环被“每 tick 当一帧”拖成空转。
    private static long sLastMainDispatchNanos;
    private static final ThreadLocal<Choreographer> sThreadInstance =
            new ThreadLocal<Choreographer>() {
                @Override
                protected Choreographer initialValue() {
                    Looper looper = Looper.myLooper();
                    if (looper == null) {
                        throw new IllegalStateException(
                                "The current thread must have a looper!");
                    }
                    return new Choreographer(looper);
                }
            };

    private static final class CallbackRecord {
        final FrameCallback callback;
        final long dueNanos;

        CallbackRecord(FrameCallback callback, long dueNanos) {
            this.callback = callback;
            this.dueNanos = dueNanos;
        }
    }

    private final Looper mLooper;
    private final Handler mHandler;
    private final ArrayList<CallbackRecord> mCallbacks = new ArrayList<>();
    private final Runnable mHandlerFrame = new Runnable() {
        @Override
        public void run() {
            synchronized (mCallbacks) {
                mHandlerScheduled = false;
            }
            dispatchFrame(System.nanoTime());
        }
    };
    private long mFrameDelayMs = DEFAULT_FRAME_DELAY_MS;
    private long mLastFrameTimeNanos;
    private boolean mHandlerScheduled;

    private Choreographer(Looper looper) {
        mLooper = looper;
        mHandler = new Handler(looper);
    }

    public static Choreographer getInstance() {
        Looper looper = Looper.myLooper();
        if (looper == null) {
            throw new IllegalStateException("The current thread must have a looper!");
        }
        if (looper == Looper.getMainLooper()) return getMainInstance();
        return sThreadInstance.get();
    }

    /** Main UI Choreographer used by the VM frame loop and animation pump. */
    public static Choreographer getMainInstance() {
        synchronized (sLock) {
            if (sMainInstance == null) {
                Looper main = Looper.getMainLooper();
                if (main == null) {
                    throw new IllegalStateException("The main Looper is not available");
                }
                sMainInstance = new Choreographer(main);
            }
            return sMainInstance;
        }
    }

    /**
     * VM session frame-loop entry. Returns whether callbacks remain pending
     * after this frame.
     */
    public static boolean dispatchMainFrame(long frameTimeNanos) {
        Choreographer choreographer;
        synchronized (sLock) {
            choreographer = sMainInstance;
            if (choreographer == null) return false;
            if (sLastMainDispatchNanos != 0L &&
                    frameTimeNanos - sLastMainDispatchNanos < 15_000_000L) {
                boolean hp = choreographer.hasPendingSoon();
                android.util.Log.i("NestVmChoreoDbg", "skip frame=" + frameTimeNanos + " last=" + sLastMainDispatchNanos + " cb=" + choreographer.mCallbacks.size() + " hp=" + hp);
                return hp;
            }
            sLastMainDispatchNanos = frameTimeNanos;
        }
        boolean r = choreographer.dispatchFrame(frameTimeNanos);
        android.util.Log.i("NestVmChoreoDbg", "dispatch frame=" + frameTimeNanos + " r=" + r + " left=" + choreographer.mCallbacks.size());
        return r;
    }

    private boolean hasPendingSoon() {
        long horizon = System.nanoTime() + 16_000_000L;
        synchronized (mCallbacks) {
            for (int i = 0; i < mCallbacks.size(); i++) {
                if (mCallbacks.get(i).dueNanos <= horizon) return true;
            }
        }
        return false;
    }

    public long getFrameTimeNanos() {
        return mLastFrameTimeNanos;
    }

    public long getFrameDelay() {
        return mFrameDelayMs;
    }

    public void setFrameDelay(long frameDelay) {
        if (frameDelay < 0) {
            throw new IllegalArgumentException("frameDelay must be >= 0");
        }
        synchronized (mCallbacks) {
            mFrameDelayMs = frameDelay;
        }
    }

    public void postFrameCallback(FrameCallback callback) {
        postFrameCallbackDelayed(callback, 0);
    }

    public void postFrameCallbackDelayed(FrameCallback callback, long delayMillis) {
        if (callback == null) {
            throw new IllegalArgumentException("callback must not be null");
        }
        if (delayMillis < 0) {
            throw new IllegalArgumentException("delayMillis must be >= 0");
        }
        long dueNanos = System.nanoTime() + delayMillis * 1_000_000L;
        synchronized (mCallbacks) {
            mCallbacks.add(new CallbackRecord(callback, dueNanos));
            scheduleHandlerFrameLocked();
        }
    }

    public void removeFrameCallback(FrameCallback callback) {
        if (callback == null) return;
        synchronized (mCallbacks) {
            for (int i = mCallbacks.size() - 1; i >= 0; i--) {
                if (mCallbacks.get(i).callback == callback) {
                    mCallbacks.remove(i);
                }
            }
        }
    }

    private boolean dispatchFrame(long frameTimeNanos) {
        mLastFrameTimeNanos = frameTimeNanos;
        ArrayList<CallbackRecord> due = null;
        synchronized (mCallbacks) {
            for (int i = 0; i < mCallbacks.size(); ) {
                CallbackRecord record = mCallbacks.get(i);
                if (record.dueNanos <= frameTimeNanos) {
                    if (due == null) due = new ArrayList<>();
                    due.add(record);
                    mCallbacks.remove(i);
                } else {
                    i++;
                }
            }
        }
        if (due != null) {
            android.util.Log.i("NestVmChoreoDbg", "due=" + due.size() + " cb=" + due.get(0).callback.getClass().getName());
            for (int i = 0; i < due.size(); i++) {
                FrameCallback cb = due.get(i).callback;
                try {
                    cb.doFrame(frameTimeNanos);
                } catch (Throwable t) {
                    android.util.Log.e("NestVmChoreo", "doFrame failed cb=" + cb.getClass().getName(), t);
                    throw t;
                }
            }
        }
        synchronized (mCallbacks) {
            // 只有即将到期（当前帧/下一帧）的回调才表示需要连续 VSYNC；
            // 仅剩远期 delayed 回调时不应把帧循环钉在 60fps。
            long horizon = System.nanoTime() + 16_000_000L;
            boolean pendingSoon = false;
            for (int i = 0; i < mCallbacks.size(); i++) {
                if (mCallbacks.get(i).dueNanos <= horizon) {
                    pendingSoon = true;
                    break;
                }
            }
            scheduleHandlerFrameLocked();
            return pendingSoon;
        }
    }

    private void scheduleHandlerFrameLocked() {
        if (mHandlerScheduled || mCallbacks.isEmpty()) return;
        long now = System.nanoTime();
        long delayMillis;
        if (mLooper == Looper.getMainLooper()) {
            // 主线程的即时回调由 VM session frame loop 驱动；只有远期
            // delayed 回调需要通过主 Handler 在到期时唤醒 Looper。
            long earliest = Long.MAX_VALUE;
            for (int i = 0; i < mCallbacks.size(); i++) {
                long due = mCallbacks.get(i).dueNanos;
                if (due < earliest) earliest = due;
            }
            if (earliest <= now + 16_000_000L) return;
            delayMillis = (earliest - now) / 1_000_000L;
            if (delayMillis < 1L) delayMillis = 1L;
        } else {
            delayMillis = mFrameDelayMs < 0 ? 0 : mFrameDelayMs;
        }
        mHandlerScheduled = true;
        mHandler.postDelayed(mHandlerFrame, delayMillis);
    }
}
