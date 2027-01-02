package com.nestvm.host.runtime;

import android.view.View;
import android.view.Window;

import com.nestvm.host.catalog.ApkCatalog;
import com.nestvm.host.scene.SceneView;

/**
 * Minimal main-thread boundary used by MCP automation. The implementation is
 * supplied by the shell; MCP does not need a concrete Activity reference.
 */
public interface SessionGateway {
    boolean isFinishing();

    boolean isDestroyed();

    void runOnUiThread(Runnable action);

    android.os.Looper getMainLooper();

    Window getWindow();

    ApkCatalog mcpCatalog();

    boolean mcpIsRunning();

    boolean mcpIsSessionMode();

    boolean mcpGuestAvailable();

    String mcpActiveApkPath();

    String mcpActivePackageName();

    String mcpActiveLabel();

    String mcpActiveVersionName();

    long mcpActiveVersionCode();

    int mcpGuestWidth();

    int mcpGuestHeight();

    View mcpGuestRoot();

    SceneView mcpSceneView();

    boolean showIme();

    boolean hideIme();

    boolean applySystemUiRequest(int kind, int first, int second);

    void mcpLaunchApk(String filename);

    void mcpLaunchApkActivity(String filename, String activityClass);

    void mcpStopSession();
}
