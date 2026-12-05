package android.view;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.util.ArrayList;

/** Main-looper frame scheduler with vsync-frame approximation for guest animations. */
public final class Choreographer {
    public interface FrameCallback {
        void doFrame(long frameTimeNanos);
    }

    public interface VsyncCallback {
        void onVsync(long frameTimeNanos);
    }

    public static class FrameTimeline {
        private final long vsyncId;
        private final long expectedPresentationTimeNanos;
        private final long deadlineNanos;

        FrameTimeline(long vsyncId, long expectedPresentationTimeNanos, long deadlineNanos) {
            this.vsyncId = vsyncId;
            this.expectedPresentationTimeNanos = expectedPresentationTimeNanos;
            this.deadlineNanos = deadlineNanos;
        }
        public long getVsyncId() { return vsyncId; }
        public long getExpectedPresentationTimeNanos() {
            return expectedPresentationTimeNanos;
        }
        public long getDeadlineNanos() { return deadlineNanos; }
    }

    public static class FrameData {
        private final long frameTimeNanos;
        private final FrameTimeline[] frameTimelines;

        FrameData(long frameTimeNanos, FrameTimeline[] frameTimelines) {
            this.frameTimeNanos = frameTimeNanos;
            this.frameTimelines = frameTimelines == null
                    ? new FrameTimeline[0] : frameTimelines.clone();
        }
        public long getFrameTimeNanos() { return frameTimeNanos; }
        public FrameTimeline[] getFrameTimelines() { return frameTimelines.clone(); }
        public FrameTimeline getPreferredFrameTimeline() {
            return frameTimelines.length == 0 ? null : frameTimelines[0];
        }
    }

    private static final long FRAME_DELAY_MS = 16L;
    private static final Choreographer INSTANCE = new Choreographer();

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ArrayList<FrameCallback> frameCallbacks = new ArrayList<>();
    private final ArrayList<VsyncCallback> vsyncCallbacks = new ArrayList<>();
    private boolean scheduled;
    private long frameTimeNanos;

    private final Runnable pulse = new Runnable() {
        @Override
        public void run() {
            scheduled = false;
            frameTimeNanos = System.nanoTime();
            FrameCallback[] frames;
            VsyncCallback[] vsyncs;
            synchronized (frameCallbacks) {
                frames = frameCallbacks.toArray(new FrameCallback[0]);
                frameCallbacks.clear();
            }
            synchronized (vsyncCallbacks) {
                vsyncs = vsyncCallbacks.toArray(new VsyncCallback[0]);
                vsyncCallbacks.clear();
            }
            for (VsyncCallback callback : vsyncs) callback.onVsync(frameTimeNanos);
            for (FrameCallback callback : frames) callback.doFrame(frameTimeNanos);
            synchronized (frameCallbacks) {
                if (!frameCallbacks.isEmpty() || !vsyncCallbacks.isEmpty()) schedule(FRAME_DELAY_MS);
            }
        }
    };

    private Choreographer() { }

    public static Choreographer getInstance() { return INSTANCE; }

    public void postFrameCallback(FrameCallback callback) {
        synchronized (frameCallbacks) {
            if (!frameCallbacks.contains(callback)) frameCallbacks.add(callback);
        }
        schedule(0L);
    }

    public void postFrameCallbackDelayed(FrameCallback callback, long delayMillis) {
        synchronized (frameCallbacks) {
            if (!frameCallbacks.contains(callback)) frameCallbacks.add(callback);
        }
        schedule(Math.max(0L, delayMillis));
    }

    public void postVsyncCallback(VsyncCallback callback) {
        synchronized (vsyncCallbacks) {
            if (!vsyncCallbacks.contains(callback)) vsyncCallbacks.add(callback);
        }
        schedule(0L);
    }

    public void removeFrameCallback(FrameCallback callback) {
        synchronized (frameCallbacks) { frameCallbacks.remove(callback); }
    }

    public void removeVsyncCallback(VsyncCallback callback) {
        synchronized (vsyncCallbacks) { vsyncCallbacks.remove(callback); }
    }

    public long getFrameTimeNanos() { return frameTimeNanos; }
    public long getFrameTime() { return frameTimeNanos / 1_000_000L; }

    private void schedule(long delayMillis) {
        if (scheduled) return;
        scheduled = true;
        handler.postDelayed(pulse, Math.max(0L, delayMillis));
    }
}
