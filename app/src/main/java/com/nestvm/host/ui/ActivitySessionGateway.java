package com.nestvm.host.ui;

import android.view.View;
import android.view.Window;
import android.view.inputmethod.InputMethodManager;

import com.nestvm.host.catalog.ApkCatalog;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.runtime.SessionGateway;
import com.nestvm.host.runtime.SurfaceHost;
import com.nestvm.host.scene.SceneView;

import java.io.File;

/** Activity-bound implementation of the app-scoped MCP session boundary. */
final class ActivitySessionGateway implements SessionGateway {
    private final MainActivity activity;

    ActivitySessionGateway(MainActivity activity) {
        this.activity = activity;
    }

    @Override
    public boolean isFinishing() {
        return activity.isFinishing();
    }

    @Override
    public boolean isDestroyed() {
        return activity.isDestroyed();
    }

    @Override
    public void runOnUiThread(Runnable action) {
        activity.runOnUiThread(action);
    }

    @Override
    public android.os.Looper getMainLooper() {
        return activity.getMainLooper();
    }

    @Override
    public Window getWindow() {
        return activity.getWindow();
    }

    @Override
    public ApkCatalog mcpCatalog() {
        return activity.apkCatalog;
    }

    @Override
    public boolean mcpIsRunning() {
        return activity.running;
    }

    @Override
    public boolean mcpIsSessionMode() {
        return activity.sessionMode;
    }

    @Override
    public boolean mcpGuestAvailable() {
        return activity.surfaceHost != null && activity.surfaceHost.isAvailable();
    }

    @Override
    public String mcpActiveApkPath() {
        return activity.activeApkPath;
    }

    @Override
    public String mcpActivePackageName() {
        ensureMetadata();
        return activity.activePackageName;
    }

    @Override
    public String mcpActiveLabel() {
        ensureMetadata();
        return activity.activeLabel;
    }

    @Override
    public String mcpActiveVersionName() {
        ensureMetadata();
        return activity.activeVersionName;
    }

    @Override
    public long mcpActiveVersionCode() {
        ensureMetadata();
        return activity.activeVersionCode;
    }

    @Override
    public int mcpGuestWidth() {
        return activity.surfaceHost == null ? 720 : activity.surfaceHost.windowWidth();
    }

    @Override
    public int mcpGuestHeight() {
        return activity.surfaceHost == null ? 1600 : activity.surfaceHost.windowHeight();
    }

    @Override
    public View mcpGuestRoot() {
        return activity.surfaceHost == null ? null : activity.surfaceHost.root();
    }

    @Override
    public SceneView mcpSceneView() {
        return activity.surfaceHost == null ? null : activity.surfaceHost.sceneView();
    }

    @Override
    public boolean showIme() {
        if (activity.surfaceHost != null && activity.surfaceHost.showIme()) return true;
        View target = guestInputView();
        InputMethodManager manager = activity.getSystemService(InputMethodManager.class);
        return target != null && manager != null &&
                manager.showSoftInput(target, InputMethodManager.SHOW_IMPLICIT);
    }

    @Override
    public boolean hideIme() {
        if (activity.surfaceHost != null && activity.surfaceHost.hideIme()) return true;
        View target = guestInputView();
        InputMethodManager manager = activity.getSystemService(InputMethodManager.class);
        return target != null && manager != null &&
                manager.hideSoftInputFromWindow(target.getWindowToken(), 0);
    }

    @Override
    public boolean applySystemUiRequest(int kind, int first, int second) {
        return activity.presentation != null
                && activity.presentation.applySystemUiRequest(kind, first, second);
    }

    @Override
    public void mcpLaunchApk(String filename) {
        File apk = activity.catalogController.appsFile(filename);
        if (!apk.isFile()) throw new IllegalArgumentException("APK not found: " + filename);
        activity.openGuestApp(activity.apkCatalog.entry(apk));
    }

    @Override
    public void mcpLaunchApkActivity(String filename, String activityClass) {
        File apk = activity.catalogController.appsFile(filename);
        if (!apk.isFile()) throw new IllegalArgumentException("APK not found: " + filename);
        activity.openGuestAppActivity(activity.apkCatalog.entry(apk), activityClass);
    }

    @Override
    public void mcpStopSession() {
        if (activity.running) activity.requestSessionExit();
    }

    private void ensureMetadata() {
        if (activity.activePackageName != null && !activity.activePackageName.isEmpty()) return;
        if (activity.activeApkPath == null || activity.activeApkPath.isEmpty()) return;
        File file = new File(activity.activeApkPath);
        if (!file.isFile()) return;
        ApkEntry entry = activity.apkCatalog.entry(file);
        activity.activePackageName = entry.packageName;
        activity.activeLabel = entry.label;
        activity.activeVersionName = entry.versionName;
        activity.activeVersionCode = entry.versionCode;
    }

    private View guestInputView() {
        if (activity.surfaceHost != null && activity.surfaceHost.sceneView() != null) {
            return activity.surfaceHost.sceneView();
        }
        if (activity.surfaceHost != null && activity.surfaceHost.root() != null) {
            return activity.surfaceHost.root();
        }
        return activity.getWindow() == null ? null : activity.getWindow().getDecorView();
    }
}
