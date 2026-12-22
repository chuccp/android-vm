package com.dexvm.host.runtime;

import android.view.View;
import android.view.Window;

import com.dexvm.host.catalog.ApkCatalog;
import com.dexvm.host.scene.GuestSceneView;

/**
 * Minimal main-thread boundary used by MCP automation. The implementation is
 * supplied by the shell; MCP does not need a concrete Activity reference.
 */
public interface GuestSessionGateway {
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

    GuestSceneView mcpSceneView();

    boolean showIme();

    boolean hideIme();

    boolean applySystemUiRequest(int kind, int first, int second);

    void mcpLaunchApk(String filename);

    void mcpStopSession();
}
