package com.dexvm.host.ui;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.util.Log;
import android.view.View;
import android.widget.FrameLayout;

import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.runtime.GuestSurfaceHost;

/** Resolves guest orientation, waits for a stable viewport, then starts the session. */
final class GuestViewportController {
    interface Listener {
        void showSplash(ApkEntry entry);

        void startSession(String apkPath, String label);
    }

    private static final String TAG = "DexVmOpen";
    private final Activity activity;
    private final View viewport;
    private final GuestSurfaceHost surfaceHost;
    private final Listener listener;
    private boolean landscape;

    GuestViewportController(Activity activity, View viewport, GuestSurfaceHost surfaceHost,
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
        waitForStableViewport(entry, apkPath, label, 0, -1, -1);
    }

    private void waitForStableViewport(ApkEntry entry, String apkPath, String label,
                                       int attempt, int lastWidth, int lastHeight) {
        viewport.post(() -> {
            int width = viewport.getWidth();
            int height = viewport.getHeight();
            if (width > 0 && height > 0 && width == lastWidth && height == lastHeight) {
                startAtViewport(entry, apkPath, label, width, height);
                return;
            }
            if (attempt < 30) {
                viewport.postDelayed(() -> waitForStableViewport(
                        entry, apkPath, label, attempt + 1, width, height), 16);
            } else if (width > 0 && height > 0) {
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
        surfaceHost.setWindowSize(GuestSurfaceHost.clampGuestWidth(viewportWidth),
                GuestSurfaceHost.clampGuestHeight(viewportHeight));
        android.util.Log.i("DexVmViewDiag", "viewport " + viewportWidth + "x" + viewportHeight
                + " hostDensity=" + activity.getResources().getDisplayMetrics().density
                + " hostDpi=" + activity.getResources().getDisplayMetrics().densityDpi
                + " guestWindow=" + surfaceHost.windowWidth() + "x" + surfaceHost.windowHeight()
                + " landscape=" + landscape);
        listener.showSplash(entry);
        listener.startSession(apkPath, label);
    }
}
