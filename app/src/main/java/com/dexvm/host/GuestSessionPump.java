package com.dexvm.host;

import android.os.Handler;
import android.os.Looper;

import java.util.function.BooleanSupplier;
import java.util.function.IntSupplier;

/** Owns the 200 ms frame poll and 400 ms progress poll lifecycle. */
final class GuestSessionPump {
    interface Listener {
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

    GuestSessionPump(BooleanSupplier running, IntSupplier processId, Listener listener) {
        this.running = running;
        this.processId = processId;
        this.listener = listener;
    }

    void startSessionPolling() {
        stopSessionPolling();
        sessionPoll = new Runnable() {
            @Override
            public void run() {
                if (!running.getAsBoolean()) return;
                try {
                    int id = processId.getAsInt();
                    byte[] frames = id > 0
                            ? NativeBridge.nativePollAppProcessFrames(id)
                            : NativeBridge.nativeSessionPollFrames();
                    if (frames != null && frames.length >= 4) listener.onFrames(frames);
                } catch (Throwable error) {
                    listener.onError("会话轮询失败", error);
                }
                if (running.getAsBoolean()) handler.postDelayed(this, 200);
            }
        };
        handler.post(sessionPoll);
    }

    void stopSessionPolling() {
        if (sessionPoll != null) {
            handler.removeCallbacks(sessionPoll);
            sessionPoll = null;
        }
    }

    void startProgressPolling() {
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

    void stopProgressPolling() {
        if (progressPoll != null) {
            handler.removeCallbacks(progressPoll);
            progressPoll = null;
        }
    }
}
