package com.dexvm.host.ui;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.runtime.GuestSurfaceHost;
import com.dexvm.host.runtime.HostServiceSnapshot;

import java.util.List;

/**
 * Builds and owns the host Activity view hierarchy. Session state remains in the
 * Activity/coordinator; this shell only exposes controls and forwards user
 * actions through a small callback contract.
 */
final class HostShell {
    interface Delegate {
        void openApp(ApkEntry entry);

        void importApk();

        void removeApp(ApkEntry entry);

        void onBackRequested();

        void toggleLog();

        boolean canResizeSurface();

        void onFirstFrame();

        void onSurfaceError(String message, Throwable error);
    }

    final FrameLayout root;
    final View desktopView;
    final View runningView;
    final TextView appCountView;
    final GridView appGrid;
    final TextView runTitleView;
    final TextView runStatusView;
    final TextView runLogView;
    final ScrollView runLogScroll;
    final FrameLayout guestSlot;
    final View runningHeaderView;
    final LinearLayout guestActionBar;
    final TextView guestActionTitle;
    final FrameLayout guestCardView;
    final FrameLayout.LayoutParams guestCardLayoutParams;
    final FrameLayout logCardView;
    final TextView logToggleView;
    final LinearLayout guestFloatingLog;
    final TextView guestFloatingLogTitle;
    final TextView guestFloatingLogToggle;
    final TextView guestFloatingLogText;
    final ScrollView guestFloatingLogScroll;
    final TextView activityLoadingView;
    final GuestSurfaceHost surfaceHost;

    private final Activity activity;
    private boolean guestFloatingLogExpanded;

    HostShell(Activity activity, List<ApkEntry> apps, String activeApkPath,
              java.util.function.BooleanSupplier landscape, Delegate delegate) {
        this.activity = activity;
        root = new FrameLayout(activity);
        root.setBackground(new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0xFFFBFCFE, 0xFFEDF2FA, HostTheme.BG_BOTTOM}));

        Desktop desktop = buildDesktop(apps, delegate);
        desktopView = desktop.view;
        appCountView = desktop.appCount;
        appGrid = desktop.grid;

        Running running = buildRunning(activeApkPath, landscape, delegate);
        runningView = running.view;
        runTitleView = running.title;
        runStatusView = running.status;
        runLogView = running.log;
        runLogScroll = running.logScroll;
        guestSlot = running.guestSlot;
        runningHeaderView = running.header;
        guestActionBar = running.actionBar;
        guestActionTitle = running.actionTitle;
        guestCardView = running.guestCard;
        guestCardLayoutParams = running.guestCardParams;
        logCardView = running.logCard;
        logToggleView = running.logToggle;
        guestFloatingLog = running.floatingLog;
        guestFloatingLogTitle = running.floatingTitle;
        guestFloatingLogToggle = running.floatingToggle;
        guestFloatingLogText = running.floatingText;
        guestFloatingLogScroll = running.floatingScroll;
        activityLoadingView = running.loading;
        surfaceHost = running.surfaceHost;

        runningView.setVisibility(View.GONE);
        root.addView(desktopView);
        root.addView(runningView);
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            HostServiceSnapshot.updateWindowInsets(insets);
            view.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                    insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
            return insets;
        });
        activity.setContentView(root);
        setFloatingLogExpanded(false);
    }

    void resetFloatingLog() {
        guestFloatingLogExpanded = false;
        guestFloatingLogText.setText("");
        guestFloatingLogTitle.setText("VM 运行日志");
        guestFloatingLogTitle.setTextColor(0xFFB7D8D0);
        setFloatingLogExpanded(false);
    }

    void notifyAppsChanged(int count, int runningCount) {
        ((ApkGridAdapter) appGrid.getAdapter()).notifyDataSetChanged();
        appCountView.setText(runningCount > 0
                ? count + " 个应用 · " + runningCount + " 个运行中"
                : count + " 个应用");
    }

    boolean isFloatingLogExpanded() {
        return guestFloatingLogExpanded;
    }

    void setFloatingLogExpanded(boolean expanded) {
        guestFloatingLogExpanded = expanded;
        ViewGroup.LayoutParams params = guestFloatingLog.getLayoutParams();
        if (params instanceof FrameLayout.LayoutParams frameParams) {
            frameParams.width = expanded
                    ? FrameLayout.LayoutParams.MATCH_PARENT : HostTheme.dp(activity, 48);
            frameParams.height = HostTheme.dp(activity, expanded ? 220 : 48);
            if (expanded) {
                frameParams.setMargins(HostTheme.dp(activity, 12), 0,
                        HostTheme.dp(activity, 12), HostTheme.dp(activity, 16));
            } else {
                frameParams.setMargins(0, 0, HostTheme.dp(activity, 16),
                        HostTheme.dp(activity, 16));
            }
            frameParams.gravity = Gravity.BOTTOM | Gravity.END;
        } else {
            params.width = expanded
                    ? ViewGroup.LayoutParams.MATCH_PARENT : HostTheme.dp(activity, 48);
            params.height = HostTheme.dp(activity, expanded ? 220 : 48);
        }
        guestFloatingLog.setLayoutParams(params);
        guestFloatingLog.setGravity(expanded ? Gravity.TOP : Gravity.CENTER);
        guestFloatingLog.setPadding(
                expanded ? HostTheme.dp(activity, 12) : HostTheme.dp(activity, 4), 0,
                expanded ? HostTheme.dp(activity, 12) : HostTheme.dp(activity, 4),
                expanded ? HostTheme.dp(activity, 8) : 0);
        guestFloatingLogTitle.setText(expanded ? "VM 运行日志" : "日志");
        guestFloatingLogTitle.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        guestFloatingLogToggle.setVisibility(expanded ? View.VISIBLE : View.GONE);
        guestFloatingLogScroll.setVisibility(expanded ? View.VISIBLE : View.GONE);
        guestFloatingLog.setBackground(HostTheme.card(
                activity, 0xF2071C24, expanded ? 14 : 24));
        if (expanded) {
            guestFloatingLogToggle.setText("收起");
            guestFloatingLogScroll.post(() ->
                    guestFloatingLogScroll.scrollTo(0, guestFloatingLogText.getBottom()));
        }
    }

    private Desktop buildDesktop(List<ApkEntry> apps, Delegate delegate) {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);

        LinearLayout header = new LinearLayout(activity);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(HostTheme.dp(activity, 22), HostTheme.dp(activity, 16),
                HostTheme.dp(activity, 22), HostTheme.dp(activity, 10));
        TextView title = text("DexVM", 24, HostTheme.TEXT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(title);
        TextView subtitle = text("  自研 DEX 虚拟机", 12, HostTheme.TEXT_SECONDARY);
        subtitle.setPadding(0, HostTheme.dp(activity, 8), 0, 0);
        header.addView(subtitle);
        header.addView(new View(activity), new LinearLayout.LayoutParams(0, 1, 1f));
        TextView count = text("", 11, HostTheme.TEXT_SECONDARY);
        header.addView(count);
        column.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        GridView grid = new GridView(activity);
        grid.setNumColumns(4);
        grid.setHorizontalSpacing(HostTheme.dp(activity, 6));
        grid.setVerticalSpacing(HostTheme.dp(activity, 14));
        grid.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 8),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 8));
        grid.setClipToPadding(false);
        grid.setSelector(new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
        grid.setAdapter(new ApkGridAdapter(activity, apps));
        grid.setOnItemClickListener((parent, view, position, id) -> {
            if (position < apps.size()) {
                delegate.openApp(apps.get(position));
            } else {
                delegate.importApk();
            }
        });
        grid.setOnItemLongClickListener((parent, view, position, id) -> {
            if (position < apps.size()) {
                delegate.removeApp(apps.get(position));
                return true;
            }
            return false;
        });
        column.addView(grid, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        return new Desktop(column, count, grid);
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
        TextView logToggle = text("画面", 11, HostTheme.ACCENT);
        logToggle.setPadding(HostTheme.dp(activity, 10), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 4), HostTheme.dp(activity, 6));
        logToggle.setVisibility(View.GONE);
        logToggle.setOnClickListener(view -> delegate.toggleLog());
        header.addView(logToggle);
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
        GuestSurfaceHost surface = new GuestSurfaceHost(
                activity, guestSlot, activeApkPath, landscape,
                new GuestSurfaceHost.Listener() {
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

        FrameLayout logCard = new FrameLayout(activity);
        logCard.setBackground(HostTheme.card(activity, HostTheme.DIAG_BG, 18));
        FrameLayout.LayoutParams logParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT);
        logParams.setMargins(HostTheme.dp(activity, 12), 0,
                HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
        content.addView(logCard, logParams);
        ScrollView logScroll = new ScrollView(activity);
        logCard.addView(logScroll);
        TextView log = text("", 10, HostTheme.DIAG_TEXT);
        log.setTypeface(Typeface.MONOSPACE);
        log.setLineSpacing(0f, 1.3f);
        log.setPadding(HostTheme.dp(activity, 14), HostTheme.dp(activity, 12),
                HostTheme.dp(activity, 14), HostTheme.dp(activity, 12));
        log.setTextIsSelectable(true);
        logScroll.addView(log);

        FrameLayout.LayoutParams actionParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, HostTheme.dp(activity, 75));
        actionParams.gravity = Gravity.TOP;
        content.addView(actionBar, actionParams);
        TextView loading = text("正在启动 Activity…\n浮窗显示实时运行阶段", 18, HostTheme.TEXT);
        loading.setGravity(Gravity.CENTER);
        loading.setTypeface(Typeface.DEFAULT_BOLD);
        loading.setBackgroundColor(0xFFF8FAFD);
        loading.setVisibility(View.GONE);
        FrameLayout.LayoutParams loadingParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT);
        loadingParams.topMargin = HostTheme.dp(activity, 75);
        content.addView(loading, loadingParams);

        LinearLayout floating = new LinearLayout(activity);
        floating.setOrientation(LinearLayout.VERTICAL);
        floating.setBackground(HostTheme.card(activity, 0xF2071C24, 24));
        floating.setGravity(Gravity.CENTER);
        floating.setPadding(HostTheme.dp(activity, 4), 0, HostTheme.dp(activity, 4), 0);
        floating.setVisibility(View.GONE);
        LinearLayout floatingHeader = new LinearLayout(activity);
        floatingHeader.setOrientation(LinearLayout.HORIZONTAL);
        floatingHeader.setGravity(Gravity.CENTER_VERTICAL);
        floatingHeader.setPadding(0, HostTheme.dp(activity, 6), 0, HostTheme.dp(activity, 6));
        TextView floatingTitle = text("VM 运行日志", 12, 0xFFB7D8D0);
        floatingTitle.setTypeface(Typeface.DEFAULT_BOLD);
        floatingTitle.setGravity(Gravity.CENTER);
        floatingHeader.addView(floatingTitle, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView floatingToggle = text("收起", 12, 0xFFB7D8D0);
        floatingToggle.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 4),
                HostTheme.dp(activity, 4), HostTheme.dp(activity, 4));
        floatingToggle.setVisibility(View.GONE);
        floatingHeader.addView(floatingToggle);
        floatingHeader.setOnClickListener(view -> setFloatingLogExpanded(!guestFloatingLogExpanded));
        floating.addView(floatingHeader, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        ScrollView floatingScroll = new ScrollView(activity);
        floatingScroll.setFillViewport(true);
        floatingScroll.setVisibility(View.GONE);
        TextView floatingText = text("", 10, HostTheme.DIAG_TEXT);
        floatingText.setTypeface(Typeface.MONOSPACE);
        floatingText.setTextIsSelectable(true);
        floatingText.setLineSpacing(0f, 1.2f);
        floatingScroll.addView(floatingText);
        floating.addView(floatingScroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        FrameLayout.LayoutParams floatingParams = new FrameLayout.LayoutParams(
                HostTheme.dp(activity, 48), HostTheme.dp(activity, 48));
        floatingParams.setMargins(0, 0, HostTheme.dp(activity, 16),
                HostTheme.dp(activity, 16));
        floatingParams.gravity = Gravity.BOTTOM | Gravity.END;
        floating.setLayoutParams(floatingParams);
        content.addView(floating);

        return new Running(column, title, status, log, logScroll, guestSlot, header,
                actionBar, actionTitle, guestCard, guestCardParams, logCard, logToggle,
                floating, floatingTitle, floatingToggle, floatingText, floatingScroll,
                loading, surface);
    }

    private TextView text(String value, float sizeSp, int color) {
        TextView view = new TextView(activity);
        view.setText(value);
        view.setTextColor(color);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        return view;
    }

    private record Desktop(View view, TextView appCount, GridView grid) {}

    private record Running(View view, TextView title, TextView status, TextView log,
                           ScrollView logScroll, FrameLayout guestSlot, View header,
                           LinearLayout actionBar, TextView actionTitle, FrameLayout guestCard,
                           FrameLayout.LayoutParams guestCardParams, FrameLayout logCard,
                           TextView logToggle, LinearLayout floatingLog,
                           TextView floatingTitle, TextView floatingToggle,
                           TextView floatingText, ScrollView floatingScroll,
                           TextView loading, GuestSurfaceHost surfaceHost) {}
}
