package com.dexvm.host;

import android.view.View;
import android.view.Window;

/**
 * Minimal main-thread boundary used by MCP automation. The implementation is
 * supplied by the shell; MCP does not need a concrete Activity reference.
 */
interface GuestSessionGateway {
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

    UiBridgeMaterializer mcpMaterializer();

    boolean showIme();

    boolean hideIme();

    void mcpLaunchApk(String filename);

    void mcpStopSession();
}
