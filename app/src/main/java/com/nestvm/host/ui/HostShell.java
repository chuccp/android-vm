package com.nestvm.host.ui;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.os.Build;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.RippleDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ScrollView;
import android.widget.TextView;

import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.catalog.AppShortcut;
import com.nestvm.host.catalog.AppShortcutStore;
import com.nestvm.host.settings.VmSettings;
import com.nestvm.host.runtime.SurfaceHost;
import com.nestvm.host.runtime.HostServiceSnapshot;

import java.util.List;

/**
 * Builds and owns the host Activity view hierarchy. Session state remains in the
 * Activity/coordinator; this shell only exposes controls and forwards user
 * actions through a small callback contract.
 */
final class HostShell {
    interface Delegate {
        void openApp(ApkEntry entry);

        void openAppShortcut(ApkEntry entry, AppShortcut shortcut);

        boolean isAppBackgroundRunning(ApkEntry entry);

        void importApk();

        void removeApp(ApkEntry entry);

        void onBackRequested();

        /** 悬浮控制条：向当前前台 guest 注入 Android BACK 键。 */
        void onGuestBackPressed();

        /** 悬浮控制条：回到宿主桌面（guest 会话保留在后台/前台暂停）。 */
        void onHomePressed();

        /** 悬浮控制条：最近任务切换器（多 AppProcess 会话互切）。 */
        void onRecentsPressed();

        boolean canResizeSurface();

        void onFirstFrame();

        void onSurfaceError(String message, Throwable error);
    }

    final FrameLayout root;
    final View desktopView;
    final View runningView;
    final GridView appGrid;
    final TextView runTitleView;
    final TextView runStatusView;
    final FrameLayout guestSlot;
    final View runningHeaderView;
    final LinearLayout guestActionBar;
    final TextView guestActionTitle;
    final FrameLayout guestCardView;
    final FrameLayout.LayoutParams guestCardLayoutParams;
    final LinearLayout guestFloatingLog;
    final TextView guestFloatingLogTitle;
    final TextView guestFloatingLogToggle;
    final TextView guestFloatingLogText;
    final ScrollView guestFloatingLogScroll;
    final SurfaceHost surfaceHost;
    /** 边框可缩进控制条：Android 三键（返回/桌面/切换）+ 日志按钮。 */
    final FrameLayout guestControlDock;
    final DebugOverlayView debugOverlay;
    final SettingsView settingsView;
    private TextView dockHandle;
    private LinearLayout dockPanel;

    private final Activity activity;
    private Drawable desktopBackground;
    private boolean guestFloatingLogExpanded;
    private boolean controlDockExpanded;
    private boolean controlDockOnRight;
    private boolean controlDockDragging;
    private boolean controlDockPosInitialized;
    private int controlDockPosY;
    private float controlDockDownRawX;
    private float controlDockDownRawY;
    private int controlDockDownTop;
    private boolean floatingLogPosInitialized;
    private boolean floatingLogDragging;
    private int floatingLogPosX;
    private int floatingLogPosY;
    private float floatingLogDownRawX;
    private float floatingLogDownRawY;
    private int floatingLogDownLeft;
    private int floatingLogDownTop;
    private final int floatingLogTouchSlop;

    HostShell(Activity activity, List<ApkEntry> apps, String activeApkPath,
              java.util.function.BooleanSupplier landscape, Delegate delegate) {
        this.activity = activity;
        floatingLogTouchSlop = ViewConfiguration.get(activity).getScaledTouchSlop();
        root = new FrameLayout(activity);
        root.setBackground(new DesktopBackdrop(HostTheme.BG_TOP, HostTheme.BG_BOTTOM));

        Desktop desktop = buildDesktop(apps, delegate);
        desktopView = desktop.view;
        appGrid = desktop.grid;

        Running running = buildRunning(activeApkPath, landscape, delegate);
        runningView = running.view;
        runTitleView = running.title;
        runStatusView = running.status;
        guestSlot = running.guestSlot;
        runningHeaderView = running.header;
        guestActionBar = running.actionBar;
        guestActionTitle = running.actionTitle;
        guestCardView = running.guestCard;
        guestCardLayoutParams = running.guestCardParams;
        surfaceHost = running.surfaceHost;

        FloatingLog floating = buildFloatingLog();
        guestFloatingLog = floating.view;
        guestFloatingLogTitle = floating.title;
        guestFloatingLogToggle = floating.toggle;
        guestFloatingLogText = floating.text;
        guestFloatingLogScroll = floating.scroll;
        guestControlDock = buildControlDock(delegate);
        debugOverlay = new DebugOverlayView(activity);
        debugOverlay.setDebugEnabled(VmSettings.isDebugModeEnabled(activity));

        runningView.setVisibility(View.GONE);
        root.addView(desktopView);
        root.addView(runningView);
        settingsView = new SettingsView(activity, apps, new SettingsView.Listener() {
            @Override
            public void onLocaleChanged() {
                final android.content.Context appContext = activity.getApplicationContext();
                new Thread(() -> HostServiceSnapshot.push(appContext),
                        "nestvm-locale-push").start();
            }

            @Override
            public void onNetworkSettingsChanged() {
                final android.content.Context appContext = activity.getApplicationContext();
                new Thread(() -> HostServiceSnapshot.push(appContext),
                        "nestvm-network-push").start();
            }

            @Override
            public void onLocationSettingsChanged() {
                final android.content.Context appContext = activity.getApplicationContext();
                new Thread(() -> HostServiceSnapshot.push(appContext),
                        "nestvm-location-push").start();
            }

            @Override
            public void onDebugModeChanged(boolean enabled) {
                debugOverlay.setDebugEnabled(enabled);
            }

            @Override
            public void onClosed() {
                desktopView.setVisibility(View.VISIBLE);
                guestControlDock.setVisibility(View.VISIBLE);
            }
        });
        root.addView(settingsView.root, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        FrameLayout.LayoutParams logParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, HostTheme.dp(activity, 232));
        logParams.gravity = Gravity.BOTTOM;
        logParams.setMargins(HostTheme.dp(activity, 16), 0,
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 18));
        root.addView(guestFloatingLog, logParams);
        FrameLayout.LayoutParams dockParams = new FrameLayout.LayoutParams(
                HostTheme.dp(activity, 24), HostTheme.dp(activity, 52));
        dockParams.gravity = Gravity.TOP | Gravity.START;
        root.addView(guestControlDock, dockParams);
        FrameLayout.LayoutParams debugParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT);
        debugParams.gravity = Gravity.TOP | Gravity.END;
        debugParams.setMargins(0, HostTheme.dp(activity, 30),
                HostTheme.dp(activity, 10), 0);
        root.addView(debugOverlay, debugParams);
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            HostServiceSnapshot.updateWindowInsets(activity, insets);
            // Guest 画面是独立显示器：逻辑视口必须始终等于整块屏幕（与直装 Activity
            // 的窗口口径一致），系统栏只以 inset 方式下发给 guest 自行处理，不能把
            // 宿主根布局 padding 后再把缩小后的区域当成 guest 窗口尺寸——那会让 guest
            // 在启动瞬间按“屏幕减状态栏”的尺寸计算密度/布局，随后全屏又变更尺寸，
            // 缓存了旧尺寸的自适应布局就会整体放大或偏移。这里只给宿主桌面/设置页
            // 让出系统栏，运行中的 guest 容器保持全屏尺寸。
            view.setPadding(0, 0, 0, 0);
            int l = insets.getSystemWindowInsetLeft();
            int t = insets.getSystemWindowInsetTop();
            int r = insets.getSystemWindowInsetRight();
            int b = insets.getSystemWindowInsetBottom();
            desktopView.setPadding(l, t, r, b);
            if (settingsView != null && settingsView.root != null) {
                settingsView.root.setPadding(l, t, r, b);
            }
            return insets;
        });
        root.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
            if ((r - l) != (oldR - oldL) || (b - t) != (oldB - oldT)) {
                applyControlDockLayout();
            }
        });
        activity.setContentView(root);
        setFloatingLogExpanded(false);
        applyControlDockLayout();
    }

    /** 运行 VM 应用时把根背景铺成状态栏颜色（Android 15 状态栏透明，系统图标叠在该区域上）。 */
    void setGuestStatusBackdrop(int color) {
        if (desktopBackground == null) desktopBackground = root.getBackground();
        root.setBackgroundColor(color);
    }

    void restoreDesktopBackdrop() {
        if (desktopBackground != null) {
            root.setBackground(desktopBackground);
            desktopBackground = null;
        }
    }

    void resetFloatingLog() {
        guestFloatingLogText.setText("");
        guestFloatingLogTitle.setText("VM 运行日志");
        guestFloatingLogTitle.setTextColor(0xFFDCE7F7);
        setFloatingLogExpanded(false);
    }

    void notifyAppsChanged() {
        ((ApkGridAdapter) appGrid.getAdapter()).notifyDataSetChanged();
    }

    void openSettings() {
        desktopView.setVisibility(View.VISIBLE);
        debugOverlay.setAppVisible(false);
        setFloatingLogExpanded(false);
        guestControlDock.setVisibility(View.GONE);
        settingsView.open();
    }

    void openAppInfo(ApkEntry app) {
        desktopView.setVisibility(View.VISIBLE);
        debugOverlay.setAppVisible(false);
        setFloatingLogExpanded(false);
        guestControlDock.setVisibility(View.GONE);
        settingsView.openAppInfo(app);
    }

    /** 桌面图标长按菜单：应用自身快捷方式在前，随后是固定项。 */
    private void showAppContextMenu(View anchor, ApkEntry app, Delegate delegate) {
        PopupMenu menu = new PopupMenu(activity, anchor);
        final java.util.List<AppShortcut> shortcuts = AppShortcutStore.load(activity, app);
        int shortcutIdBase = 1000;
        for (int i = 0; i < shortcuts.size(); i++) {
            AppShortcut shortcut = shortcuts.get(i);
            menu.getMenu().add(1, shortcutIdBase + i, i, shortcut.label);
        }
        menu.getMenu().add(0, 1, 100, "打开");
        menu.getMenu().add(0, 2, 101, "查看应用信息");
        menu.getMenu().add(0, 3, 102, "卸载");
        menu.setOnMenuItemClickListener(item -> {
            int id = item.getItemId();
            if (id >= shortcutIdBase) {
                int index = id - shortcutIdBase;
                if (index < shortcuts.size()) {
                    delegate.openAppShortcut(app, shortcuts.get(index));
                    return true;
                }
            }
            switch (id) {
                case 1:
                    delegate.openApp(app);
                    return true;
                case 2:
                    openAppInfo(app);
                    return true;
                case 3:
                    delegate.removeApp(app);
                    return true;
                default:
                    return false;
            }
        });
        menu.show();
    }

    void closeSettings() {
        settingsView.close();
    }

    boolean handleSettingsBack() {
        return settingsView.handleBack();
    }

    boolean handleSettingsPermissionResult(int requestCode) {
        return settingsView.onRequestPermissionsResult(requestCode);
    }

    /** guest 应用是否处于前台显示：调试浮窗仅在打开应用时显示。 */
    void setGuestVisible(boolean visible) {
        if (debugOverlay != null) debugOverlay.setAppVisible(visible);
    }

    void release() {
        if (debugOverlay != null) debugOverlay.release();
    }

    boolean isFloatingLogExpanded() {
        return guestFloatingLogExpanded;
    }

    /**
     * 日志面板（由边框控制条的“日志”按钮展开/收起）。控制条本身常驻边框，
     * 原悬浮日志按钮不再占用画面。
     */
    void setFloatingLogExpanded(boolean expanded) {
        guestFloatingLogExpanded = expanded;
        if (expanded) {
            FrameLayout.LayoutParams frameParams = new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, HostTheme.dp(activity, 232));
            frameParams.gravity = Gravity.BOTTOM;
            frameParams.setMargins(HostTheme.dp(activity, 16), 0,
                    HostTheme.dp(activity, 16), HostTheme.dp(activity, 18));
            guestFloatingLog.setLayoutParams(frameParams);
            guestFloatingLog.setVisibility(View.VISIBLE);
            guestFloatingLogTitle.setText("VM 运行日志");
            guestFloatingLogTitle.setTextColor(0xFFE7EFFA);
            guestFloatingLogTitle.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            guestFloatingLogToggle.setVisibility(View.VISIBLE);
            guestFloatingLogToggle.setText("收起");
            guestFloatingLogToggle.setTextColor(0xFFD6E3F5);
            guestFloatingLogToggle.setBackground(HostTheme.card(activity, 0x1FFFFFFF, 10));
            guestFloatingLogToggle.setPadding(HostTheme.dp(activity, 10), HostTheme.dp(activity, 4),
                    HostTheme.dp(activity, 10), HostTheme.dp(activity, 4));
            guestFloatingLogScroll.setVisibility(View.VISIBLE);
            guestFloatingLog.setBackground(HostTheme.card(activity, 0xF5111A2B, 20));
            guestFloatingLog.setPadding(HostTheme.dp(activity, 14), HostTheme.dp(activity, 10),
                    HostTheme.dp(activity, 14), HostTheme.dp(activity, 10));
            View floatingHeader = guestFloatingLogTitle.getParent() instanceof View v ? v : null;
            if (floatingHeader != null) floatingHeader.setClickable(true);
            guestFloatingLogScroll.post(() ->
                    guestFloatingLogScroll.scrollTo(0, guestFloatingLogText.getBottom()));
        } else {
            guestFloatingLog.setVisibility(View.GONE);
            View floatingHeader = guestFloatingLogTitle.getParent() instanceof View v ? v : null;
            if (floatingHeader != null) floatingHeader.setClickable(false);
        }
    }

    // ---- 边框可缩进控制条：Android 返回 / 桌面 / 任务切换 三键 + 日志 ----

    private FrameLayout buildControlDock(Delegate delegate) {
        FrameLayout dock = new FrameLayout(activity);
        dock.setClickable(true);
        dock.setClipToPadding(false);
        // 贴边停靠：排除系统边缘返回手势区，避免点击/拖动控制条被系统吞掉。
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            dock.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
                if (r - l > 0 && b - t > 0) {
                    v.setSystemGestureExclusionRects(java.util.Collections.singletonList(
                            new Rect(0, 0, r - l, b - t)));
                }
            });
        }

        dockHandle = text("⋮", 16, 0xFF5B729A);
        dockHandle.setTypeface(Typeface.DEFAULT_BOLD);
        dockHandle.setGravity(Gravity.CENTER);
        dockHandle.setContentDescription("控制条，拖动移动位置，点击展开");
        dockHandle.setOnTouchListener((view, event) -> {
            if (controlDockExpanded) return false;
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    controlDockDragging = false;
                    controlDockPosInitialized = true;
                    controlDockDownRawX = event.getRawX();
                    controlDockDownRawY = event.getRawY();
                    controlDockDownTop = controlDockPosY;
                    return true;
                case MotionEvent.ACTION_MOVE: {
                    float dx = event.getRawX() - controlDockDownRawX;
                    float dy = event.getRawY() - controlDockDownRawY;
                    if (!controlDockDragging
                            && Math.hypot(dx, dy) > floatingLogTouchSlop) {
                        controlDockDragging = true;
                    }
                    if (controlDockDragging) {
                        controlDockPosY = Math.max(0, controlDockDownTop + Math.round(dy));
                        applyControlDockLayout();
                    }
                    return true;
                }
                case MotionEvent.ACTION_UP:
                    if (controlDockDragging) {
                        controlDockDragging = false;
                        float sideX = event.getRawX();
                        int rootW = root.getWidth();
                        controlDockOnRight = rootW > 0 && sideX > rootW / 2f;
                        controlDockPosY = Math.max(0, controlDockPosY);
                        applyControlDockLayout();
                    } else {
                        setControlDockExpanded(true);
                    }
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    controlDockDragging = false;
                    applyControlDockLayout();
                    return true;
                default:
                    return false;
            }
        });
        dock.addView(dockHandle, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        dockPanel = new LinearLayout(activity);
        dockPanel.setOrientation(LinearLayout.VERTICAL);
        dockPanel.setGravity(Gravity.CENTER_HORIZONTAL);
        dockPanel.setPadding(HostTheme.dp(activity, 3), HostTheme.dp(activity, 4),
                HostTheme.dp(activity, 3), HostTheme.dp(activity, 4));
        addDockButton(dockPanel, "‹", "返回", delegate::onGuestBackPressed);
        addDockButton(dockPanel, "⌂", "桌面", delegate::onHomePressed);
        addDockButton(dockPanel, "▢", "切换", delegate::onRecentsPressed);
        addDockButton(dockPanel, "≡", "日志", () ->
                setFloatingLogExpanded(!guestFloatingLogExpanded));
        addDockButton(dockPanel, "×", "收起", () -> setControlDockExpanded(false));
        dockPanel.setVisibility(View.GONE);
        dock.addView(dockPanel, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT));
        return dock;
    }

    private void applyControlDockLayout() {
        if (guestControlDock == null) return;
        int availW = root.getWidth() - root.getPaddingLeft() - root.getPaddingRight();
        int availH = root.getHeight() - root.getPaddingTop() - root.getPaddingBottom();
        if (availW <= 0 || availH <= 0) return;
        int handleW = HostTheme.dp(activity, 24);
        int handleH = HostTheme.dp(activity, 52);
        int expandedW = HostTheme.dp(activity, 56);
        if (!controlDockPosInitialized) {
            controlDockPosY = Math.max(0, (availH - handleH) / 2);
            controlDockPosInitialized = true;
        }
        int width = controlDockExpanded ? expandedW : handleW;
        int estimatedH = controlDockExpanded
                ? HostTheme.dp(activity, 276) : handleH;
        controlDockPosY = Math.max(0, Math.min(controlDockPosY,
                Math.max(0, availH - (controlDockExpanded ? estimatedH : handleH))));
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                width, controlDockExpanded
                        ? FrameLayout.LayoutParams.WRAP_CONTENT : handleH);
        lp.gravity = Gravity.TOP | Gravity.START;
        int edgeInset = HostTheme.dp(activity, 4);
        int x = controlDockOnRight
                ? Math.max(edgeInset, availW - width - edgeInset) : edgeInset;
        lp.setMargins(x, controlDockPosY, 0, 0);
        guestControlDock.setLayoutParams(lp);
        guestControlDock.setBackground(HostTheme.glowCard(activity,
                controlDockExpanded ? 0xFBFFFFFF : 0xF4FFFFFF,
                controlDockExpanded ? 22 : 14, 0xFFB9D1F5, 0xFF3B82F6));
        guestControlDock.setElevation(HostTheme.dp(activity,
                controlDockExpanded ? 8 : 5));
        if (dockHandle != null) dockHandle.setVisibility(controlDockExpanded ? View.GONE : View.VISIBLE);
        if (dockPanel != null) dockPanel.setVisibility(controlDockExpanded ? View.VISIBLE : View.GONE);
    }

    private void setControlDockExpanded(boolean expanded) {
        controlDockExpanded = expanded;
        applyControlDockLayout();
    }

    /** 收起边框控制条（打开最近任务卡片等全屏浮层前调用）。 */
    void collapseControlDock() {
        if (controlDockExpanded) setControlDockExpanded(false);
    }

    private void addDockButton(LinearLayout panel, String glyphText, String label,
                               Runnable action) {
        LinearLayout button = new LinearLayout(activity);
        button.setOrientation(LinearLayout.VERTICAL);
        button.setGravity(Gravity.CENTER_HORIZONTAL);
        button.setPadding(0, HostTheme.dp(activity, 6), 0, HostTheme.dp(activity, 6));
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x1F315CAB), null,
                HostTheme.card(activity, 0xFFFFFFFF, 12)));
        button.setContentDescription(label);
        button.setOnClickListener(view -> action.run());

        TextView glyph = text(glyphText, "‹".equals(glyphText) ? 22f : 17f, 0xFF33507F);
        glyph.setTypeface(Typeface.DEFAULT_BOLD);
        glyph.setGravity(Gravity.CENTER);
        button.addView(glyph, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        TextView caption = text(label, 10, 0xFF5B6B82);
        caption.setGravity(Gravity.CENTER);
        caption.setPadding(0, HostTheme.dp(activity, 1), 0, 0);
        button.addView(caption, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = HostTheme.dp(activity, 1);
        lp.bottomMargin = HostTheme.dp(activity, 1);
        panel.addView(button, lp);
    }

    private Desktop buildDesktop(List<ApkEntry> apps, Delegate delegate) {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);

        GridView grid = new GridView(activity);
        grid.setNumColumns(4);
        grid.setHorizontalSpacing(HostTheme.dp(activity, 6));
        grid.setVerticalSpacing(HostTheme.dp(activity, 14));
        grid.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 8),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 8));
        grid.setClipToPadding(false);
        grid.setSelector(new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
        grid.setAdapter(new ApkGridAdapter(activity, apps, delegate::isAppBackgroundRunning));
        grid.setOnItemClickListener((parent, view, position, id) -> {
            if (position < apps.size()) {
                delegate.openApp(apps.get(position));
            } else if (position == apps.size()) {
                openSettings();
            } else {
                delegate.importApk();
            }
        });
        grid.setOnItemLongClickListener((parent, view, position, id) -> {
            if (position < apps.size()) {
                showAppContextMenu(view, apps.get(position), delegate);
                return true;
            }
            return true;
        });
        column.addView(grid, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        return new Desktop(column, grid);
    }

    private Running buildRunning(String activeApkPath,
                                 java.util.function.BooleanSupplier landscape,
                                 Delegate delegate) {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);

        LinearLayout header = new LinearLayout(activity);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 12),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 8));
        TextView back = text("‹ 桌面", 14, HostTheme.ACCENT);
        back.setPadding(HostTheme.dp(activity, 8), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 8), HostTheme.dp(activity, 6));
        back.setOnClickListener(view -> delegate.onBackRequested());
        header.addView(back);

        TextView title = text("", 16, HostTheme.TEXT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(HostTheme.dp(activity, 8), 0, HostTheme.dp(activity, 8), 0);
        header.addView(title, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView status = text("", 11, HostTheme.ACCENT);
        header.addView(status);
        column.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        LinearLayout actionBar = new LinearLayout(activity);
        actionBar.setOrientation(LinearLayout.HORIZONTAL);
        actionBar.setGravity(Gravity.CENTER_VERTICAL);
        actionBar.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 24),
                HostTheme.dp(activity, 16), 0);
        actionBar.setBackgroundColor(Color.WHITE);
        TextView actionTitle = text("", 20, HostTheme.TEXT);
        actionTitle.setTypeface(Typeface.DEFAULT_BOLD);
        actionBar.addView(actionTitle, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        actionBar.setVisibility(View.GONE);

        FrameLayout content = new FrameLayout(activity);
        column.addView(content, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        FrameLayout guestCard = new FrameLayout(activity);
        guestCard.setBackground(HostTheme.card(activity, HostTheme.CARD_SOFT, 20));
        guestCard.setPadding(HostTheme.dp(activity, 6), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 6), HostTheme.dp(activity, 6));
        guestCard.setVisibility(View.GONE);
        FrameLayout.LayoutParams guestCardParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT);
        guestCardParams.setMargins(HostTheme.dp(activity, 12), 0,
                HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
        content.addView(guestCard, guestCardParams);
        FrameLayout guestSlot = new FrameLayout(activity);
        guestCard.addView(guestSlot, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        SurfaceHost surface = new SurfaceHost(
                activity, guestSlot, activeApkPath, landscape,
                new SurfaceHost.Listener() {
                    @Override
                    public boolean canResize() {
                        return delegate.canResizeSurface();
                    }

                    @Override
                    public void onFirstFrame() {
                        delegate.onFirstFrame();
                    }

                    @Override
                    public void onError(String message, Throwable error) {
                        delegate.onSurfaceError(message, error);
                    }
                });

        FrameLayout.LayoutParams actionParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, HostTheme.dp(activity, 75));
        actionParams.gravity = Gravity.TOP;
        content.addView(actionBar, actionParams);

        return new Running(column, title, status, guestSlot, header,
                actionBar, actionTitle, guestCard, guestCardParams, surface);
    }

    private FloatingLog buildFloatingLog() {
        LinearLayout floating = new LinearLayout(activity);
        floating.setOrientation(LinearLayout.VERTICAL);
        floating.setBackground(HostTheme.card(activity, 0xF5111A2B, 20));
        floating.setGravity(Gravity.CENTER);
        floating.setPadding(HostTheme.dp(activity, 4), 0, HostTheme.dp(activity, 4), 0);
        floating.setVisibility(View.VISIBLE);

        LinearLayout header = new LinearLayout(activity);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(0, HostTheme.dp(activity, 6), 0, HostTheme.dp(activity, 6));
        TextView title = text("VM 运行日志", 12, 0xFFDCE7F7);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        header.addView(title, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView toggle = text("收起", 11, 0xFFD6E3F5);
        toggle.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 4),
                HostTheme.dp(activity, 4), HostTheme.dp(activity, 4));
        toggle.setVisibility(View.GONE);
        header.addView(toggle);
        header.setOnClickListener(view -> {
            if (guestFloatingLogExpanded) setFloatingLogExpanded(false);
        });
        header.setClickable(false);
        floating.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        scroll.setFillViewport(true);
        scroll.setVisibility(View.GONE);
        TextView content = text("", 10, 0xFFCAD8EA);
        content.setTypeface(Typeface.MONOSPACE);
        content.setTextIsSelectable(true);
        content.setBreakStrategy(android.text.Layout.BREAK_STRATEGY_SIMPLE);
        content.setHyphenationFrequency(android.text.Layout.HYPHENATION_FREQUENCY_NONE);
        content.setLineSpacing(0f, 1.35f);
        scroll.addView(content);
        floating.addView(scroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        // 贴边停靠时避免系统手势导航把拖动识别为返回手势。
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            floating.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
                if (r - l > 0 && b - t > 0) {
                    v.setSystemGestureExclusionRects(java.util.Collections.singletonList(
                            new Rect(0, 0, r - l, b - t)));
                }
            });
        }
        return new FloatingLog(floating, title, toggle, content, scroll);
    }

    private TextView text(String value, float sizeSp, int color) {
        TextView view = new TextView(activity);
        view.setText(value);
        view.setTextColor(color);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        return view;
    }

    private record Desktop(View view, GridView grid) {}

    private record FloatingLog(LinearLayout view, TextView title, TextView toggle,
                               TextView text, ScrollView scroll) {}

    private record Running(View view, TextView title, TextView status,
                           FrameLayout guestSlot, View header, LinearLayout actionBar,
                           TextView actionTitle, FrameLayout guestCard,
                           FrameLayout.LayoutParams guestCardParams,
                           SurfaceHost surfaceHost) {}
}
