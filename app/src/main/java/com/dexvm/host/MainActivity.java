package com.dexvm.host;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.util.List;

/**
 * 宿主入口（Android 原生 View；v1 桌面信息架构）。
 *
 * 桌面：已导入应用（files/apps/*.apk）网格 + "+" 导入瓦片；无应用时只有 "+"。
 * 打开：guest 应用经自研 VM 启动——启动/考卷过程实时显示进度日志（轮询
 *       nativeGetRunProgress），有首帧时桥接物化为宿主真 View 树。
 * 导入：SAF 仅选择文件；APK 必须经设备内 MCP HTTP 服务安装到应用目录。
 *
 * 测试路径：将待测 APK 放入应用网格，点击后走与生产应用相同的
 * 生命周期、首帧和常驻会话链路。
 */
public class MainActivity extends Activity {
    private static final String TAG = "DexVmExam";
    private static final String TAG_OPEN = "DexVmOpen";
    private static final int REQ_IMPORT = 7001;
    private static final String STATE_APK_PATH = "active_apk_path";

    // v1 桌面配色
    private static final int COLOR_BG_BOTTOM = HostTheme.BG_BOTTOM;
    private static final int COLOR_CARD = HostTheme.CARD;
    private static final int COLOR_CARD_SOFT = HostTheme.CARD_SOFT;
    private static final int COLOR_TEXT = HostTheme.TEXT;
    private static final int COLOR_TEXT_SECONDARY = HostTheme.TEXT_SECONDARY;
    private static final int COLOR_ACCENT = HostTheme.ACCENT;
    private static final int COLOR_DIAG_BG = HostTheme.DIAG_BG;
    private static final int COLOR_DIAG_TEXT = HostTheme.DIAG_TEXT;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private List<ApkEntry> apps;
    ApkCatalog apkCatalog;
    ApkCatalogController catalogController;
    private HostDiagnosticsController diagnosticsController;

    // 桌面
    private View desktopView;

    // 运行页
    private View runningView;
    private TextView runStatusView;
    private TextView runLogView;
    private ScrollView runLogScroll;
    private FrameLayout guestSlot;
    private View runningHeaderView;
    private TextView guestActionTitle;
    private FrameLayout guestCardView;
    String activeApkPath;
    String activePackageName = "";
    String activeLabel = "";
    String activeVersionName = "";
    long activeVersionCode;
    volatile boolean running = false;
    // 常驻会话面（打开 app 后保持 VM 存活：增量帧 + 点击回灌）
    boolean sessionMode = false;
    private boolean sessionExitRequested = false;
    GuestSurfaceHost surfaceHost;
    private HostShell hostShell;
    private GuestViewportController viewportController;
    private GuestPresentationController presentation;
    private GuestSessionPump sessionPump;
    private ActivitySessionGateway sessionGateway;
    private volatile boolean destroyed = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        sessionGateway = new ActivitySessionGateway(this);
        HostApplication.from(this).sessionCoordinator().attach(sessionGateway);
        try {
            startService(new Intent(this, McpServerService.class));
        } catch (Throwable error) {
            Log.e(TAG_OPEN, "MCP HTTP service start failed", error);
        }
        apkCatalog = HostApplication.catalog(this);
        catalogController = new ApkCatalogController(this, apkCatalog);
        apps = catalogController.entries();
        diagnosticsController = new HostDiagnosticsController(
                this, catalogController, new HostDiagnosticsController.Listener() {
                    @Override
                    public boolean isRunning() {
                        return running;
                    }

                    @Override
                    public void beginRun(String title, String status) {
                        guestSlot.removeAllViews();
                        running = true;
                        presentation.showRunning(title, status);
                        NativeBridge.nativeClearRunProgress();
                        runLogView.setText("");
                        startProgressPoll();
                    }

                    @Override
                    public void finishRun(String label, String report) {
                        MainActivity.this.finishRun(label, report);
                    }
                });
        HostApplication.from(this).startHostWorkers();
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        buildUi();
        presentation = new GuestPresentationController(
                this, hostShell, surfaceHost, () -> running, () -> sessionMode);
        viewportController = new GuestViewportController(
                this, (View) guestCardView.getParent(), surfaceHost,
                new GuestViewportController.Listener() {
                    @Override
                    public void showSplash(ApkEntry entry) {
                        presentation.showSplash(entry);
                    }

                    @Override
                    public void startSession(String apkPath, String label) {
                        startGuestSession(apkPath, label);
                    }
                });
        sessionPump = new GuestSessionPump(() -> running, new GuestSessionPump.Listener() {
            @Override
            public void onFrames(byte[] frames) {
                applySessionFrames(frames);
            }

            @Override
            public void onProgressTick() {
                presentation.onProgressTick();
            }

            @Override
            public void onError(String message, Throwable error) {
                presentation.appendError(message + ": " + error);
            }
        });
        refreshApps();
        if (savedInstanceState != null) {
            activeApkPath = savedInstanceState.getString(STATE_APK_PATH);
        }
        restoreRunningSession();
        handleIntent(getIntent());
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        if (activeApkPath != null) {
            outState.putString(STATE_APK_PATH, activeApkPath);
        }
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        HostApplication.from(this).sessionCoordinator().detach(sessionGateway);
        stopProgressPoll();
        stopSessionPoll();
        PopupMenuBridge.dismissAll();
        releaseSessionUi();
        super.onDestroy();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        handleIntent(intent);
    }

    @Override
    public void onBackPressed() {
        if (running) {
            if (sessionMode) {
                requestSessionExit();
            } else {
                Toast.makeText(this, "虚拟机运行中，请稍候…", Toast.LENGTH_SHORT).show();
            }
            return;
        }
        if (runningView != null && runningView.getVisibility() == View.VISIBLE) {
            showDesktop();
            return;
        }
        super.onBackPressed();
    }

    /** 常驻会话退出：置停止标志，会话线程返回后回桌面。 */
    void requestSessionExit() {
        sessionExitRequested = true;
        runStatusView.setText("正在退出…");
        Toast.makeText(this, "正在退出应用…", Toast.LENGTH_SHORT).show();
        try {
            NativeBridge.nativeSessionStop();
        } catch (Throwable error) {
            presentation.appendError("停止会话失败: " + error);
        }
    }

    // =====================================================================
    // 界面骨架
    // =====================================================================

    private void buildUi() {
        hostShell = new HostShell(this, apps, activeApkPath,
                () -> viewportController != null && viewportController.isLandscape(),
                new HostShell.Delegate() {
            @Override
            public void openApp(ApkEntry entry) {
                openGuestApp(entry);
            }

            @Override
            public void importApk() {
                startImport();
            }

            @Override
            public void removeApp(ApkEntry entry) {
                confirmRemove(entry);
            }

            @Override
            public void onBackRequested() {
                if (running) {
                    if (sessionMode) {
                        requestSessionExit();
                    } else {
                        Toast.makeText(MainActivity.this, "虚拟机运行中，请稍候…",
                                Toast.LENGTH_SHORT).show();
                    }
                    return;
                }
                showDesktop();
            }

            @Override
            public void toggleLog() {
                presentation.toggleLog();
            }

            @Override
            public boolean canResizeSurface() {
                return running && sessionMode;
            }

            @Override
            public void onFirstFrame() {
                runStatusView.setText("运行中");
                presentation.showGuestContent();
            }

            @Override
            public void onSurfaceError(String message, Throwable error) {
                presentation.appendError(message + ": " + error);
            }
        });
        desktopView = hostShell.desktopView;
        runningView = hostShell.runningView;
        runStatusView = hostShell.runStatusView;
        runLogView = hostShell.runLogView;
        runLogScroll = hostShell.runLogScroll;
        guestSlot = hostShell.guestSlot;
        guestActionTitle = hostShell.guestActionTitle;
        guestCardView = hostShell.guestCardView;
        surfaceHost = hostShell.surfaceHost;
    }

    private void showDesktop() {
        if (!running) releaseSessionUi();
        presentation.exitFullscreen();
        runningView.setVisibility(View.GONE);
        desktopView.setVisibility(View.VISIBLE);
        refreshApps();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) presentation.hideSystemBarsIfRunning();
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        if (guestSlot != null) guestSlot.post(() -> guestSlot.requestLayout());
    }

    private void releaseSessionUi() {
        presentation.exitFullscreen();
        if (surfaceHost != null) surfaceHost.clear();
        sessionMode = false;
        sessionExitRequested = false;
        presentation.resetSession();
        if (viewportController != null) viewportController.reset();
        activePackageName = "";
        activeLabel = "";
        activeVersionName = "";
        activeVersionCode = 0;
    }

    private void refreshApps() {
        catalogController.refresh(() -> {
            hostShell.notifyAppsChanged(apps.size());
        });
    }

    private void startImport() {
        catalogController.startImport(REQ_IMPORT);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_IMPORT || resultCode != RESULT_OK || data == null) return;
        catalogController.handleImportResult(data, message -> {
            Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
            refreshApps();
        });
    }

    private void confirmRemove(ApkEntry app) {
        catalogController.confirmRemove(app, this::refreshApps);
    }

    // =====================================================================
    // 打开 guest 应用（自研 VM 启动；实时日志）
    // =====================================================================

    void openGuestApp(final ApkEntry app) {
        if (running) {
            Toast.makeText(this, "已有应用运行中", Toast.LENGTH_SHORT).show();
            return;
        }
        final String apkPath = app.apk.getAbsolutePath();
        activeApkPath = apkPath;
        activePackageName = app.packageName;
        activeLabel = app.label;
        activeVersionName = app.versionName;
        activeVersionCode = app.versionCode;
        final String label = app.label;
        surfaceHost.clear();
        surfaceHost.setApkPath(apkPath);
        // 所有导入的 app 都走「生命周期 + 首帧 + 常驻会话」：知乎等真实 app 的
        // 启动链与测试 app 同一条语义链（Application→providers→Activity→首帧），
        // 首帧经 UI 桥接出画，会话内消息泵/点击回灌持续生效。
        // 调试：intent 传 trace_prefix 时开启 guest 方法入口 trace（默认关闭）。
        try {
            String trace = getIntent() != null
                    ? getIntent().getStringExtra("trace_prefix") : null;
            NativeBridge.nativeSetGuestTrace(trace == null ? "" : trace);
        } catch (Throwable ignored) {
        }
        sessionMode = true;
        sessionExitRequested = false;
        viewportController.applyOrientation(apkPath);
        presentation.enterFullscreen();
        running = true;
        presentation.showRunning(label, "启动中…");
        if (guestActionTitle != null) guestActionTitle.setText(label);
        NativeBridge.nativeClearRunProgress();
        runLogView.setText("");
        presentation.clearRunText();
        startProgressPoll();
        startSessionPoll();
        // 宿主传感器桥：SensorManager 注册要求 Looper 线程（宿主主线程，幂等）。
        // guest lib android.hardware.SensorManager 轮询消费真数据。
        try {
            SensorBridge.start(this);
        } catch (Throwable ignored) {
        }
        // 宿主通知桥：guest 通知请求 -> 宿主真 NotificationManager 下发。
        try {
            NotificationBridge.start(this);
        } catch (Throwable ignored) {
        }
        // 宿主 Toast 桥：guest Toast.show() -> 宿主真 Toast 提示。
        try {
            ToastBridge.start(this);
        } catch (Throwable ignored) {
        }
        try {
            HostUiBridge.start();
        } catch (Throwable ignored) {
        }
        // 宿主弹层桥：guest PopupMenu.show() -> 宿主真 PopupMenu（锚点按
        // guest mId 解析到物化视图；点击/关闭经 nativeDispatchPopupEvent 回灌）。
        try {
            PopupMenuBridge.start(this, surfaceHost::findViewByGuestId);
        } catch (Throwable ignored) {
        }
        // 等 guestSlot 尺寸收敛后按内容区宽高比确定 guest 逻辑窗口高度：
        // 固定 540x960 铺到 4xx x 9xx 的内容区会按 x/y 独立缩放，字体被
        // 纵向拉长。窗口比例 = 内容区比例后才能等比铺满。
        viewportController.startWhenReady(app, apkPath, label);
    }

    private void restoreRunningSession() {
        try {
            if (!NativeBridge.nativeSessionIsRunning()) return;
        } catch (Throwable ignored) {
            return;
        }
        sessionMode = true;
        sessionExitRequested = false;
        presentation.enterFullscreen();
        running = true;
        presentation.showRunning("恢复会话", "正在恢复画面…");
        startProgressPoll();
        attachBridgeIfAvailable();
        startSessionPoll();
    }

    private void startGuestSession(final String apkPath, final String label) {
        new Thread(() -> {
            String report;
            try {
                TlsBridge.start();  // 幂等（桥接线程异常退出时兜底重启）
                HostServiceSnapshot.push(this);
                String runtimeDex = AssetInstaller.install(this, "runtime.dex");
                report = NativeBridge.nativeRunApkSession(runtimeDex, apkPath);
            } catch (Throwable t) {
                report = "error: " + t;
            }
            final String result = report;
            DiagnosticsRunner.log(TAG_OPEN, result, "RUN DONE");
            handler.post(() -> finishRun(label, result));
        }, "dexvm-open").start();
    }

    private void finishRun(String label, String result) {
        if (destroyed) return;
        running = false;
        stopProgressPoll();
        stopSessionPoll();
        presentation.onProgressTick();
        boolean wasSession = sessionMode;
        runStatusView.setText(result.startsWith("OK") ? (wasSession ? "已退出" : "已出画") : "已结束");
        if (!wasSession || surfaceHost == null || !surfaceHost.isAvailable()) {
            // 非会话，或会话未出帧（失败/未拉到）：一次性首帧快照回落
            attachBridgeIfAvailable();
        }
        // 报告追加到日志尾部（完整内容同时已写 logcat）
        runLogView.append("\n== 结果 ==\n" + result + "\n");
        if (result != null && !result.startsWith("OK")) {
            presentation.appendError(result);
        }
        if (wasSession && sessionExitRequested) {
            sessionMode = false;
            showDesktop();
            return;
        }
        if (surfaceHost != null && surfaceHost.isAvailable()) {
            presentation.showGuestContent();
        } else {
            presentation.showLogContent();
        }
        final Runnable scroll = () ->
                runLogScroll.scrollTo(0, runLogView.getBottom());
        handler.post(scroll);
    }

    // ---- 常驻会话帧拉取（full 基线 + patch 增量；点击由 materializer 回灌）----

    private void startSessionPoll() {
        sessionPump.startSessionPolling();
    }

    private void stopSessionPoll() {
        if (sessionPump != null) sessionPump.stopSessionPolling();
    }

    private void applySessionFrames(byte[] blob) {
        if (surfaceHost != null) surfaceHost.applyFrames(blob);
    }

    private void attachBridgeIfAvailable() {
        if (surfaceHost != null) surfaceHost.attachSnapshot();
    }

    // ---- 进度轮询（VM/考卷线程写，互斥快照；UI 400ms 刷新）----

    private void startProgressPoll() {
        sessionPump.startProgressPolling();
    }

    private void stopProgressPoll() {
        if (sessionPump != null) sessionPump.stopProgressPolling();
    }

    // =+
    // 设备考卷入口（intent 契约保持）
    // =====================================================================

    private void handleIntent(Intent intent) {
        diagnosticsController.handleIntent(intent);
    }

}
