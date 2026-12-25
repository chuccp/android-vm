package com.nestvm.host.ui;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.util.Log;
import android.view.View;
import android.widget.FrameLayout;

import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.runtime.SurfaceHost;

/** Resolves guest orientation, waits for a stable viewport, then starts the session. */
final class HostViewportController {
    interface Listener {
        void showSplash(ApkEntry entry);

        void startSession(String apkPath, String label);
    }

    private static final String TAG = "NestVmOpen";
    private final Activity activity;
    private final View viewport;
    private final SurfaceHost surfaceHost;
    private final Listener listener;
    private boolean landscape;

    HostViewportController(Activity activity, View viewport, SurfaceHost surfaceHost,
                            Listener listener) {
        this.activity = activity;
        this.viewport = viewport;
        this.surfaceHost = surfaceHost;
        this.listener = listener;
    }

    boolean isLandscape() {
        return landscape;
    }

    void reset() {
        landscape = false;
        try {
            activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED);
        } catch (Throwable ignored) {
        }
    }

    void applyOrientation(String apkPath) {
        landscape = false;
        try {
            PackageInfo info = activity.getPackageManager().getPackageArchiveInfo(
                    apkPath, PackageManager.GET_ACTIVITIES);
            if (info == null || info.activities == null) return;
            ActivityInfo selected = null;
            for (ActivityInfo candidate : info.activities) {
                if (selected == null || candidate.name.endsWith(".MainActivity")) selected = candidate;
                if (candidate.name.endsWith(".MainActivity")) break;
            }
            if (selected == null) return;
            int orientation = selected.screenOrientation;
            if (orientation == ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
                    || orientation == ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                    || orientation == ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE) {
                landscape = true;
                activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
            } else if (orientation == ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                    || orientation == ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                    || orientation == ActivityInfo.SCREEN_ORIENTATION_REVERSE_PORTRAIT) {
                activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
            }
            Log.i(TAG, "guest orientation apk=" + apkPath + " value=" + orientation);
        } catch (Throwable error) {
            Log.w(TAG, "guest orientation unavailable", error);
        }
    }

    void startWhenReady(ApkEntry entry, String apkPath, String label) {
        waitForStableViewport(entry, apkPath, label, 0, -1, -1, 0);
    }

    private void waitForStableViewport(ApkEntry entry, String apkPath, String label,
                                       int attempt, int lastWidth, int lastHeight,
                                       int stableCount) {
        viewport.post(() -> {
            int width = viewport.getWidth();
            int height = viewport.getHeight();
            // setRequestedOrientation 是异步的：系统旋转/全屏 inset 变化可能晚于
            // 首次布局。必须等到视口方向真的切到目标朝向，并连续稳定若干帧，
            // 否则 guest 会话会按旧朝向（如竖屏 480x1067）建窗，宿主转横屏后
            // 整页被黑边信箱化且 guest Configuration.orientation 仍是竖屏。
            boolean orientationReady = landscape
                    ? (width > height) : (height >= width);
            boolean stable = width > 0 && height > 0 && width == lastWidth
                    && height == lastHeight && orientationReady;
            int nextStable = stable ? stableCount + 1 : 0;
            if (nextStable >= 3) {
                Log.i(TAG, "viewport ready " + width + "x" + height
                        + " landscape=" + landscape + " attempt=" + attempt);
                startAtViewport(entry, apkPath, label, width, height);
                return;
            }
            if (attempt < 60) {
                viewport.postDelayed(() -> waitForStableViewport(
                        entry, apkPath, label, attempt + 1, width, height, nextStable), 32);
            } else if (width > 0 && height > 0) {
                Log.w(TAG, "viewport settle timeout " + width + "x" + height
                        + " landscape=" + landscape);
                startAtViewport(entry, apkPath, label, width, height);
            } else {
                surfaceHost.setWindowSize(720, 1600);
                listener.showSplash(entry);
                listener.startSession(apkPath, label);
            }
        });
    }

    private void startAtViewport(ApkEntry entry, String apkPath, String label,
                                 int viewportWidth, int viewportHeight) {
        // guest 窗口与宿主视口 1:1：guest 密度跟随宿主（HostServiceSnapshot 推 display.*），
        // 宿主不再对 guest 像素面做二次缩放。视口在 applyOrientation 之后测量，已含朝向。
        surfaceHost.setWindowSize(SurfaceHost.clampGuestWidth(viewportWidth),
                SurfaceHost.clampGuestHeight(viewportHeight));
        listener.showSplash(entry);
        listener.startSession(apkPath, label);
    }
}
