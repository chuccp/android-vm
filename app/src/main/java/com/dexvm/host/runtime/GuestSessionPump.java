package com.dexvm.host.runtime;

import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;

import com.dexvm.host.NativeBridge;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.function.BooleanSupplier;
import java.util.function.IntSupplier;
import java.util.concurrent.atomic.AtomicBoolean;

/** Owns the display-paced frame poll and 400 ms progress poll lifecycle. */
public final class GuestSessionPump {
    private static final long FRAME_POLL_MS = 8;
    private static final int MAX_PENDING_FRAME_BATCHES = 4;

    public interface Listener {
        void onFrames(byte[] frames);

        void onProgressTick();

        void onError(String message, Throwable error);
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final BooleanSupplier running;
    private final IntSupplier processId;
    private final Listener listener;
    private Runnable progressPoll;
    private HandlerThread frameThread;
    private Handler frameHandler;
    private final Object pendingFramesLock = new Object();
    private final ArrayDeque<byte[]> pendingFrames = new ArrayDeque<>();
    private final AtomicBoolean frameApplyScheduled = new AtomicBoolean();
    private volatile boolean polling;

    public GuestSessionPump(BooleanSupplier running, IntSupplier processId, Listener listener) {
        this.running = running;
        this.processId = processId;
        this.listener = listener;
    }

    public void startSessionPolling() {
        stopSessionPolling();
        polling = true;
        frameThread = new HandlerThread("dexvm-frame-pump");
        frameThread.start();
        frameHandler = new Handler(frameThread.getLooper());
        frameHandler.post(this::pollFrames);
    }

    public void stopSessionPolling() {
        polling = false;
        if (frameHandler != null) {
            frameHandler.removeCallbacksAndMessages(null);
            frameHandler = null;
        }
        if (frameThread != null) {
            frameThread.quitSafely();
            frameThread = null;
        }
        synchronized (pendingFramesLock) {
            pendingFrames.clear();
        }
        frameApplyScheduled.set(false);
    }

    public void startProgressPolling() {
        stopProgressPolling();
        progressPoll = new Runnable() {
            @Override
            public void run() {
                listener.onProgressTick();
                if (running.getAsBoolean()) handler.postDelayed(this, 400);
            }
        };
        handler.post(progressPoll);
    }

    public void stopProgressPolling() {
        if (progressPoll != null) {
            handler.removeCallbacks(progressPoll);
            progressPoll = null;
        }
    }

    private void pollFrames() {
        while (polling && running.getAsBoolean()) {
            try {
                int id = processId.getAsInt();
                boolean processReady = id > 0
                        ? NativeBridge.nativeAppProcessIsRunning(id)
                        : NativeBridge.nativeSessionIsRunning();
                if (!processReady) {
                    SystemClock.sleep(FRAME_POLL_MS);
                    continue;
                }
                byte[] frames = id > 0
                        ? NativeBridge.nativePollAppProcessFrames(id)
                        : NativeBridge.nativeSessionPollFrames();
                if (frames != null && frames.length >= 4) enqueueFrames(frames);
            } catch (Throwable error) {
                handler.post(() -> listener.onError("会话轮询失败", error));
            }
            SystemClock.sleep(FRAME_POLL_MS);
        }
    }

    private void enqueueFrames(byte[] frames) {
        boolean requestFull = false;
        synchronized (pendingFramesLock) {
            if (containsFullFrame(frames)) {
                // A full Scene supersedes every older patch in the queue.
                pendingFrames.clear();
            } else if (pendingFrames.size() >= MAX_PENDING_FRAME_BATCHES) {
                // Do not replay an unbounded patch backlog after a main-thread
                // stall. Ask for a full baseline, but keep the current patch
                // sequence intact until that full frame arrives.
                requestFull = true;
            }
            pendingFrames.addLast(frames);
        }
        if (requestFull) requestFullScene();
        scheduleFrameApply();
    }

    private void scheduleFrameApply() {
        if (frameApplyScheduled.compareAndSet(false, true)) {
            handler.post(this::drainFrames);
        }
    }

    private void drainFrames() {
        try {
            // Bound one main-thread slice so input events stay responsive even
            // when several Scene patches arrived together.
            for (int i = 0; i < 2; i++) {
                byte[] next;
                synchronized (pendingFramesLock) {
                    next = pendingFrames.pollFirst();
                }
                if (next == null) break;
                listener.onFrames(next);
            }
        } catch (Throwable error) {
            listener.onError("会话帧应用失败", error);
        } finally {
            frameApplyScheduled.set(false);
            boolean again;
            synchronized (pendingFramesLock) {
                again = !pendingFrames.isEmpty();
            }
            if (again) scheduleFrameApply();
        }
    }

    private void requestFullScene() {
        try {
            int id = processId.getAsInt();
            if (id > 0) {
                NativeBridge.nativeRequestAppProcessSnapshot(id);
            } else {
                NativeBridge.nativeRequestUiSnapshot();
            }
        } catch (Throwable ignored) {
            // The next regular poll can still recover.
        }
    }

    private static boolean containsFullFrame(byte[] blob) {
        if (blob == null || blob.length < 12) return false;
        ByteBuffer buffer = ByteBuffer.wrap(blob).order(ByteOrder.LITTLE_ENDIAN);
        int count = buffer.getInt();
        for (int i = 0; i < count && buffer.remaining() >= 4; i++) {
            int length = buffer.getInt();
            if (length < 7 || length > buffer.remaining()) return false;
            int start = buffer.position();
            if ((blob[start + 6] & 0xFF) == 1) return true;
            buffer.position(start + length);
        }
        return false;
    }
}
