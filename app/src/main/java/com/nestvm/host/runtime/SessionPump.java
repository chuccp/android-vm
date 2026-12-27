package com.nestvm.host.runtime;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Choreographer;

import com.nestvm.host.NativeBridge;

import java.util.function.BooleanSupplier;
import java.util.function.IntSupplier;

/**
 * Owns the main-thread frame poll and 400 ms progress poll lifecycle.
 *
 * <p>帧轮询由宿主 Choreographer 的 vsync 驱动：每个 vsync 先给 guest 发一次帧边界
 * 信号（{@code nativeBeginFrame}），再拉取并应用 guest 已经出好的帧。这样 guest 出帧
 * 节奏、宿主应用节奏与显示刷新三者相位一致，不再是「guest 自跑 16ms + 宿主
 * postDelayed(16)」两套互不对齐的时钟——那会产生拍频，表现为帧间隔忽长忽短、滑动
 * 时快时慢。Choreographer 不可用或停摆（无窗口/后台）时退回 Handler 定时轮询，
 * guest 侧同样有 16ms 自时钟兜底，行为与旧口径一致。
 */
public final class SessionPump {
    /** 无 vsync 时的兜底轮询周期。 */
    private static final long FRAME_POLL_MS = 16;
    /** 距上一次 vsync 超过这个时间就认为 Choreographer 停摆，由 Handler 兜底轮询。 */
    private static final long VSYNC_STALL_MS = 34;

    public interface Listener {
        void onFrames(byte[] frames);

        void onProgressTick();

        void onError(String message, Throwable error);
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final BooleanSupplier running;
    private final IntSupplier processId;
    private final Listener listener;
    private final Choreographer.FrameCallback frameCallback = this::onVsync;
    private final Runnable fallbackPoll = this::onFallbackPoll;
    private Choreographer choreographer;
    private boolean polling;
    private long lastVsyncUptimeMs;
    private Runnable progressPoll;

    public SessionPump(BooleanSupplier running, IntSupplier processId, Listener listener) {
        this.running = running;
        this.processId = processId;
        this.listener = listener;
    }

    public void startSessionPolling() {
        stopSessionPolling();
        polling = true;
        lastVsyncUptimeMs = SystemClock.uptimeMillis();
        if (choreographer == null) {
            try {
                choreographer = Choreographer.getInstance();
            } catch (Throwable ignored) {
                choreographer = null;
            }
        }
        if (choreographer != null) {
            choreographer.postFrameCallback(frameCallback);
            // vsync 正常时这个看门狗永不触发；Choreographer 停摆时兜底轮询，保证
            // guest 帧队列不会无限积压。
            handler.postDelayed(fallbackPoll, VSYNC_STALL_MS);
        } else {
            handler.post(fallbackPoll);
        }
    }

    public void stopSessionPolling() {
        polling = false;
        if (choreographer != null) {
            choreographer.removeFrameCallback(frameCallback);
        }
        handler.removeCallbacks(fallbackPoll);
    }

    private void onVsync(long frameTimeNanos) {
        if (!polling || !running.getAsBoolean()) return;
        lastVsyncUptimeMs = SystemClock.uptimeMillis();
        try {
            // 帧边界信号：guest 帧循环据此与显示刷新相位锁定（每边界至多出一帧）。
            NativeBridge.nativeBeginFrame(processId.getAsInt(), frameTimeNanos);
        } catch (Throwable ignored) {
        }
        pollFrames();
        if (!polling || !running.getAsBoolean()) return;
        choreographer.postFrameCallback(frameCallback);
        handler.removeCallbacks(fallbackPoll);
        handler.postDelayed(fallbackPoll, VSYNC_STALL_MS);
    }

    private void onFallbackPoll() {
        if (!polling || !running.getAsBoolean()) return;
        long sinceVsync = SystemClock.uptimeMillis() - lastVsyncUptimeMs;
        if (choreographer != null && sinceVsync < VSYNC_STALL_MS) {
            // vsync 仍在推进：只重新挂看门狗，不重复轮询。
            handler.postDelayed(fallbackPoll, VSYNC_STALL_MS - sinceVsync);
            return;
        }
        pollFrames();
        handler.postDelayed(fallbackPoll, choreographer != null ? VSYNC_STALL_MS : FRAME_POLL_MS);
    }

    private void pollFrames() {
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
