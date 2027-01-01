package android.view;

import android.os.Handler;
import android.util.Log;
import android.os.Looper;
import android.os.VmLooper;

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

    /** AOSP API 33+：逐帧 VSYNC 回调。 */
    public interface VsyncCallback {
        void onVsync(FrameData frameData);
    }

    /** AOSP API 33+：单帧 VSYNC 时间线。 */
    public static final class FrameTimeline {
        private final long mVsyncId;
        private final long mExpectedPresentationTimeNanos;
        private final long mDeadlineNanos;

        FrameTimeline(long vsyncId, long expectedPresentationTimeNanos,
                      long deadlineNanos) {
            mVsyncId = vsyncId;
            mExpectedPresentationTimeNanos = expectedPresentationTimeNanos;
            mDeadlineNanos = deadlineNanos;
        }

        public long getVsyncId() {
            return mVsyncId;
        }

        public long getExpectedPresentationTimeNanos() {
            return mExpectedPresentationTimeNanos;
        }

        public long getDeadlineNanos() {
            return mDeadlineNanos;
        }
    }

    /** AOSP API 33+：VSYNC 帧信息。 */
    public static final class FrameData {
        private final long mFrameTimeNanos;
        private final FrameTimeline[] mFrameTimelines;

        FrameData(long frameTimeNanos, FrameTimeline[] frameTimelines) {
            mFrameTimeNanos = frameTimeNanos;
            mFrameTimelines = frameTimelines;
        }

        public long getFrameTimeNanos() {
            return mFrameTimeNanos;
        }

        public FrameTimeline[] getFrameTimelines() {
            return mFrameTimelines;
        }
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
        final Runnable action;
        final Object token;
        final long dueNanos;

        CallbackRecord(FrameCallback callback, long dueNanos) {
            this.callback = callback;
            this.action = null;
            this.token = null;
            this.dueNanos = dueNanos;
        }

        CallbackRecord(Runnable action, Object token, long dueNanos) {
            this.callback = null;
            this.action = action;
            this.token = token;
            this.dueNanos = dueNanos;
        }
    }

    private final Looper mLooper;
    private final Handler mHandler;
    private final ArrayList<CallbackRecord> mCallbacks = new ArrayList<>();
    private final ArrayList<VsyncCallback> mVsyncCallbacks = new ArrayList<>();
    private long mVsyncId;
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
        android.graphics.SurfaceTexture.dispatchPendingFrameAvailable();
        Choreographer choreographer;
        synchronized (sLock) {
            choreographer = sMainInstance;
            if (choreographer == null) return false;
            boolean hasCallbacks;
            synchronized (choreographer.mCallbacks) {
                hasCallbacks = !choreographer.mCallbacks.isEmpty()
                        || !choreographer.mVsyncCallbacks.isEmpty();
            }
            if (sLastMainDispatchNanos != 0L &&
                    frameTimeNanos - sLastMainDispatchNanos < 15_000_000L) {
                if (hasCallbacks) {
                    return choreographer.hasPendingSoon();
                }
                return false;
            }
            sLastMainDispatchNanos = frameTimeNanos;
        }
        return choreographer.dispatchFrame(frameTimeNanos);
    }

    private boolean hasPendingSoon() {
        long horizon = System.nanoTime() + 16_000_000L;
        synchronized (mCallbacks) {
            if (!mVsyncCallbacks.isEmpty()) return true;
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

    /** AOSP API 33+：注册逐帧 VSYNC 回调（持续回调直至 removeVsyncCallback）。 */
    public void postVsyncCallback(VsyncCallback callback) {
        if (callback == null) {
            throw new IllegalArgumentException("callback must not be null");
        }
        synchronized (mCallbacks) {
            if (!mVsyncCallbacks.contains(callback)) {
                mVsyncCallbacks.add(callback);
            }
            scheduleHandlerFrameLocked();
        }
    }

    public void removeVsyncCallback(VsyncCallback callback) {
        if (callback == null) return;
        synchronized (mCallbacks) {
            mVsyncCallbacks.remove(callback);
        }
    }

    /** AOSP Choreographer.postCallback(int, Runnable, Object)。 */
    public void postCallback(int callbackType, Runnable action, Object token) {
        postCallbackDelayed(callbackType, action, token, 0L);
    }

    /** AOSP Choreographer.postCallbackDelayed(int, Runnable, Object, long)。 */
    public void postCallbackDelayed(int callbackType, Runnable action, Object token,
            long delayMillis) {
        if (action == null) {
            throw new IllegalArgumentException("action must not be null");
        }
        if (delayMillis < 0) {
            throw new IllegalArgumentException("delayMillis must be >= 0");
        }
        if (delayMillis == 0 && mLastFrameTimeNanos != 0L) {
            // 非 AOSP 的兼容入口：允许同步调度，无需特殊处理。
        }
        long dueNanos = System.nanoTime() + delayMillis * 1_000_000L;
        synchronized (mCallbacks) {
            mCallbacks.add(new CallbackRecord(action, token, dueNanos));
            scheduleHandlerFrameLocked();
        }
    }

    /** AOSP Choreographer.removeCallbacks(Runnable, Object)。 */
    public void removeCallbacks(Runnable action, Object token) {
        if (action == null) return;
        synchronized (mCallbacks) {
            for (int i = mCallbacks.size() - 1; i >= 0; i--) {
                CallbackRecord record = mCallbacks.get(i);
                if (record.action == action
                        && (token == null || record.token == token)) {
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
            for (int i = 0; i < due.size(); i++) {
                CallbackRecord record = due.get(i);
                try {
                    if (record.callback != null) {
                        record.callback.doFrame(frameTimeNanos);
                    } else if (record.action != null) {
                        record.action.run();
                    }
                } catch (Throwable t) {
                    // 单个帧回调异常不阻断本帧其余回调的派发（框架层异常/缺失方法
                    // 由上层按 Android 语义上报，但帧管线保持存活，避免 RN 等
                    // 自续期 FrameCallback 链被永久打断）。
                    Log.e("NestChoreo", "frame callback threw: "
                            + (record.callback != null
                                    ? record.callback.getClass().getName()
                                    : String.valueOf(record.action))
                            + " : " + t, t);
                }
            }
        }
        ArrayList<VsyncCallback> vsyncCallbacks = null;
        synchronized (mCallbacks) {
            if (!mVsyncCallbacks.isEmpty()) {
                vsyncCallbacks = new ArrayList<>(mVsyncCallbacks);
            }
        }
        if (vsyncCallbacks != null) {
            long vsyncId = ++mVsyncId;
            long expected = frameTimeNanos + 16_666_667L;
            FrameTimeline[] timelines = new FrameTimeline[] {
                new FrameTimeline(vsyncId, expected, expected + 16_666_667L),
                new FrameTimeline(vsyncId, expected + 16_666_667L,
                        expected + 33_333_334L)
            };
            FrameData data = new FrameData(frameTimeNanos, timelines);
            for (int i = 0; i < vsyncCallbacks.size(); i++) {
                try {
                    vsyncCallbacks.get(i).onVsync(data);
                } catch (Throwable t) {
                    Log.e("NestChoreo", "vsync callback threw: "
                            + vsyncCallbacks.get(i).getClass().getName() + " : " + t, t);
                }
            }
        }
        synchronized (mCallbacks) {
            // 只有即将到期（当前帧/下一帧）的回调才表示需要连续 VSYNC；
            // 仅剩远期 delayed 回调时不应把帧循环钉在 60fps。
            long horizon = System.nanoTime() + 16_000_000L;
            boolean pendingSoon = !mVsyncCallbacks.isEmpty();
            for (int i = 0; i < mCallbacks.size() && !pendingSoon; i++) {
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
        if (mHandlerScheduled) return;
        if (mCallbacks.isEmpty() && mVsyncCallbacks.isEmpty()) return;
        long now = System.nanoTime();
        long delayMillis;
        if (mLooper == Looper.getMainLooper()) {
            // 主线程的即时回调由 VM session frame loop 驱动；只有远期
            // delayed 回调需要通过主 Handler 在到期时唤醒 Looper。
            if (!mVsyncCallbacks.isEmpty()) {
                VmLooper.wake();
                return;
            }
            long earliest = Long.MAX_VALUE;
            for (int i = 0; i < mCallbacks.size(); i++) {
                long due = mCallbacks.get(i).dueNanos;
                if (due < earliest) earliest = due;
            }
            if (earliest <= now + 16_000_000L) {
                // 立即到期的 VSYNC 回调：唤醒阻塞中的 session 帧循环，
                // 避免静止页面里 rAF/TimerModule 帧回调被拖到 1s 空闲探测。
                VmLooper.wake();
                return;
            }
            delayMillis = (earliest - now) / 1_000_000L;
            if (delayMillis < 1L) delayMillis = 1L;
        } else {
            delayMillis = mFrameDelayMs < 0 ? 0 : mFrameDelayMs;
        }
        mHandlerScheduled = true;
        mHandler.postDelayed(mHandlerFrame, delayMillis);
    }
}
