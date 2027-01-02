package com.nestvm.host.ui;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothA2dp;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothHeadset;
import android.content.BroadcastReceiver;
import android.content.ComponentCallbacks2;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.media.AudioManager;
import android.os.Build;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.TextView;
import android.widget.Toast;

import com.nestvm.host.HostApplication;
import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkCatalog;
import com.nestvm.host.catalog.ApkCatalogController;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.catalog.AppShortcut;
import com.nestvm.host.runtime.BridgeBoot;
import com.nestvm.host.diagnostics.DiagnosticsRunner;
import com.nestvm.host.diagnostics.HostDiagnosticsController;
import com.nestvm.host.mcp.McpServerService;
import com.nestvm.host.platform.HostObjectBridge;
import com.nestvm.host.platform.NotificationBridge;
import com.nestvm.host.platform.PopupMenuBridge;
import com.nestvm.host.platform.SensorBridge;
import com.nestvm.host.platform.TlsBridge;
import com.nestvm.host.platform.ToastBridge;
import com.nestvm.host.runtime.AppTask;
import com.nestvm.host.runtime.AppTask.TaskState;
import com.nestvm.host.runtime.AppTaskManager;
import com.nestvm.host.runtime.SessionPump;
import com.nestvm.host.runtime.SurfaceHost;
import com.nestvm.host.runtime.HostServiceSnapshot;

import java.util.List;

/**
 * 宿主入口（Android 原生 View；v1 桌面信息架构）。
 *
 * 桌面：已导入应用（files/apps/*.apk）网格 + "+" 导入瓦片；无应用时只有 "+"。
 * 打开：guest 应用经 VM 启动——启动/考卷过程实时显示进度日志（轮询
 *       nativeGetRunProgress），有首帧时桥接物化为宿主真 View 树。
 * 导入：SAF 仅选择文件；APK 必须经设备内 MCP HTTP 服务安装到应用目录。
 *
 * 测试路径：将待测 APK 放入应用网格，点击后走与生产应用相同的
 * 生命周期、首帧和常驻会话链路。
 */
public class MainActivity extends Activity {
    private static final String TAG = "NestVmExam";
    private static final String TAG_OPEN = "NestVmOpen";
    private static final int REQ_IMPORT = 7001;
    private static final int REQ_BLUETOOTH_CONNECT = 7002;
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
    private BroadcastReceiver audioRouteReceiver;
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
    SurfaceHost surfaceHost;
    private HostShell hostShell;
    private HostViewportController viewportController;
    PresentationController presentation;
    private SessionPump sessionPump;
    private ActivitySessionGateway sessionGateway;
    private volatile boolean destroyed = false;
    private AppTaskManager taskManager;
    private RecentsSwitcher recentsSwitcher;
    private final Runnable catalogChangeListener = () ->
            handler.post(() -> {
                if (!destroyed && hostShell != null) refreshApps();
            });

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // 单核模拟器下宿主 UI 线程负责帧解码/提交/绘制，需要略高于普通
        // 后台线程，但不能用 -20：连续动画（骨架屏/下拉刷新）期间 -20 会
        // 让渲染线程独占 vCPU，把 guest 网络/解析线程饿死。这里对齐 AOSP
        // DISPLAY 优先级 -4（RenderThread 由系统设 -10），给后台留出 CPU。
        try {
            Process.setThreadPriority(-4);
        } catch (Throwable ignored) {
        }
        taskManager = new AppTaskManager(new AppTaskManager.Listener() {
            @Override
            public Context context() {
                return MainActivity.this;
            }

            @Override
            public Handler handler() {
                return handler;
            }

            @Override
            public boolean isDestroyed() {
                return destroyed;
            }

            @Override
            public void onError(String message, Throwable error) {
                presentation.appendError(message + ": " + error);
            }

            @Override
            public void onProcessCreated(AppTask task, int processId) {
                if (destroyed) return;
                if (task == taskManager.getActiveTask()) {
                    surfaceHost.setProcessId(processId);
                    NativeBridge.nativeSetActiveAppProcess(processId);
                    startSessionPoll();
                }
            }

            @Override
            public void onTaskFinished(AppTask task, String result, boolean wasActive,
                                       boolean selfExited, boolean autoRelaunch,
                                       AppTask relaunched) {
                if (selfExited && wasActive && !autoRelaunch) sessionExitRequested = true;
                if (!destroyed && wasActive && !autoRelaunch) finishRun(task.entry.label, result);
                if (!destroyed && wasActive && autoRelaunch) {
                    activateGuestTask(relaunched);
                    if (hostShell != null) hostShell.notifyAppsChanged();
                    refreshApps();
                    return;
                }
                if (!destroyed && hostShell != null) hostShell.notifyAppsChanged();
                if (!destroyed) refreshApps();
            }

            @Override
            public void onSessionExitRequested() {
                requestSessionExit();
            }

            @Override
            public void onTasksChanged() {
                if (hostShell != null) hostShell.notifyAppsChanged();
            }
        });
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
        com.nestvm.host.platform.HostUiBridge.install(this);
        HostApplication.from(this).startHostWorkers();
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        buildUi();
        presentation = new PresentationController(
                this, hostShell, surfaceHost, () -> running, () -> sessionMode);
        viewportController = new HostViewportController(
                this, (View) guestCardView.getParent(), surfaceHost,
                new HostViewportController.Listener() {
                    @Override
                    public void showSplash(ApkEntry entry) {
                        presentation.showSplash(entry);
                    }

                    @Override
                    public void startSession(String apkPath, String label) {
                        if (taskManager.getActiveTask() != null) startOrResumeGuestTask(taskManager.getActiveTask());
                    }
                });
        sessionPump = new SessionPump(() -> running,
                () -> taskManager.getActiveTask() == null ? 0 : taskManager.getActiveTask().processId,
                new SessionPump.Listener() {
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
        registerAudioRouteReceiver();
        requestBluetoothConnectPermissionIfNeeded();
        restoreRunningSession();
        handleIntent(getIntent());
    }

    private void registerAudioRouteReceiver() {
        if (audioRouteReceiver != null) return;
        IntentFilter filter = new IntentFilter();
        filter.addAction(BluetoothAdapter.ACTION_STATE_CHANGED);
        filter.addAction(BluetoothAdapter.ACTION_CONNECTION_STATE_CHANGED);
        filter.addAction(BluetoothA2dp.ACTION_CONNECTION_STATE_CHANGED);
        filter.addAction(BluetoothHeadset.ACTION_CONNECTION_STATE_CHANGED);
        filter.addAction(AudioManager.ACTION_HEADSET_PLUG);
        filter.addAction(AudioManager.ACTION_AUDIO_BECOMING_NOISY);
        filter.addAction(AudioManager.ACTION_SCO_AUDIO_STATE_UPDATED);
        audioRouteReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                pushHostSnapshotAsync();
            }
        };
        try {
            if (Build.VERSION.SDK_INT >= 33) {
                registerReceiver(audioRouteReceiver, filter, Context.RECEIVER_EXPORTED);
            } else {
                registerReceiver(audioRouteReceiver, filter);
            }
        } catch (Throwable error) {
            Log.w(TAG_OPEN, "audio route receiver register failed", error);
            audioRouteReceiver = null;
        }
    }

    private void requestBluetoothConnectPermissionIfNeeded() {
        if (Build.VERSION.SDK_INT < 31) return;
        try {
            if (checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT)
                    == PackageManager.PERMISSION_GRANTED) {
                return;
            }
            requestPermissions(new String[] { Manifest.permission.BLUETOOTH_CONNECT },
                    REQ_BLUETOOTH_CONNECT);
        } catch (Throwable ignored) {
        }
    }

    private void pushHostSnapshotAsync() {
        final Context appContext = getApplicationContext();
        new Thread(() -> HostServiceSnapshot.push(appContext),
                "nestvm-audio-route-push").start();
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        if (activeApkPath != null) {
            outState.putString(STATE_APK_PATH, activeApkPath);
        }
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        // 参考 AOSP 的内存回收语义：系统要内存 / 切到后台（UI_HIDDEN 及以上）时，
        // 主动把 ART 堆里已释放的大对象页面与 native 缓存归还 OS，而不是等
        // 低内存杀手来收整个进程。前台正常运行（level < RUNNING_LOW）不动。
        if (level >= ComponentCallbacks2.TRIM_MEMORY_RUNNING_LOW) {
            com.nestvm.host.runtime.HostHeapTrimmer.trimNow();
        }
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        if (audioRouteReceiver != null) {
            try {
                unregisterReceiver(audioRouteReceiver);
            } catch (Throwable ignored) {
            }
            audioRouteReceiver = null;
        }
        if (apkCatalog != null) apkCatalog.removeChangeListener(catalogChangeListener);
        HostApplication.from(this).sessionCoordinator().detach(sessionGateway);
        stopProgressPoll();
        stopSessionPoll();
        if (recentsSwitcher != null) recentsSwitcher.destroy();
        if (taskManager != null) taskManager.stopAll();
        PopupMenuBridge.dismissAll();
        if (hostShell != null) hostShell.release();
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
        if (recentsSwitcher != null && recentsSwitcher.handleBack()) return;
        if (hostShell != null && hostShell.handleSettingsBack()) return;
        // 顶层 Dialog/PopupWindow（如底部登录 sheet）优先消费 BACK。
        if (runningView instanceof com.nestvm.host.scene.SceneView
                && ((com.nestvm.host.scene.SceneView) runningView)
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
                || !running || taskManager.getActiveTask() == null
                || !taskManager.getActiveTask().hasLiveProcess()) {
            return;
        }
        if (runningView instanceof com.nestvm.host.scene.SceneView
                && ((com.nestvm.host.scene.SceneView) runningView)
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

    /** 边框控制条“切换”：最近任务卡片轮播（VM 内部多会话互切，不冷启动）。 */
    private void showRecentsSwitcher() {
        if (recentsSwitcher == null) return;
        if (hostShell != null) hostShell.collapseControlDock();
        Bitmap preview = null;
        AppTask active = taskManager.getActiveTask();
        boolean activeVisible = running && runningView != null
                && runningView.getVisibility() == View.VISIBLE;
        if (activeVisible && active != null && surfaceHost != null) {
            preview = surfaceHost.capturePreview(HostTheme.dp(this, 360));
        }
        recentsSwitcher.show(preview, active != null ? active.apkPath() : null);
    }

    /**
     * 常驻会话退出：置停止标志后立即收回前台会话 UI 并回桌面。
     *
     * <p>大型 guest（如知乎）停止时，后台线程/IO 可能让 native 会话线程迟迟不返回，
     * 不能等 finishRun 回调再切桌面，否则最后一帧画面会一直留在屏幕上。</p>
     */
    void requestSessionExit() {
        AppTask task = taskManager.getActiveTask();
        try {
            if (task != null) {
                task.stopRequested = true;
                task.state = TaskState.STOPPING;
                taskManager.setActiveTask(null);
                if (task.processId > 0) {
                    NativeBridge.nativeStopAppProcess(task.processId);
                }
            } else {
                NativeBridge.nativeSessionStop();
            }
        } catch (Throwable error) {
            presentation.appendError("停止会话失败: " + error);
        }
        sessionExitRequested = false;
        running = false;
        sessionMode = false;
        stopProgressPoll();
        stopSessionPoll();
        showDesktop();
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
            public void openAppShortcut(ApkEntry entry, AppShortcut shortcut) {
                openGuestAppShortcut(entry, shortcut);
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
                if (taskManager.getActiveTask() != null) taskManager.getActiveTask().state = TaskState.RUNNING;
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
        recentsSwitcher = new RecentsSwitcher(this, hostShell.root,
                new RecentsSwitcher.Listener() {
                    @Override
                    public void onTaskChosen(AppTask task) {
                        boolean activeVisible = running && runningView != null
                                && runningView.getVisibility() == View.VISIBLE;
                        if (task == taskManager.getActiveTask() && activeVisible) return;
                        if (task.hasLiveProcess()) {
                            resumeBackgroundTask(task);
                        } else if (task.isAlive()) {
                            showDesktop();
                        }
                    }

                    @Override
                    public void onCloseTask(AppTask task) {
                        stopGuestTask(task);
                    }

                    @Override
                    public void onCloseAll(List<AppTask> tasks) {
                        for (AppTask task : tasks) taskManager.stopTask(task);
                        refreshApps();
                    }

                    @Override
                    public void onDismissed() {
                    }
                },
                () -> {
                    List<AppTask> tasks = taskManager.aliveTasks();
                    AppTask current = taskManager.getActiveTask();
                    if (current != null && tasks.remove(current)) tasks.add(0, current);
                    return tasks;
                },
                taskManager::getActiveTask,
                () -> running && runningView != null
                        && runningView.getVisibility() == View.VISIBLE);
    }

    private void showDesktop() {
        if (hostShell != null) hostShell.closeSettings();
        // 宿主桌面是竖屏布局：回到桌面立刻解除 guest 的横屏请求并恢复竖屏，
        // 后台 guest 进程保持挂起，稍后从桌面重新进入时再按其方向切回。
        if (viewportController != null) viewportController.reset();
        // 回到宿主桌面即前台切走：与任务切换/最近任务一致，协作挂起当前 guest
        // 会话并归还其 JIT 块租约（NativeSuspendAppProcess），否则高德等后台
        // 进程仍会在桌面下满速跑渲染/网络线程，CPU 与 Native Heap 持续增长。
        // 再次点图标走 resumeBackgroundTask，恢复现有进程，不冷启动。
        if (taskManager != null && taskManager.getActiveTask() != null) {
            taskManager.suspendActiveForSwitch(null);
        }
        if (!running) releaseSessionUi();
        presentation.exitFullscreen();
        runningView.setVisibility(View.GONE);
        desktopView.setVisibility(View.VISIBLE);
        if (hostShell != null) hostShell.setGuestVisible(false);
        if (hostShell != null) hostShell.notifyAppsChanged();
        refreshApps();
    }

    private boolean isAppBackgroundRunning(ApkEntry entry) {
        if (runningView == null || runningView.getVisibility() != View.VISIBLE) {
            return taskManager.isAppBackgroundRunning(entry, false);
        }
        return taskManager.isAppBackgroundRunning(entry, running);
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
            hostShell.notifyAppsChanged();
        });
    }

    private int liveTaskCount() {
        return taskManager.liveTaskCount();
    }

    private void startImport() {
        catalogController.startImport(REQ_IMPORT);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions,
                                           int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_BLUETOOTH_CONNECT) {
            pushHostSnapshotAsync();
            return;
        }
        if (hostShell != null) hostShell.handleSettingsPermissionResult(requestCode);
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
        AppTask task = taskManager.get(app.apk.getAbsolutePath());
        if (task != null && (task.state == TaskState.STARTING || task.hasLiveProcess())) {
            new AlertDialog.Builder(this)
                    .setTitle(app.label)
                    .setItems(new CharSequence[]{"停止运行"},
                            (dialog, which) -> stopGuestTask(task))
                    .show();
            return;
        }
        catalogController.confirmRemove(app, this::refreshApps);
    }

    private void stopGuestTask(AppTask task) {
        taskManager.stopTask(task);
        refreshApps();
    }

    // =====================================================================
    // 打开 guest 应用（VM 启动；实时日志）
    // =====================================================================

    void openGuestApp(final ApkEntry app) {
        if (app == null || app.apk == null) return;
        AppTask task = taskManager.findOrCreate(app);
        task.pendingShortcut = null;
        // 多会话（VM 内部多 AppProcess）：任何已存在的后台任务都保留进程/VM 状态。
        // 点击其图标只做“挂起当前前台会话 + 激活并恢复目标任务”，不停止任何进程。
        if (task.hasLiveProcess()) {
            resumeBackgroundTask(task);
            return;
        }
        // 冷启动新任务前，把当前前台会话协作挂起到后台（不销毁）。
        taskManager.suspendActiveForSwitch(task);
        activateGuestTask(task);
    }

    /** 自动化诊断/测试入口：冷启动时指定 Activity 覆盖默认 launcher 入口。 */
    void openGuestAppActivity(final ApkEntry app, final String activityClass) {
        if (app == null || app.apk == null) return;
        AppTask task = taskManager.findOrCreate(app);
        if (task.hasLiveProcess()) {
            task.pendingShortcut = null;
            resumeBackgroundTask(task);
            return;
        }
        task.pendingShortcut = new AppShortcut("", "", "", "", "", activityClass);
        taskManager.suspendActiveForSwitch(task);
        activateGuestTask(task);
    }

    /** 桌面长按菜单启动应用自身快捷方式（冷启动通过 launch Intent 直达）。 */
    void openGuestAppShortcut(final ApkEntry app, final AppShortcut shortcut) {
        if (app == null || app.apk == null) return;
        AppTask task = taskManager.findOrCreate(app);
        if (task.hasLiveProcess()) {
            task.pendingShortcut = null;
            resumeBackgroundTask(task);
            return;
        }
        task.pendingShortcut = shortcut;
        taskManager.suspendActiveForSwitch(task);
        activateGuestTask(task);
    }

    /** 从桌面/其他应用切回后台中的 Guest 任务：保留现有进程与 VM 状态。 */
    private void resumeBackgroundTask(final AppTask task) {
        if (task == null || !task.hasLiveProcess()) return;
        final ApkEntry app = task.entry;
        final AppTask prev = taskManager.getActiveTask();
        if (prev != null && prev != task && prev.hasLiveProcess()) {
            try {
                NativeBridge.nativeSuspendAppProcess(prev.processId);
            } catch (Throwable error) {
                presentation.appendError("挂起后台会话失败: " + error);
            }
        }
        taskManager.setActiveTask(task);
        activeApkPath = app.apk.getAbsolutePath();
        activePackageName = app.packageName;
        activeLabel = app.label;
        activeVersionName = app.versionName;
        activeVersionCode = app.versionCode;
        sessionMode = true;
        sessionExitRequested = false;
        running = true;
        final boolean wasStarting = task.state == TaskState.STARTING;
        if (viewportController != null) viewportController.applyOrientation(app.apk.getAbsolutePath());
        try {
            surfaceHost.setApkPath(app.apk.getAbsolutePath());
            surfaceHost.setProcessId(task.processId);
            NativeBridge.nativeSetActiveAppProcess(task.processId);
            NativeBridge.nativeRequestAppProcessSnapshot(task.processId);
        } catch (Throwable ignored) {
        }
        presentation.resumeBackgroundGuest(app.label);
        if (wasStarting && runStatusView != null) runStatusView.setText("启动中…");
        startProgressPoll();
        startSessionPoll();
        if (hostShell != null) hostShell.notifyAppsChanged();
        refreshApps();
        final int resumeProcessId = task.processId;
        if (viewportController != null) {
            viewportController.whenViewportReady((width, height) -> {
                if (!running || sessionExitRequested || taskManager.getActiveTask() != task
                        || task.processId != resumeProcessId) {
                    return;
                }
                resumeGuestAtViewport(task, width, height);
            });
        } else {
            resumeGuestAtViewport(task, surfaceHost.windowWidth(), surfaceHost.windowHeight());
        }
    }

    /** 视口稳定后按新朝向设置 guest 窗口尺寸并恢复后台 Guest 任务。 */
    private void resumeGuestAtViewport(final AppTask task, int viewportWidth,
                                       int viewportHeight) {
        if (task == null || !task.hasLiveProcess()) return;
        surfaceHost.setWindowSize(SurfaceHost.clampGuestWidth(viewportWidth),
                SurfaceHost.clampGuestHeight(viewportHeight));
        try {
            NativeBridge.nativeSetAppProcessWindowSize(
                    task.processId, surfaceHost.windowWidth(), surfaceHost.windowHeight());
            NativeBridge.nativeRequestAppProcessSnapshot(task.processId);
            NativeBridge.nativeResumeAppProcess(task.processId);
        } catch (Throwable error) {
            presentation.appendError("恢复会话失败: " + error);
        }
    }

    private void activateGuestTask(final AppTask task) {
        taskManager.setActiveTask(task);
        if (hostShell != null) hostShell.notifyAppsChanged();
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

    private void startOrResumeGuestTask(final AppTask task) {
        task.windowWidth = surfaceHost.windowWidth();
        task.windowHeight = surfaceHost.windowHeight();
        taskManager.startOrResumeGuestTask(task);
        startProgressPoll();
        startSessionPoll();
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
