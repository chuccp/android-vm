package com.dexvm.host.ui;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.TextView;
import android.widget.Toast;

import com.dexvm.host.HostApplication;
import com.dexvm.host.NativeBridge;
import com.dexvm.host.catalog.ApkCatalog;
import com.dexvm.host.catalog.ApkCatalogController;
import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.runtime.BridgeBoot;
import com.dexvm.host.diagnostics.DiagnosticsRunner;
import com.dexvm.host.diagnostics.HostDiagnosticsController;
import com.dexvm.host.mcp.McpServerService;
import com.dexvm.host.platform.HostObjectBridge;
import com.dexvm.host.platform.NotificationBridge;
import com.dexvm.host.platform.PopupMenuBridge;
import com.dexvm.host.platform.SensorBridge;
import com.dexvm.host.platform.TlsBridge;
import com.dexvm.host.platform.ToastBridge;
import com.dexvm.host.runtime.GuestAppTask;
import com.dexvm.host.runtime.GuestSessionPump;
import com.dexvm.host.runtime.GuestSurfaceHost;
import com.dexvm.host.runtime.HostServiceSnapshot;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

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
    GuestPresentationController presentation;
    private GuestSessionPump sessionPump;
    private ActivitySessionGateway sessionGateway;
    private volatile boolean destroyed = false;
    private final Map<String, GuestAppTask> guestTasks = new LinkedHashMap<>();
    volatile GuestAppTask activeTask;
    private GuestAppTask pendingTask;
    private final Runnable catalogChangeListener = () ->
            handler.post(() -> {
                if (!destroyed && hostShell != null) refreshApps();
            });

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
                        presentation.clearRunText();
                        startProgressPoll();
                    }

                    @Override
                    public void finishRun(String label, String report) {
                        MainActivity.this.finishRun(label, report);
                    }
                });
        // UI 桥接恢复：HostUiBridge.install 会同时装好 HostObjectBridge，并缓存
        // 宿主 Activity/main Handler（宿主 UI 操作与 main-thread 投递的落点）。
        com.dexvm.host.platform.HostUiBridge.install(this);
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
                        if (activeTask != null) startOrResumeGuestTask(activeTask);
                    }
                });
        sessionPump = new GuestSessionPump(() -> running,
                () -> activeTask == null ? 0 : activeTask.processId,
                new GuestSessionPump.Listener() {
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
        apkCatalog.addChangeListener(catalogChangeListener);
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
        if (apkCatalog != null) apkCatalog.removeChangeListener(catalogChangeListener);
        HostApplication.from(this).sessionCoordinator().detach(sessionGateway);
        stopProgressPoll();
        stopSessionPoll();
        for (GuestAppTask task : guestTasks.values()) {
            int id = task.processId;
            if (id > 0) {
                try {
                    NativeBridge.nativeStopAppProcess(id);
                } catch (Throwable ignored) {
                }
            }
        }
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
        if (hostShell != null && hostShell.handleSettingsBack()) return;
        // 顶层 Dialog/PopupWindow（如底部登录 sheet）优先消费 BACK。
        if (runningView instanceof com.dexvm.host.scene.GuestSceneView
                && ((com.dexvm.host.scene.GuestSceneView) runningView)
                .dismissTopOverlayByBack()) {
            return;
        }
        if (runningView != null && runningView.getVisibility() == View.VISIBLE) {
            showDesktop();
            return;
        }
        super.onBackPressed();
    }

    /** 边框控制条“返回”：向前台 guest 注入 Android BACK 键，由 guest 自己消费。 */
    private void dispatchGuestBack() {
        if (runningView == null || runningView.getVisibility() != View.VISIBLE
                || !running || activeTask == null || !activeTask.hasLiveProcess()) {
            return;
        }
        if (runningView instanceof com.dexvm.host.scene.GuestSceneView
                && ((com.dexvm.host.scene.GuestSceneView) runningView)
                .dismissTopOverlayByBack()) {
            return;
        }
        try {
            long now = SystemClock.uptimeMillis();
            NativeBridge.nativeDispatchKeyEvent(
                    KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK, 0, now, now,
                    0, -1, 0, InputDevice.SOURCE_KEYBOARD, 0);
            NativeBridge.nativeDispatchKeyEvent(
                    KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK, 0, now, now + 10,
                    0, -1, 0, InputDevice.SOURCE_KEYBOARD, 0);
        } catch (Throwable error) {
            presentation.appendError("注入 BACK 键失败: " + error);
        }
    }

    /** 边框控制条“切换”：最近任务列表（VM 内部多会话互切，不冷启动）。 */
    private void showRecentsSwitcher() {
        final List<GuestAppTask> tasks = new ArrayList<>();
        for (GuestAppTask task : guestTasks.values()) {
            if (isTaskAlive(task)) tasks.add(task);
        }
        if (tasks.isEmpty()) {
            showDesktop();
            return;
        }
        // 当前前台任务排第一。
        GuestAppTask current = activeTask;
        if (current != null && tasks.remove(current)) tasks.add(0, current);
        String[] labels = new String[tasks.size()];
        for (int i = 0; i < tasks.size(); i++) {
            GuestAppTask t = tasks.get(i);
            boolean isCurrent = t == activeTask && running
                    && runningView != null && runningView.getVisibility() == View.VISIBLE;
            String suffix = isCurrent ? "（当前）"
                    : ("starting".equals(t.state) ? "（启动中）" : "（后台运行中）");
            labels[i] = t.entry.label + suffix;
        }
        new AlertDialog.Builder(this)
                .setTitle("最近任务")
                .setItems(labels, (dialog, which) -> {
                    GuestAppTask chosen = tasks.get(which);
                    if (chosen.hasLiveProcess()) {
                        resumeBackgroundTask(chosen);
                    } else if (isTaskAlive(chosen)) {
                        showDesktop();
                    }
                })
                .setNegativeButton("关闭", null)
                .show();
    }

    /** 常驻会话退出：置停止标志，会话线程返回后回桌面。 */
    void requestSessionExit() {
        sessionExitRequested = true;
        runStatusView.setText("正在退出…");
        Toast.makeText(this, "正在退出应用…", Toast.LENGTH_SHORT).show();
        try {
            GuestAppTask task = activeTask;
            if (task != null) {
                task.stopRequested = true;
                task.state = "stopping";
                if (task.processId > 0) {
                    NativeBridge.nativeStopAppProcess(task.processId);
                }
            } else {
                NativeBridge.nativeSessionStop();
            }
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
            public boolean isAppBackgroundRunning(ApkEntry entry) {
                return MainActivity.this.isAppBackgroundRunning(entry);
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
                    showDesktop();
                    return;
                }
                showDesktop();
            }

            @Override
            public void onGuestBackPressed() {
                dispatchGuestBack();
            }

            @Override
            public void onHomePressed() {
                showDesktop();
            }

            @Override
            public void onRecentsPressed() {
                showRecentsSwitcher();
            }

            @Override
            public boolean canResizeSurface() {
                return running && sessionMode;
            }

            @Override
            public void onFirstFrame() {
                if (activeTask != null) activeTask.state = "running";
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
        guestSlot = hostShell.guestSlot;
        guestActionTitle = hostShell.guestActionTitle;
        guestCardView = hostShell.guestCardView;
        surfaceHost = hostShell.surfaceHost;
    }

    private void showDesktop() {
        if (hostShell != null) hostShell.closeSettings();
        if (!running) releaseSessionUi();
        presentation.exitFullscreen();
        runningView.setVisibility(View.GONE);
        desktopView.setVisibility(View.VISIBLE);
        presentation.showDesktop();
        if (hostShell != null) hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
        refreshApps();
    }

    private boolean isTaskAlive(GuestAppTask task) {
        if (task == null) return false;
        String state = task.state;
        if ("stopping".equals(state) || "stopped".equals(state) || "failed".equals(state)) {
            return false;
        }
        return "starting".equals(state) || task.hasLiveProcess();
    }

    private boolean isAppBackgroundRunning(ApkEntry entry) {
        if (entry == null || entry.apk == null) return false;
        GuestAppTask task = guestTasks.get(entry.apk.getAbsolutePath());
        if (!isTaskAlive(task)) return false;
        boolean foreground = running && activeTask == task
                && runningView != null && runningView.getVisibility() == View.VISIBLE;
        return !foreground;
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) presentation.reapplySystemBarsIfRunning();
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
            hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
        });
    }

    private int liveTaskCount() {
        int count = 0;
        for (GuestAppTask task : guestTasks.values()) {
            if (isTaskAlive(task)) count++;
        }
        return count;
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
        GuestAppTask task = guestTasks.get(app.apk.getAbsolutePath());
        if (task != null && ("starting".equals(task.state) || task.hasLiveProcess())) {
            new AlertDialog.Builder(this)
                    .setTitle(app.label)
                    .setItems(new CharSequence[]{"停止运行"},
                            (dialog, which) -> stopGuestTask(task))
                    .show();
            return;
        }
        catalogController.confirmRemove(app, this::refreshApps);
    }

    private void stopGuestTask(GuestAppTask task) {
        if (task == null) return;
        task.stopRequested = true;
        task.state = "stopping";
        if (activeTask == task) {
            requestSessionExit();
        } else if (task.processId > 0) {
            NativeBridge.nativeStopAppProcess(task.processId);
        }
        if (hostShell != null) hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
        refreshApps();
    }

    // =====================================================================
    // 打开 guest 应用（自研 VM 启动；实时日志）
    // =====================================================================

    void openGuestApp(final ApkEntry app) {
        if (app == null || app.apk == null) return;
        String key = app.apk.getAbsolutePath();
        GuestAppTask task = guestTasks.get(key);
        if (task == null) {
            task = new GuestAppTask(app);
            guestTasks.put(key, task);
        }
        // 多会话（VM 内部多 AppProcess）：任何已存在的后台任务都保留进程/VM 状态。
        // 点击其图标只做“挂起当前前台会话 + 激活并恢复目标任务”，不停止任何进程。
        if (task.hasLiveProcess()) {
            resumeBackgroundTask(task);
            return;
        }
        // 冷启动新任务前，把当前前台会话协作挂起到后台（不销毁）。
        suspendActiveForSwitch(task);
        activateGuestTask(task);
    }

    /** 切走当前前台会话：协作挂起其 guest 线程（保留全部 VM/UI 状态）。 */
    private void suspendActiveForSwitch(GuestAppTask next) {
        GuestAppTask prev = activeTask;
        if (prev == null || prev == next) return;
        if (!prev.hasLiveProcess()) {
            prev.state = "stopped";
            prev.processId = 0;
            guestTasks.remove(prev.apkPath(), prev);
            return;
        }
        try {
            NativeBridge.nativeSuspendAppProcess(prev.processId);
        } catch (Throwable error) {
            presentation.appendError("挂起后台会话失败: " + error);
        }
        if (!"starting".equals(prev.state)) prev.state = "running";
    }

    /** 从桌面/其他应用切回后台中的 Guest 任务：保留现有进程与 VM 状态。 */
    private void resumeBackgroundTask(final GuestAppTask task) {
        if (task == null || !task.hasLiveProcess()) return;
        final ApkEntry app = task.entry;
        final GuestAppTask prev = activeTask;
        if (prev != null && prev != task && prev.hasLiveProcess()) {
            try {
                NativeBridge.nativeSuspendAppProcess(prev.processId);
            } catch (Throwable error) {
                presentation.appendError("挂起后台会话失败: " + error);
            }
        }
        activeTask = task;
        activeApkPath = app.apk.getAbsolutePath();
        activePackageName = app.packageName;
        activeLabel = app.label;
        activeVersionName = app.versionName;
        activeVersionCode = app.versionCode;
        sessionMode = true;
        sessionExitRequested = false;
        running = true;
        final boolean wasStarting = "starting".equals(task.state);
        try {
            surfaceHost.setApkPath(app.apk.getAbsolutePath());
            surfaceHost.setProcessId(task.processId);
            NativeBridge.nativeSetActiveAppProcess(task.processId);
            NativeBridge.nativeSetAppProcessWindowSize(
                    task.processId, surfaceHost.windowWidth(), surfaceHost.windowHeight());
            NativeBridge.nativeRequestAppProcessSnapshot(task.processId);
            NativeBridge.nativeResumeAppProcess(task.processId);
        } catch (Throwable ignored) {
        }
        if (viewportController != null) viewportController.applyOrientation(app.apk.getAbsolutePath());
        presentation.resumeBackgroundGuest(app.label);
        if (wasStarting && runStatusView != null) runStatusView.setText("启动中…");
        startProgressPoll();
        startSessionPoll();
        if (hostShell != null) hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
        refreshApps();
    }

    private void activateGuestTask(final GuestAppTask task) {
        activeTask = task;
        if (hostShell != null) hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
        final ApkEntry app = task.entry;
        final String apkPath = app.apk.getAbsolutePath();
        activeApkPath = apkPath;
        activePackageName = app.packageName;
        activeLabel = app.label;
        activeVersionName = app.versionName;
        activeVersionCode = app.versionCode;
        final String label = app.label;
        surfaceHost.clear();
        surfaceHost.setProcessId(task.processId);
        surfaceHost.setApkPath(apkPath);
        try {
            String trace = getIntent() != null
                    ? getIntent().getStringExtra("trace_prefix") : null;
            NativeBridge.nativeSetGuestTrace(trace == null ? "" : trace);
        } catch (Throwable ignored) {
        }
        sessionMode = true;
        sessionExitRequested = false;
        viewportController.applyOrientation(apkPath);
        presentation.resetGuestSystemBars();
        presentation.enterFullscreen();
        running = true;
        presentation.showRunning(label,
                task.hasLiveProcess() ? "恢复中…" : "启动中…");
        if (guestActionTitle != null) guestActionTitle.setText(label);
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
        // 宿主弹层桥：guest PopupMenu.show() -> 宿主真 PopupMenu（锚点按
        // guest mId 解析到物化视图；点击/关闭经 nativeDispatchPopupEvent 回灌）。
        try {
            PopupMenuBridge.start(this, surfaceHost::findPopupAnchor);
        } catch (Throwable ignored) {
        }
        viewportController.startWhenReady(app, apkPath, label);
    }

    private void startOrResumeGuestTask(final GuestAppTask task) {
        task.windowWidth = surfaceHost.windowWidth();
        task.windowHeight = surfaceHost.windowHeight();
        int id = task.processId;
        if (id > 0 && task.hasLiveProcess()) {
            NativeBridge.nativeSetActiveAppProcess(id);
            NativeBridge.nativeSetAppProcessWindowSize(
                    id, task.windowWidth, task.windowHeight);
            NativeBridge.nativeRequestAppProcessSnapshot(id);
            surfaceHost.setProcessId(id);
            startProgressPoll();
            startSessionPoll();
            return;
        }
        startGuestSession(task);
    }

    private void restoreRunningSession() {
        try {
            if (!NativeBridge.nativeSessionIsRunning()) return;
        } catch (Throwable ignored) {
            return;
        }
        sessionMode = true;
        sessionExitRequested = false;
        running = true;
        showDesktop();
        startProgressPoll();
        attachBridgeIfAvailable();
        startSessionPoll();
    }

    private void startGuestSession(final GuestAppTask task) {
        if ("starting".equals(task.state) || "stopping".equals(task.state)) {
            return;
        }
        task.state = "starting";
        final String apkPath = task.apkPath();
        final String label = task.entry.label;
        new Thread(null, () -> {
            String report;
            int processId = 0;
            try {
                TlsBridge.start();  // 幂等（桥接线程异常退出时兜底重启）
                com.dexvm.host.platform.HostObjectBridge.warmUp();
                HostServiceSnapshot.push(this);
                String runtimeDex = BridgeBoot.resolve(this);
                Log.i(TAG_OPEN, "boot dex=" + runtimeDex);
                processId = NativeBridge.nativeCreateAppProcess(
                        MainActivity.this, runtimeDex, apkPath);
                if (processId <= 0) throw new IllegalStateException("无法创建 VM 应用进程");
                task.processId = processId;
                NativeBridge.nativeSetAppProcessWindowSize(
                        processId, task.windowWidth, task.windowHeight);
                if (task.stopRequested || "stopping".equals(task.state)) {
                    NativeBridge.nativeReleaseAppProcess(processId);
                    processId = 0;
                    report = "OK stopped";
                } else {
                    final int createdId = processId;
                    handler.post(() -> {
                        if (destroyed) return;
                        if (task.stopRequested || "stopping".equals(task.state)) {
                            // 启动过程中已被用户停止：进程一经创建就补发停止。
                            NativeBridge.nativeStopAppProcess(createdId);
                            return;
                        }
                        if (activeTask == task) {
                            surfaceHost.setProcessId(createdId);
                            NativeBridge.nativeSetActiveAppProcess(createdId);
                            surfaceHost.setProcessId(createdId);
                            startSessionPoll();
                        }
                        // 若创建期间用户已切到另一个 app：本会话在后台继续启动，
                        // 不抢 active；切回时由 resumeBackgroundTask 恢复/请求全量快照。
                    });
                    report = NativeBridge.nativeRunAppProcess(processId, runtimeDex, apkPath);
                }
            } catch (Throwable t) {
                report = "error: " + t;
            }
            final String result = report;
            final int completedId = processId;
            DiagnosticsRunner.log(TAG_OPEN, result, "RUN DONE");
            handler.post(() -> finishGuestTask(task, completedId, result));
        }, "dexvm-app-" + label, 32L * 1024 * 1024).start();
    }

    private void finishGuestTask(GuestAppTask task, int processId, String result) {
        task.state = result != null && result.startsWith("OK") ? "stopped" : "failed";
        task.report = result == null ? "" : result;
        boolean wasActive = activeTask == task;
        GuestAppTask next = wasActive ? pendingTask : null;
        if (wasActive) pendingTask = null;
        boolean guestSelfExited = false;
        boolean guestRelaunchRequested = false;
        if (processId > 0) {
            try {
                guestSelfExited = NativeBridge.nativeAppProcessSelfExited(processId);
            } catch (Throwable ignored) {
            }
            try {
                guestRelaunchRequested =
                        NativeBridge.nativeAppProcessRelaunchRequested(processId);
            } catch (Throwable ignored) {
            }
        }
        // AOSP 语义：进程先 startActivity 再 killProcess(self)（崩溃恢复/Welcome
        // 热重启）时，系统会在新进程中拉起挂起的 Activity。宿主此时自动重新冷启
        // 该应用，而不是停在旧进程最后一帧（旧帧已冻结，点击无响应）。
        boolean autoRelaunch = guestSelfExited && guestRelaunchRequested && wasActive;
        if (guestSelfExited && wasActive && !autoRelaunch) {
            // 应用内 Process.killProcess(self) / System.exit：进程终止即离开前台回到桌面。
            sessionExitRequested = true;
        }
        if (!destroyed && wasActive && !autoRelaunch) finishRun(task.entry.label, result);
        if (processId > 0) {
            try {
                NativeBridge.nativeReleaseAppProcess(processId);
            } catch (Throwable ignored) {
            }
        }
        task.processId = 0;
        guestTasks.remove(task.apkPath(), task);
        if (!destroyed && wasActive && autoRelaunch) {
            activeTask = null;
            GuestAppTask relaunched = new GuestAppTask(task.entry);
            guestTasks.put(relaunched.apkPath(), relaunched);
            activateGuestTask(relaunched);
            if (hostShell != null) {
                hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
            }
            refreshApps();
            return;
        }
        if (!destroyed && hostShell != null) {
            hostShell.notifyAppsChanged(apps.size(), liveTaskCount());
        }
        if (!destroyed) refreshApps();
        if (!destroyed && wasActive && next != null) {
            activeTask = null;
            activateGuestTask(next);
        }
    }

    private void finishRun(String label, String result) {
        if (destroyed) return;
        if (result == null) result = "";
        running = false;
        stopProgressPoll();
        stopSessionPoll();
        presentation.onProgressTick();
        boolean wasSession = sessionMode;
        runStatusView.setText(result.startsWith("OK") ? (wasSession ? "已退出" : "已出画") : "已结束");
        if (!wasSession || surfaceHost == null || !surfaceHost.isAvailable()) {
            attachBridgeIfAvailable();
        }
        if (!result.startsWith("OK")) {
            presentation.appendError(result);
        }
        presentation.appendResult(result);
        if (wasSession && sessionExitRequested) {
            sessionMode = false;
            showDesktop();
            return;
        }
        if (surfaceHost != null && surfaceHost.isAvailable()) {
            presentation.showGuestContent();
        } else {
            presentation.showStandaloneLog();
        }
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
