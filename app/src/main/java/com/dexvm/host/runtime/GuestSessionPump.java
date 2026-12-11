package com.dexvm.host.runtime;

import android.os.Handler;
import android.os.Looper;

import com.dexvm.host.NativeBridge;

import java.util.function.BooleanSupplier;
import java.util.function.IntSupplier;

/** Owns the main-thread frame poll and 400 ms progress poll lifecycle. */
public final class GuestSessionPump {
    private static final long FRAME_POLL_MS = 16;

    public interface Listener {
        void onFrames(byte[] frames);

        void onProgressTick();

        void onError(String message, Throwable error);
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final BooleanSupplier running;
    private final IntSupplier processId;
    private final Listener listener;
    private Runnable sessionPoll;
    private Runnable progressPoll;

    public GuestSessionPump(BooleanSupplier running, IntSupplier processId, Listener listener) {
        this.running = running;
        this.processId = processId;
        this.listener = listener;
    }

    public void startSessionPolling() {
        stopSessionPolling();
        sessionPoll = new Runnable() {
            @Override
            public void run() {
                if (!running.getAsBoolean()) return;
                try {
                    int id = processId.getAsInt();
                    boolean processReady = id > 0
                            ? NativeBridge.nativeAppProcessIsRunning(id)
                            : NativeBridge.nativeSessionIsRunning();
                    if (processReady) {
                        byte[] frames = id > 0
                                ? NativeBridge.nativePollAppProcessFrames(id)
                                : NativeBridge.nativeSessionPollFrames();
                        if (frames != null && frames.length >= 4) {
                            listener.onFrames(frames);
                        }
                    }
                } catch (Throwable error) {
                    listener.onError("会话轮询失败", error);
                }
                if (running.getAsBoolean()) handler.postDelayed(this, FRAME_POLL_MS);
            }
        };
        handler.post(sessionPoll);
    }

    public void stopSessionPolling() {
        if (sessionPoll != null) {
            handler.removeCallbacks(sessionPoll);
            sessionPoll = null;
        }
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
}
