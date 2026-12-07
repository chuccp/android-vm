package com.dexvm.host;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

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
    private static final int COLOR_BG_BOTTOM = 0xFFDDE7F4;
    private static final int COLOR_CARD = 0xFFFFFFFF;
    private static final int COLOR_CARD_SOFT = 0xF2FFFFFF;
    private static final int COLOR_TEXT = 0xFF161B26;
    private static final int COLOR_TEXT_SECONDARY = 0xFF697587;
    private static final int COLOR_ACCENT = 0xFF315CAB;
    private static final int COLOR_ACCENT_SOFT = 0xFFF3F6FC;
    private static final int COLOR_DIAG_BG = 0xFF071C24;
    private static final int COLOR_DIAG_TEXT = 0xFFB7D8D0;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final List<ApkEntry> apps = new ArrayList<>();
    private ApkCatalog apkCatalog;
    private boolean scanning = false;

    // 桌面
    private View desktopView;
    private GridView appGrid;
    private GridAdapter gridAdapter;
    private TextView appCountView;

    // 运行页
    private View runningView;
    private TextView runTitleView;
    private TextView runStatusView;
    private TextView runLogView;
    private ScrollView runLogScroll;
    private FrameLayout guestSlot;
    private View runningHeaderView;
    private LinearLayout guestActionBar;
    private TextView guestActionTitle;
    private FrameLayout.LayoutParams guestCardLayoutParams;
    private TextView backView;
    private FrameLayout guestCardView;
    private FrameLayout logCardView;
    private TextView logToggleView;
    private LinearLayout guestFloatingLog;
    private TextView guestFloatingLogTitle;
    private TextView guestFloatingLogToggle;
    private TextView guestFloatingLogText;
    private ScrollView guestFloatingLogScroll;
    private TextView activityLoadingView;
    private boolean guestFloatingLogExpanded = false;
    private String currentProgressText = "";
    private String hostErrorText = "";
    private boolean guestAvailable = false;
    private String activeApkPath;
    private String activePackageName = "";
    private String activeLabel = "";
    private String activeVersionName = "";
    private long activeVersionCode;
    private volatile boolean running = false;
    private Runnable progressPoll;
    // 常驻会话面（打开 app 后保持 VM 存活：增量帧 + 点击回灌）
    private boolean sessionMode = false;
    private boolean sessionExitRequested = false;
    private UiBridgeMaterializer sessionMaterializer;
    // 弹层桥线程常驻，只能持有静态解析目标（不能捕获 Activity 实例——
    // Activity 重建后旧实例无法回收，且锚点会解析到过期物化树）。
    private static volatile WeakReference<UiBridgeMaterializer> sPopupMaterializer;
    private View sessionRootView;
    private Runnable sessionPoll;
    // AOSP starting window（VM 解析，宿主显示；首帧/切换后不再应用）
    private boolean startingWindowApplied = false;
    private boolean guestLandscape = false;
    private volatile boolean destroyed = false;
    // guest 逻辑窗口尺寸（宽固定 720 = 360dp；高度按宿主内容区宽高比在启动前确定，
    // 保证 540xh -> 内容区的 x/y 缩放系数一致，文字不再纵向拉伸）。
    private int guestWinW = 720;
    private int guestWinH = 1600;
    private int lastGuestViewportW;
    private int lastGuestViewportH;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        McpVmController.attach(this);
        try {
            startService(new Intent(this, McpServerService.class));
        } catch (Throwable error) {
            Log.e(TAG_OPEN, "MCP HTTP service start failed", error);
        }
        apkCatalog = new ApkCatalog(this);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        // guest TLS 桥接线程（幂等）：宿主真 TLS 栈承接 guest javax.net.ssl。
        try {
            TlsBridge.start();
        } catch (Throwable t) {
            Log.e(TAG_OPEN, "TlsBridge start failed", t);
        }
        // 宿主字体 worker（guest 字体桥；fiber 不能直接调宿主 JNI）。
        try {
            FontBridge.start();
        } catch (Throwable t) {
            Log.e(TAG_OPEN, "FontBridge start failed", t);
        }
        try {
            SkiaPathBridge.start();
        } catch (Throwable t) {
            Log.e(TAG_OPEN, "SkiaPathBridge start failed", t);
        }
        buildUi();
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
        McpVmController.detach(this);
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
    private void requestSessionExit() {
        sessionExitRequested = true;
        runStatusView.setText("正在退出…");
        Toast.makeText(this, "正在退出应用…", Toast.LENGTH_SHORT).show();
        try {
            NativeBridge.nativeSessionStop();
        } catch (Throwable error) {
            appendFloatingError("停止会话失败: " + error);
        }
    }

    // =====================================================================
    // 界面骨架
    // =====================================================================

    private void buildUi() {
        FrameLayout root = new FrameLayout(this);
        GradientDrawable bg = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0xFFFBFCFE, 0xFFEDF2FA, COLOR_BG_BOTTOM});
        root.setBackground(bg);

        desktopView = buildDesktop();
        runningView = buildRunning();
        runningView.setVisibility(View.GONE);
        root.addView(desktopView);
        root.addView(runningView);

        root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                HostServiceSnapshot.updateWindowInsets(insets);
                v.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                        insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
                return insets;
            }
        });
        setContentView(root);
    }

    private View buildDesktop() {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);

        // 顶栏：标题 + 日期/数量（v1 桌面同形）
        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(22), dp(16), dp(22), dp(10));
        TextView title = new TextView(this);
        title.setText("DexVM");
        title.setTextColor(COLOR_TEXT);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(title);
        TextView subtitle = new TextView(this);
        subtitle.setText("  自研 DEX 虚拟机");
        subtitle.setTextColor(COLOR_TEXT_SECONDARY);
        subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        subtitle.setPadding(0, dp(8), 0, 0);
        header.addView(subtitle);
        header.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1f));
        appCountView = new TextView(this);
        appCountView.setTextColor(COLOR_TEXT_SECONDARY);
        appCountView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        header.addView(appCountView);
        column.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // 应用网格（末位 "+" 导入瓦片；无应用时只有 +）
        appGrid = new GridView(this);
        appGrid.setNumColumns(4);
        appGrid.setHorizontalSpacing(dp(6));
        appGrid.setVerticalSpacing(dp(14));
        appGrid.setPadding(dp(16), dp(8), dp(16), dp(8));
        appGrid.setClipToPadding(false);
        appGrid.setSelector(new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
        gridAdapter = new GridAdapter();
        appGrid.setAdapter(gridAdapter);
        appGrid.setOnItemClickListener((parent, view, position, id) -> {
            if (position < apps.size()) {
                openGuestApp(apps.get(position));
            } else {
                startImport();
            }
        });
        appGrid.setOnItemLongClickListener((parent, view, position, id) -> {
            if (position < apps.size()) {
                confirmRemove(apps.get(position));
                return true;
            }
            return false;
        });
        column.addView(appGrid, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        return column;
    }

    private View buildRunning() {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);

        // 顶栏：返回 + 应用名 + 状态
        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(12), dp(12), dp(16), dp(8));
        backView = new TextView(this);
        backView.setText("‹ 桌面");
        backView.setTextColor(COLOR_ACCENT);
        backView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        backView.setPadding(dp(8), dp(6), dp(8), dp(6));
        backView.setOnClickListener(v -> {
            if (running) {
                if (sessionMode) {
                    requestSessionExit();
                } else {
                    Toast.makeText(this, "虚拟机运行中，请稍候…", Toast.LENGTH_SHORT).show();
                }
                return;
            }
            showDesktop();
        });
        header.addView(backView);
        runTitleView = new TextView(this);
        runTitleView.setTextColor(COLOR_TEXT);
        runTitleView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        runTitleView.setTypeface(Typeface.DEFAULT_BOLD);
        runTitleView.setPadding(dp(8), 0, dp(8), 0);
        header.addView(runTitleView, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        runStatusView = new TextView(this);
        runStatusView.setTextColor(COLOR_ACCENT);
        runStatusView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        header.addView(runStatusView);
        logToggleView = new TextView(this);
        logToggleView.setText("画面");
        logToggleView.setTextColor(COLOR_ACCENT);
        logToggleView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        logToggleView.setPadding(dp(10), dp(6), dp(4), dp(6));
        logToggleView.setVisibility(View.GONE);
        logToggleView.setOnClickListener(v -> toggleLogGuest());
        header.addView(logToggleView);
        runningHeaderView = header;
        column.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // Guest Activity ActionBar（全屏会话显示；应用标题由 VM 会话提供）
        guestActionBar = new LinearLayout(this);
        guestActionBar.setOrientation(LinearLayout.HORIZONTAL);
        guestActionBar.setGravity(Gravity.CENTER_VERTICAL);
        guestActionBar.setPadding(dp(16), dp(24), dp(16), 0);
        guestActionBar.setBackgroundColor(Color.WHITE);
        guestActionTitle = new TextView(this);
        guestActionTitle.setTextColor(COLOR_TEXT);
        guestActionTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20);
        guestActionTitle.setTypeface(Typeface.DEFAULT_BOLD);
        guestActionBar.addView(guestActionTitle, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        guestActionBar.setVisibility(View.GONE);

        // 内容区：启动日志全屏（默认）；首帧就绪后切 guest 全屏，可切回日志
        FrameLayout content = new FrameLayout(this);
        column.addView(content, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        // guest 出画（桥接物化真 View 树；1:1 直出，视口不足横向滚动）
        guestCardView = new FrameLayout(this);
        guestCardView.setBackground(card(COLOR_CARD_SOFT, 20));
        guestCardView.setPadding(dp(6), dp(6), dp(6), dp(6));
        guestCardView.setVisibility(View.GONE);
        guestCardLayoutParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT);
        guestCardLayoutParams.setMargins(dp(12), 0, dp(12), dp(10));
        content.addView(guestCardView, guestCardLayoutParams);
        // guest 画面铺满内容区（540x960 逻辑窗口由 attachGuestRootScaled
        // 缩放映射到宿主尺寸；不再用横竖滚动容器，避免只显示左上角）。
        guestSlot = new FrameLayout(this);
        guestCardView.addView(guestSlot, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));

        // 启动日志面板（全屏；实时轮询 nativeGetRunProgress）
        logCardView = new FrameLayout(this);
        logCardView.setBackground(card(COLOR_DIAG_BG, 18));
        FrameLayout.LayoutParams logLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT);
        logLp.setMargins(dp(12), 0, dp(12), dp(10));
        content.addView(logCardView, logLp);

        runLogScroll = new ScrollView(this);
        logCardView.addView(runLogScroll);
        runLogView = new TextView(this);
        runLogView.setTextColor(COLOR_DIAG_TEXT);
        runLogView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        runLogView.setTypeface(Typeface.MONOSPACE);
        runLogView.setLineSpacing(0f, 1.3f);
        runLogView.setPadding(dp(14), dp(12), dp(14), dp(12));
        runLogView.setTextIsSelectable(true);
        runLogScroll.addView(runLogView);
        // AOSP edge-to-edge 口径：ActionBar 覆盖在内容之上，不占 content 高度。
        // 顶部 24dp 对应原生状态栏区域（本会话隐藏系统栏但保留其布局高度）。
        FrameLayout.LayoutParams guestActionBarLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, dp(75));
        guestActionBarLp.gravity = Gravity.TOP;
        content.addView(guestActionBar, guestActionBarLp);
        activityLoadingView = new TextView(this);
        activityLoadingView.setText("正在启动 Activity…\n浮窗显示实时运行阶段");
        activityLoadingView.setTextColor(COLOR_TEXT);
        activityLoadingView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        activityLoadingView.setGravity(Gravity.CENTER);
        activityLoadingView.setTypeface(Typeface.DEFAULT_BOLD);
        activityLoadingView.setBackgroundColor(0xFFF8FAFD);
        activityLoadingView.setVisibility(View.GONE);
        FrameLayout.LayoutParams loadingLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT);
        loadingLp.topMargin = dp(75);
        content.addView(activityLoadingView, loadingLp);
        content.addView(buildGuestFloatingLog());
        return column;
    }

    private View buildGuestFloatingLog() {
        guestFloatingLog = new LinearLayout(this);
        guestFloatingLog.setOrientation(LinearLayout.VERTICAL);
        guestFloatingLog.setBackground(card(0xF2071C24, 24));
        guestFloatingLog.setGravity(Gravity.CENTER);
        guestFloatingLog.setPadding(dp(4), 0, dp(4), 0);
        guestFloatingLog.setVisibility(View.GONE);

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(0, dp(6), 0, dp(6));
        guestFloatingLogTitle = new TextView(this);
        guestFloatingLogTitle.setText("VM 运行日志");
        guestFloatingLogTitle.setTextColor(0xFFB7D8D0);
        guestFloatingLogTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        guestFloatingLogTitle.setTypeface(Typeface.DEFAULT_BOLD);
        guestFloatingLogTitle.setGravity(Gravity.CENTER);
        header.addView(guestFloatingLogTitle, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        guestFloatingLogToggle = new TextView(this);
        guestFloatingLogToggle.setText("收起");
        guestFloatingLogToggle.setTextColor(0xFFB7D8D0);
        guestFloatingLogToggle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        guestFloatingLogToggle.setPadding(dp(12), dp(4), dp(4), dp(4));
        guestFloatingLogToggle.setVisibility(View.GONE);
        header.addView(guestFloatingLogToggle);
        header.setOnClickListener(v -> setFloatingLogExpanded(!guestFloatingLogExpanded));
        guestFloatingLog.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        guestFloatingLogScroll = new ScrollView(this);
        guestFloatingLogScroll.setFillViewport(true);
        guestFloatingLogScroll.setVisibility(View.GONE);
        guestFloatingLogText = new TextView(this);
        guestFloatingLogText.setTextColor(COLOR_DIAG_TEXT);
        guestFloatingLogText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        guestFloatingLogText.setTypeface(Typeface.MONOSPACE);
        guestFloatingLogText.setTextIsSelectable(true);
        guestFloatingLogText.setLineSpacing(0f, 1.2f);
        guestFloatingLogScroll.addView(guestFloatingLogText);
        guestFloatingLog.addView(guestFloatingLogScroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(dp(48), dp(48));
        lp.setMargins(0, 0, dp(16), dp(16));
        lp.gravity = Gravity.BOTTOM | Gravity.END;
        guestFloatingLog.setLayoutParams(lp);
        setFloatingLogExpanded(false);
        return guestFloatingLog;
    }

    private void setFloatingLogExpanded(boolean expanded) {
        guestFloatingLogExpanded = expanded;
        if (guestFloatingLog == null) return;
        ViewGroup.LayoutParams lp = guestFloatingLog.getLayoutParams();
        if (lp instanceof FrameLayout.LayoutParams) {
            FrameLayout.LayoutParams flp = (FrameLayout.LayoutParams) lp;
            flp.width = expanded ? FrameLayout.LayoutParams.MATCH_PARENT : dp(48);
            flp.height = dp(expanded ? 220 : 48);
            if (expanded) {
                flp.setMargins(dp(12), 0, dp(12), dp(16));
            } else {
                flp.setMargins(0, 0, dp(16), dp(16));
            }
            flp.gravity = Gravity.BOTTOM | Gravity.END;
        } else {
            lp.width = expanded ? ViewGroup.LayoutParams.MATCH_PARENT : dp(48);
            lp.height = dp(expanded ? 220 : 48);
        }
        guestFloatingLog.setLayoutParams(lp);
        guestFloatingLog.setGravity(expanded ? Gravity.TOP : Gravity.CENTER);
        guestFloatingLog.setPadding(expanded ? dp(12) : dp(4), 0,
                expanded ? dp(12) : dp(4), expanded ? dp(8) : 0);
        guestFloatingLogTitle.setText(expanded ? "VM 运行日志" : "日志");
        guestFloatingLogTitle.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        guestFloatingLogToggle.setVisibility(expanded ? View.VISIBLE : View.GONE);
        guestFloatingLogScroll.setVisibility(expanded ? View.VISIBLE : View.GONE);
        guestFloatingLog.setBackground(card(0xF2071C24, expanded ? 14 : 24));
        if (expanded) {
            guestFloatingLogToggle.setText("收起");
            guestFloatingLogScroll.post(() ->
                    guestFloatingLogScroll.scrollTo(0, guestFloatingLogText.getBottom()));
        }
    }

    private void showDesktop() {
        if (!running) releaseSessionUi();
        exitGuestFullscreen();
        runningView.setVisibility(View.GONE);
        desktopView.setVisibility(View.VISIBLE);
        refreshApps();
    }

    // =====================================================================
    // Device-local ADB-equivalent MCP surface (called on the main thread)
    // =====================================================================

    boolean mcpIsRunning() {
        return running;
    }

    boolean mcpIsSessionMode() {
        return sessionMode;
    }

    boolean mcpGuestAvailable() {
        return guestAvailable;
    }

    String mcpActiveApkPath() {
        return activeApkPath;
    }

    String mcpActivePackageName() {
        ensureActiveApkMetadata();
        return activePackageName;
    }

    String mcpActiveLabel() {
        ensureActiveApkMetadata();
        return activeLabel;
    }

    String mcpActiveVersionName() {
        ensureActiveApkMetadata();
        return activeVersionName;
    }

    long mcpActiveVersionCode() {
        ensureActiveApkMetadata();
        return activeVersionCode;
    }

    int mcpGuestWidth() {
        return guestWinW;
    }

    int mcpGuestHeight() {
        return guestWinH;
    }

    View mcpGuestRoot() {
        return sessionRootView;
    }

    UiBridgeMaterializer mcpMaterializer() {
        return sessionMaterializer;
    }

    ApkCatalog mcpCatalog() {
        return apkCatalog;
    }

    void mcpLaunchApk(String filename) {
        File apk = new File(apkCatalog.appsDir(), new File(filename).getName());
        if (!apk.isFile()) throw new IllegalArgumentException("APK not found: " + filename);
        if (running) throw new IllegalStateException("another VM app session is running");
        openGuestApp(apkCatalog.entry(apk));
    }

    void mcpStopSession() {
        if (running) requestSessionExit();
    }

    private void ensureActiveApkMetadata() {
        if (activePackageName != null && !activePackageName.isEmpty()) return;
        if (activeApkPath == null || activeApkPath.isEmpty()) return;
        File file = new File(activeApkPath);
        if (!file.isFile()) return;
        ApkEntry entry = apkCatalog.entry(file);
        activePackageName = entry.packageName;
        activeLabel = entry.label;
        activeVersionName = entry.versionName;
        activeVersionCode = entry.versionCode;
    }

    private void enterGuestFullscreen() {
        if (runningHeaderView != null) runningHeaderView.setVisibility(View.GONE);
        if (guestActionBar != null) guestActionBar.setVisibility(View.GONE);
        if (guestCardView != null) {
            guestCardView.setBackground(null);
            guestCardView.setPadding(0, 0, 0, 0);
        }
        if (guestCardLayoutParams != null) {
            guestCardLayoutParams.setMargins(0, 0, 0, 0);
            if (guestCardView != null) guestCardView.setLayoutParams(guestCardLayoutParams);
        }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        getWindow().setDecorFitsSystemWindows(false);
        hideSystemBars();
    }

    private void exitGuestFullscreen() {
        if (runningHeaderView != null) runningHeaderView.setVisibility(View.VISIBLE);
        if (guestActionBar != null) guestActionBar.setVisibility(View.GONE);
        if (guestCardView != null) {
            guestCardView.setBackground(card(COLOR_CARD_SOFT, 20));
            guestCardView.setPadding(dp(6), dp(6), dp(6), dp(6));
        }
        if (guestCardLayoutParams != null) {
            guestCardLayoutParams.setMargins(dp(12), 0, dp(12), dp(10));
            if (guestCardView != null) guestCardView.setLayoutParams(guestCardLayoutParams);
        }
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        getWindow().setDecorFitsSystemWindows(true);
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller != null) {
            controller.show(WindowInsets.Type.systemBars());
        }
    }

    private void hideSystemBars() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller == null) return;
        controller.hide(WindowInsets.Type.statusBars() |
                WindowInsets.Type.navigationBars());
        controller.setSystemBarsBehavior(
                WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus && running && sessionMode) hideSystemBars();
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        if (guestSlot != null) guestSlot.post(() -> guestSlot.requestLayout());
    }

    private void releaseSessionUi() {
        try {
            setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED);
        } catch (Throwable ignored) {
        }
        exitGuestFullscreen();
        sPopupMaterializer = null;
        if (sessionMaterializer != null) {
            sessionMaterializer.close();
            sessionMaterializer = null;
        }
        if (guestSlot != null) guestSlot.removeAllViews();
        sessionRootView = null;
        guestAvailable = false;
        sessionMode = false;
        sessionExitRequested = false;
        startingWindowApplied = false;
        guestLandscape = false;
        activePackageName = "";
        activeLabel = "";
        activeVersionName = "";
        activeVersionCode = 0;
        lastGuestViewportW = 0;
        lastGuestViewportH = 0;
    }

    private void showRunning(String title, String status) {
        desktopView.setVisibility(View.GONE);
        runningView.setVisibility(View.VISIBLE);
        runTitleView.setText(title);
        runStatusView.setText(status);
        guestAvailable = false;
        if (guestCardView != null) guestCardView.setVisibility(View.GONE);
        if (logCardView != null) logCardView.setVisibility(View.VISIBLE);
        if (logToggleView != null) logToggleView.setVisibility(View.GONE);
        if (guestFloatingLog != null) guestFloatingLog.setVisibility(View.GONE);
        if (activityLoadingView != null) activityLoadingView.setVisibility(View.GONE);
    }

    /**
     * 启动期默认开屏预览（Android 12 SplashScreen 形态）：白底 + 应用图标，
     * 图标来自已安装 APK（PackageManager 离线读取），不依赖网络与 guest 首帧。
     * 首帧到达后 applySessionEnvelope/replaceGuestRoot 会替换为真实画面。
     */
    private void showSplashPreview(ApkEntry app) {
        if (guestSlot == null) return;
        guestSlot.removeAllViews();
        FrameLayout splash = new FrameLayout(this);
        // starting window 内容由 VM 按 activity 主题解析（AOSP 口径），宿主在
        // 轮询到 nativeGetStartingWindow 后就位；先显示纯背景占位。
        splash.setBackgroundColor(0xFFFFFFFF);
        addScaledSurface(splash);
        startingWindowApplied = false;
        if (guestCardView != null) guestCardView.setVisibility(View.VISIBLE);
        if (logCardView != null) logCardView.setVisibility(View.GONE);
        if (logToggleView != null) {
            logToggleView.setVisibility(View.VISIBLE);
            logToggleView.setText("日志");
        }
    }

    /**
     * VM 解析好的 starting window（u32 bgColor / u32 gravity / u32 len / bitmap
     * bytes，LE）。宿主只做显示：背景色 + 居中位图，等价系统启动预览层。
     */
    private void applyStartingWindowIfAvailable() {
        if (startingWindowApplied || guestSlot == null) return;
        byte[] sw;
        try {
            sw = NativeBridge.nativeGetStartingWindow();
        } catch (Throwable ignored) {
            return;
        }
        if (sw == null || sw.length < 12) return;
        java.nio.ByteBuffer buf = java.nio.ByteBuffer.wrap(sw)
                .order(java.nio.ByteOrder.LITTLE_ENDIAN);
        int color = buf.getInt();
        int gravity = buf.getInt();
        int len = buf.getInt();
        if (len < 0 || len > buf.remaining()) return;
        byte[] bitmapBytes = new byte[len];
        buf.get(bitmapBytes);
        FrameLayout splash = new FrameLayout(this);
        splash.setBackgroundColor(color);
        if (len > 0) {
            android.graphics.Bitmap bitmap =
                    android.graphics.BitmapFactory.decodeByteArray(bitmapBytes, 0, len);
            if (bitmap != null) {
                ImageView image = new ImageView(this);
                image.setImageBitmap(bitmap);
                image.setScaleType(ImageView.ScaleType.FIT_CENTER);
                int g = gravity == 0 ? Gravity.CENTER : gravity;
                FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                        FrameLayout.LayoutParams.MATCH_PARENT,
                        FrameLayout.LayoutParams.MATCH_PARENT, g);
                splash.addView(image, lp);
            }
        }
        addScaledSurface(splash);
        startingWindowApplied = true;
    }

    /** 启动日志全屏 / guest 全屏 切换（首帧就绪后可用）。 */
    private void showLogContent() {
        if (logCardView != null) logCardView.setVisibility(View.VISIBLE);
        if (guestCardView != null) guestCardView.setVisibility(View.GONE);
        if (guestFloatingLog != null) guestFloatingLog.setVisibility(View.GONE);
        if (activityLoadingView != null) activityLoadingView.setVisibility(View.GONE);
        if (logToggleView != null) {
            logToggleView.setVisibility(guestAvailable ? View.VISIBLE : View.GONE);
            logToggleView.setText("画面");
        }
    }

    private void showGuestContent() {
        if (!guestAvailable) {
            showLogContent();
            return;
        }
        if (logCardView != null) logCardView.setVisibility(View.GONE);
        if (guestCardView != null) guestCardView.setVisibility(View.VISIBLE);
        if (guestFloatingLog != null) guestFloatingLog.setVisibility(View.VISIBLE);
        if (activityLoadingView != null) activityLoadingView.setVisibility(View.GONE);
        if (logToggleView != null) {
            logToggleView.setVisibility(View.VISIBLE);
            logToggleView.setText("日志");
        }
    }

    private void toggleLogGuest() {
        if (logCardView == null) return;
        if (logCardView.getVisibility() == View.VISIBLE) {
            showGuestContent();
        } else {
            showLogContent();
        }
    }

    // =====================================================================
    // 应用导入 / 桌面网格
    // =====================================================================

    private void refreshApps() {
        if (scanning) return;
        scanning = true;
        new Thread(() -> {
            List<ApkEntry> scanned = apkCatalog.scan();
            handler.post(() -> {
                apps.clear();
                apps.addAll(scanned);
                gridAdapter.notifyDataSetChanged();
                appCountView.setText(apps.size() + " 个应用");
                scanning = false;
            });
        }, "dexvm-app-scan").start();
    }

    private void startImport() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/vnd.android.package-archive");
        intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
                Uri.parse("content://com.android.externalstorage.documents/"
                        + "document/primary%3ADownload"));
        try {
            startActivityForResult(intent, REQ_IMPORT);
        } catch (Throwable t) {
            Toast.makeText(this, "无法打开文件选择器: " + t, Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_IMPORT || resultCode != RESULT_OK || data == null) return;
        Uri uri = data.getData();
        if (uri == null) return;
        new Thread(() -> {
            ApkCatalog.ImportResult imported;
            try {
                imported = McpImportClient.importUri(this, uri);
            } catch (Throwable t) {
                imported = new ApkCatalog.ImportResult(null, "导入失败: " + t);
            }
            final ApkCatalog.ImportResult result = imported;
            handler.post(() -> {
                Toast.makeText(this, result.message, Toast.LENGTH_SHORT).show();
                refreshApps();
            });
        }, "dexvm-app-import").start();
    }

    private void confirmRemove(ApkEntry app) {
        new AlertDialog.Builder(this)
                .setTitle("移除应用")
                .setMessage(app.label + "\n从虚拟机中移除该 APK？")
                .setNegativeButton("取消", null)
                .setPositiveButton("移除", (d, w) -> {
                    app.apk.delete();
                    refreshApps();
                })
                .show();
    }

    // =====================================================================
    // 打开 guest 应用（自研 VM 启动；实时日志）
    // =====================================================================

    private void openGuestApp(final ApkEntry app) {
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
        guestSlot.removeAllViews();
        lastGuestViewportW = 0;
        lastGuestViewportH = 0;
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
        applyGuestOrientation(apkPath);
        enterGuestFullscreen();
        sessionMaterializer = null;
        sPopupMaterializer = null;
        sessionRootView = null;
        running = true;
        showRunning(label, "启动中…");
        if (guestActionTitle != null) guestActionTitle.setText(label);
        NativeBridge.nativeClearRunProgress();
        runLogView.setText("");
        currentProgressText = "";
        hostErrorText = "";
        if (guestFloatingLogText != null) guestFloatingLogText.setText("");
        if (guestFloatingLogTitle != null) {
            guestFloatingLogTitle.setText("VM 运行日志");
            guestFloatingLogTitle.setTextColor(0xFFB7D8D0);
        }
        setFloatingLogExpanded(false);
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
            PopupMenuBridge.start(this, guestId -> {
                WeakReference<UiBridgeMaterializer> ref = sPopupMaterializer;
                UiBridgeMaterializer mat = ref != null ? ref.get() : null;
                return mat != null ? mat.findViewByGuestId(guestId) : null;
            });
        } catch (Throwable ignored) {
        }
        // 等 guestSlot 尺寸收敛后按内容区宽高比确定 guest 逻辑窗口高度：
        // 固定 540x960 铺到 4xx x 9xx 的内容区会按 x/y 独立缩放，字体被
        // 纵向拉长。窗口比例 = 内容区比例后才能等比铺满。
        awaitGuestSlotThenStart(app, apkPath, label, 0, -1, -1);
    }

    private void applyGuestOrientation(String apkPath) {
        guestLandscape = false;
        try {
            android.content.pm.PackageInfo info = getPackageManager().getPackageArchiveInfo(
                    apkPath, android.content.pm.PackageManager.GET_ACTIVITIES);
            if (info == null || info.activities == null) return;
            android.content.pm.ActivityInfo selected = null;
            for (android.content.pm.ActivityInfo activity : info.activities) {
                if (selected == null || activity.name.endsWith(".MainActivity")) {
                    selected = activity;
                }
                if (activity.name.endsWith(".MainActivity")) break;
            }
            if (selected == null) return;
            int orientation = selected.screenOrientation;
            if (orientation == android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
                    || orientation == android.content.pm.ActivityInfo
                            .SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                    || orientation == android.content.pm.ActivityInfo
                            .SCREEN_ORIENTATION_REVERSE_LANDSCAPE) {
                guestLandscape = true;
                setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
            } else if (orientation == android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                    || orientation == android.content.pm.ActivityInfo
                            .SCREEN_ORIENTATION_SENSOR_PORTRAIT
                    || orientation == android.content.pm.ActivityInfo
                            .SCREEN_ORIENTATION_REVERSE_PORTRAIT) {
                setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
            }
            Log.i(TAG_OPEN, "guest orientation apk=" + apkPath + " value=" + orientation);
        } catch (Throwable t) {
            Log.w(TAG_OPEN, "guest orientation unavailable", t);
        }
    }

    private void restoreRunningSession() {
        try {
            if (!NativeBridge.nativeSessionIsRunning()) return;
        } catch (Throwable ignored) {
            return;
        }
        sessionMode = true;
        sessionExitRequested = false;
        enterGuestFullscreen();
        running = true;
        showRunning("恢复会话", "正在恢复画面…");
        startProgressPoll();
        attachBridgeIfAvailable();
        startSessionPoll();
    }

    /**
     * 等待 guestSlot 连续两帧尺寸一致（布局收敛；showRunning/隐藏日志卡片会触发
     * 多次布局），再启动 VM，避免用临时尺寸算出的窗口比例导致内容缩放/偏移。
     */
    private void awaitGuestSlotThenStart(final ApkEntry app, final String apkPath,
                                         final String label, final int attempt,
                                         final int lastW, final int lastH) {
        if (guestSlot == null || guestCardView == null
                || !(guestCardView.getParent() instanceof View)) {
            return;
        }
        // guestSlot -> guestCardView 在启动阶段都是 GONE；再上一层的内容区
        // 始终参与布局，以它为视口源才能得到真实宽高。
        final View viewport = (View) guestCardView.getParent();
        viewport.post(() -> {
            int w = viewport.getWidth();
            int h = viewport.getHeight();
            if (w > 0 && h > 0 && w == lastW && h == lastH) {
                startGuestAtViewport(app, apkPath, label, w, h);
                return;
            }
            if (attempt < 30) {
                // 等下一次真实布局。连续 post 会在同一 VSYNC 前耗尽重试次数，
                // 最终误用固定兜底尺寸并让整棵 guest 树两侧留边。
                viewport.postDelayed(
                        () -> awaitGuestSlotThenStart(
                                app, apkPath, label, attempt + 1, w, h),
                        16);
            } else if (w > 0 && h > 0) {
                // 布局已稳定但尺寸仍在变化时，以当前真实视口计算比例；不能退回
                // 固定 16:9 左右的画布，否则根节点两侧留黑边、滚动条内缩。
                startGuestAtViewport(app, apkPath, label, w, h);
            } else {
                guestWinW = 720;
                guestWinH = 1600;
                try {
                    NativeBridge.nativeSetGuestWindowSize(guestWinW, guestWinH);
                } catch (Throwable ignored) {
                }
                showSplashPreview(app);
                startGuestSession(apkPath, label);
            }
        });
    }

    private void startGuestAtViewport(ApkEntry app, String apkPath, String label,
                                      int viewportWidth, int viewportHeight) {
        if (guestLandscape) {
            guestWinW = 1920;
            guestWinH = 1080;
            try {
                NativeBridge.nativeSetGuestWindowSize(guestWinW, guestWinH);
            } catch (Throwable ignored) {
            }
            showSplashPreview(app);
            startGuestSession(apkPath, label);
            return;
        }
        float guestDensity = 2.0f;
        float hostDensity = getResources().getDisplayMetrics().density;
        guestWinW = Math.round(viewportWidth * guestDensity / hostDensity);
        int guestHeight = Math.round(guestWinW * (float) viewportHeight / viewportWidth);
        guestWinH = Math.max(480, Math.min(guestHeight, 2000));
        try {
            NativeBridge.nativeSetGuestWindowSize(guestWinW, guestWinH);
        } catch (Throwable ignored) {
        }
        showSplashPreview(app);
        startGuestSession(apkPath, label);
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
        updateProgressLog();
        boolean wasSession = sessionMode;
        runStatusView.setText(result.startsWith("OK") ? (wasSession ? "已退出" : "已出画") : "已结束");
        if (!wasSession || !guestAvailable) {
            // 非会话，或会话未出帧（失败/未拉到）：一次性首帧快照回落
            attachBridgeIfAvailable();
        }
        // 报告追加到日志尾部（完整内容同时已写 logcat）
        runLogView.append("\n== 结果 ==\n" + result + "\n");
        if (result != null && !result.startsWith("OK")) {
            appendFloatingError(result);
        }
        if (wasSession && sessionExitRequested) {
            sessionMode = false;
            showDesktop();
            return;
        }
        if (guestAvailable) {
            showGuestContent();
        } else {
            showLogContent();
        }
        final Runnable scroll = () ->
                runLogScroll.scrollTo(0, runLogView.getBottom());
        handler.post(scroll);
    }

    // ---- 常驻会话帧拉取（full 基线 + patch 增量；点击由 materializer 回灌）----

    private void startSessionPoll() {
        stopSessionPoll();
        sessionPoll = new Runnable() {
            @Override
            public void run() {
                if (!running) return;
                try {
                    byte[] frames = NativeBridge.nativeSessionPollFrames();
                    if (frames != null && frames.length >= 4) applySessionFrames(frames);
                } catch (Throwable error) {
                    appendFloatingError("会话轮询失败: " + error);
                }
                if (running) handler.postDelayed(this, 200);
            }
        };
        handler.post(sessionPoll);
    }

    private void stopSessionPoll() {
        if (sessionPoll != null) {
            handler.removeCallbacks(sessionPoll);
            sessionPoll = null;
        }
    }

    private void applySessionFrames(byte[] blob) {
        java.nio.ByteBuffer buf = java.nio.ByteBuffer.wrap(blob)
                .order(java.nio.ByteOrder.LITTLE_ENDIAN);
        int count = buf.getInt();
        for (int i = 0; i < count; i++) {
            if (buf.remaining() < 4) break;
            int len = buf.getInt();
            if (len <= 0 || len > buf.remaining()) break;
            byte[] env = new byte[len];
            buf.get(env);
            try {
                applySessionEnvelope(env);
            } catch (Throwable t) {
                Log.e(TAG_OPEN, "session frame apply failed", t);
                appendFloatingError("UI 帧应用失败: " + t);
            }
        }
    }

    private void applySessionEnvelope(byte[] env) {
        if (env.length < 20) return;
        int kind = env[6] & 0xFF;  // UIBR magic(4) + version(2) + kind(1)
        if (sessionMaterializer == null && kind == 2) {
            attachBridgeIfAvailable();
            if (sessionMaterializer == null) return;
        }
        if (sessionMaterializer == null || kind == 1) {
            UiBridgeMaterializer mat = new UiBridgeMaterializer(this);
            mat.setApkPath(activeApkPath);
            UiBridgeMaterializer.Result r = mat.apply(env);
            if (r.root != null) {
                sessionMaterializer = mat;
                sPopupMaterializer = new WeakReference<>(mat);
                sessionRootView = r.root;
                replaceGuestRoot(r.root);
            }
        } else {
            UiBridgeMaterializer.Result r = sessionMaterializer.apply(env);
            if (r.root != null && r.root != sessionRootView) {
                sessionRootView = r.root;
                replaceGuestRoot(r.root);
            }
        }
        if (!guestAvailable && sessionRootView != null) {
            guestAvailable = true;
            runStatusView.setText("运行中");
            showGuestContent();
        }
    }

    private void replaceGuestRoot(View root) {
        attachGuestRootScaled(root);
    }

    /**
     * guest 虚拟窗口 540x960 是逻辑坐标系；宿主内容区是真实像素。
     * 用一个铺满的容器托管 guest 根，并在每次尺寸变化时把 540x960
     * 的画面按 x/y 独立缩放铺满宿主（虚拟机显示面口径；命中测试由
     * ViewGroup 的 child matrix 自动换算）。
     */
    private void attachGuestRootScaled(View root) {
        addScaledSurface(root);
    }

    /** 把 540x960 逻辑画面（splash / starting window / guest 根）缩放铺满内容区。 */
    private void addScaledSurface(View content) {
        if (guestSlot == null) return;
        guestSlot.removeAllViews();
        FrameLayout box = new FrameLayout(this);
        box.addView(content, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        guestSlot.addView(box, new FrameLayout.LayoutParams(guestWinW, guestWinH));
        box.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            View viewport = (View) v.getParent();
            if (viewport == null) return;
            int w = viewport.getWidth();
            int h = viewport.getHeight();
            if (w <= 0 || h <= 0) return;
            boolean viewportChanged = lastGuestViewportW > 0 && lastGuestViewportH > 0
                    && (w != lastGuestViewportW || h != lastGuestViewportH);
            lastGuestViewportW = w;
            lastGuestViewportH = h;
            if (viewportChanged && running && sessionMode) {
                int nextW;
                int nextH;
                if (guestLandscape) {
                    nextW = 1920;
                    nextH = 1080;
                } else {
                    float guestDensity = 2.0f;
                    float hostDensity = getResources().getDisplayMetrics().density;
                    nextW = Math.round(w * guestDensity / hostDensity);
                    int desiredHeight = Math.round(nextW * (float) h / w);
                    nextH = Math.max(480, Math.min(desiredHeight, 2000));
                }
                if (nextW != guestWinW || nextH != guestWinH) {
                    guestWinW = nextW;
                    guestWinH = nextH;
                    try {
                        NativeBridge.nativeSetGuestWindowSize(guestWinW, guestWinH);
                    } catch (Throwable ignored) {
                    }
                    v.setLayoutParams(new FrameLayout.LayoutParams(guestWinW, guestWinH));
                }
            }
            v.setPivotX(0f);
            v.setPivotY(0f);
            // guest 窗口比例已按内容区确定，x/y 缩放基本一致；仍取统一比例
            // 兜底（不允许任一轴单独拉伸文字）。
            float sx = w / (float) guestWinW;
            float sy = h / (float) guestWinH;
            float s = Math.min(sx, sy);
            v.setScaleX(s);
            v.setScaleY(s);
            v.setTranslationX((w - guestWinW * s) * 0.5f);
            v.setTranslationY((h - guestWinH * s) * 0.5f);
        });
    }

    private void attachBridgeIfAvailable() {
        guestAvailable = false;
        try {
            byte[] envelope = NativeBridge.nativeGetViewSnapshot();
            if (envelope == null) return;
            UiBridgeMaterializer materializer = new UiBridgeMaterializer(this);
            materializer.setApkPath(activeApkPath);
            UiBridgeMaterializer.Result r = materializer.apply(envelope);
            if (r.root != null) {
                sessionMaterializer = materializer;
                sessionRootView = r.root;
                sPopupMaterializer = new WeakReference<>(materializer);
                attachGuestRootScaled(r.root);
                guestAvailable = true;
            }
        } catch (Throwable error) {
            appendFloatingError("首帧物化失败: " + error);
        }
    }

    // ---- 进度轮询（VM/考卷线程写，互斥快照；UI 400ms 刷新）----

    private void startProgressPoll() {
        stopProgressPoll();
        progressPoll = new Runnable() {
            @Override
            public void run() {
                if (sessionMode && !guestAvailable && !startingWindowApplied) {
                    applyStartingWindowIfAvailable();
                }
                updateProgressLog();
                if (running) handler.postDelayed(this, 400);
            }
        };
        handler.post(progressPoll);
    }

    private void stopProgressPoll() {
        if (progressPoll != null) {
            handler.removeCallbacks(progressPoll);
            progressPoll = null;
        }
    }

    private void updateProgressLog() {
        try {
            String progress = NativeBridge.nativeGetRunProgress();
            if (progress == null) progress = "";
            currentProgressText = progress;
            updateFloatingLog();
            updateActivityLoadingState(progress);
            if (!progress.equals(runLogView.getText().toString())) {
                boolean atBottom = runLogScroll.getChildCount() > 0
                        && runLogScroll.getScrollY() + runLogScroll.getHeight()
                        >= runLogView.getHeight() - 24;
                runLogView.setText(progress);
                if (atBottom) {
                    // 不要用 fullScroll(FOCUS_DOWN)：它会跨窗口 focusSearch 并
                    // requestFocus，把 guest 输入框/下拉的焦点每 400ms 抢走一次
                    // （EditText 打不进字、AutoCompleteTextView 下拉秒关的根因）。
                    runLogScroll.post(() ->
                            runLogScroll.scrollTo(0, runLogView.getBottom()));
                }
            }
        } catch (Throwable error) {
            appendFloatingError("进度读取失败: " + error);
        }
    }

    private void appendFloatingError(String message) {
        if (message == null || message.isEmpty()) return;
        String line = "[Host] " + message.trim();
        if (!hostErrorText.contains(line)) {
            hostErrorText = hostErrorText.isEmpty() ? line : hostErrorText + "\n" + line;
        }
        updateFloatingLog();
    }

    private void updateActivityLoadingState(String progress) {
        if (activityLoadingView == null) return;
        int started = progress.lastIndexOf("session activity resume: starting");
        int finished = progress.lastIndexOf("phase activity.resume[");
        int failed = progress.lastIndexOf("session activity resume failed");
        boolean loading = started >= 0 && started > finished && started > failed;
        activityLoadingView.setVisibility(loading ? View.VISIBLE : View.GONE);
    }

    private void updateFloatingLog() {
        if (guestFloatingLogText == null || guestFloatingLog == null) return;
        String combined = hostErrorText.isEmpty()
                ? currentProgressText
                : hostErrorText + (currentProgressText.isEmpty()
                        ? "" : "\n\n" + currentProgressText);
        String current = guestFloatingLogText.getText().toString();
        if (combined.equals(current)) return;
        guestFloatingLogText.setText(combined);
        String lower = combined.toLowerCase(Locale.ROOT);
        boolean error = lower.contains("fail") || lower.contains("error")
                || lower.contains("exception") || lower.contains("nosuch")
                || lower.contains("错误");
        guestFloatingLogTitle.setText(guestFloatingLogExpanded
                ? (error ? "VM 运行日志 · 错误" : "VM 运行日志")
                : "日志");
        guestFloatingLogTitle.setTextColor(error ? 0xFFFFB4A9 : 0xFFB7D8D0);
        guestFloatingLog.setBackground(card(error ? 0xF23A1114 : 0xF2071C24,
                guestFloatingLogExpanded ? 14 : 24));
        if (guestFloatingLogExpanded) {
            guestFloatingLogScroll.postDelayed(() ->
                    guestFloatingLogScroll.scrollTo(
                            0, guestFloatingLogText.getBottom()), 50);
        }
    }

    // =====================================================================
    // 设备考卷入口（intent 契约保持）
    // =====================================================================

    private void handleIntent(Intent intent) {
        if (intent == null) return;
        if (intent.getBooleanExtra("run_tls_selftest", false)) {
            String host = intent.getStringExtra("tls_host");
            runTlsSelfTest(host == null || host.isEmpty() ? "example.com" : host);
            return;
        }
        boolean zhihuAuto = intent.getBooleanExtra("run_exam", false);
        if (zhihuAuto) runExam();
    }

    /** 知乎 M3 考卷：优先已导入的 zhihu apk；兼容旧 files/zhihu.apk。 */
    private File findZhihuApk() {
        return apkCatalog.findByNamePart("zhihu");
    }

    private void runExam() {
        File apk = findZhihuApk();
        if (apk == null) {
            Toast.makeText(this, "未导入知乎 APK（桌面 + 导入）", Toast.LENGTH_LONG).show();
            return;
        }
        if (running) return;
        guestSlot.removeAllViews();
        running = true;
        showRunning("知乎考试", "运行中…");
        NativeBridge.nativeClearRunProgress();
        runLogView.setText("");
        startProgressPoll();
        Log.i(TAG, "exam start");
        new Thread(() -> {
            final String result = DiagnosticsRunner.runZhihu(this, apk.getAbsolutePath());
            handler.post(() -> {
                finishRun("知乎考试", result);
                DiagnosticsRunner.log(TAG, result, "EXAM DONE");
            });
        }, "dexvm-exam").start();
    }

    /** 设备 TLS 桥接自检（guest SSLContext/SSLSocket -> 宿主 TlsBridge）。 */
    private void runTlsSelfTest(final String host) {
        if (running) return;
        running = true;
        showRunning("TLS 自检", "连接 " + host + "…");
        NativeBridge.nativeClearRunProgress();
        runLogView.setText("");
        startProgressPoll();
        new Thread(() -> {
            final String report = DiagnosticsRunner.runTls(this, host);
            handler.post(() -> finishRun("TLS 自检", report));
            DiagnosticsRunner.log("DexVmTlsSelfTest", report, "TLS SELFTEST DONE");
        }, "dexvm-tls-selftest").start();
    }

    // =====================================================================
    // 网格适配器（应用瓦片 + "+"导入瓦片）
    // =====================================================================

    private final class GridAdapter extends BaseAdapter {
        @Override
        public int getCount() {
            return apps.size() + 1;
        }

        @Override
        public Object getItem(int position) {
            return position < apps.size() ? apps.get(position) : null;
        }

        @Override
        public long getItemId(int position) {
            return position;
        }

        @Override
        public View getView(int position, View convertView, ViewGroup parent) {
            LinearLayout tile = new LinearLayout(MainActivity.this);
            tile.setOrientation(LinearLayout.VERTICAL);
            tile.setGravity(Gravity.CENTER_HORIZONTAL);

            FrameLayout iconBox = new FrameLayout(MainActivity.this);
            iconBox.setBackground(card(COLOR_CARD_SOFT, 18));
            tile.addView(iconBox, new LinearLayout.LayoutParams(dp(64), dp(64)));

            if (position < apps.size()) {
                ApkEntry app = apps.get(position);
                if (app.icon != null) {
                    ImageView icon = new ImageView(MainActivity.this);
                    icon.setImageDrawable(app.icon);
                    int pad = dp(12);
                    icon.setPadding(pad, pad, pad, pad);
                    iconBox.addView(icon, new FrameLayout.LayoutParams(
                            FrameLayout.LayoutParams.MATCH_PARENT,
                            FrameLayout.LayoutParams.MATCH_PARENT));
                } else {
                    TextView glyph = new TextView(MainActivity.this);
                    String label = app.label == null || app.label.isEmpty() ? "?" : app.label;
                    glyph.setText(label.substring(0, 1).toUpperCase(Locale.getDefault()));
                    glyph.setTextColor(COLOR_ACCENT);
                    glyph.setTextSize(TypedValue.COMPLEX_UNIT_SP, 22);
                    glyph.setTypeface(Typeface.DEFAULT_BOLD);
                    glyph.setGravity(Gravity.CENTER);
                    iconBox.addView(glyph, new FrameLayout.LayoutParams(
                            FrameLayout.LayoutParams.MATCH_PARENT,
                            FrameLayout.LayoutParams.MATCH_PARENT));
                }
                TextView name = new TextView(MainActivity.this);
                name.setText(app.label);
                name.setTextColor(COLOR_TEXT);
                name.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
                name.setGravity(Gravity.CENTER);
                name.setMaxLines(2);
                name.setPadding(0, dp(5), 0, 0);
                tile.addView(name);
            } else {
                TextView plus = new TextView(MainActivity.this);
                plus.setText("+");
                plus.setTextColor(COLOR_TEXT_SECONDARY);
                plus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 30);
                plus.setGravity(Gravity.CENTER);
                iconBox.addView(plus, new FrameLayout.LayoutParams(
                        FrameLayout.LayoutParams.MATCH_PARENT,
                        FrameLayout.LayoutParams.MATCH_PARENT));
                TextView label = new TextView(MainActivity.this);
                label.setText("导入 APK");
                label.setTextColor(COLOR_TEXT_SECONDARY);
                label.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
                label.setGravity(Gravity.CENTER);
                label.setPadding(0, dp(5), 0, 0);
                tile.addView(label);
            }
            return tile;
        }
    }

    // ---- 小工具 ----

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private GradientDrawable card(int color, float radiusDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radiusDp));
        return d;
    }
}
