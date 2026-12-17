package com.dexvm.host.ui;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.runtime.GuestSurfaceHost;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Locale;
import java.util.function.BooleanSupplier;

/** Owns host presentation state: splash, log/guest switching, fullscreen and polling text. */
final class GuestPresentationController {
    private final Activity activity;
    private final HostShell shell;
    private final GuestSurfaceHost surfaceHost;
    private final BooleanSupplier running;
    private final BooleanSupplier sessionMode;
    private boolean startingWindowApplied;
    private String progressText = "";
    private String errorText = "";
    private String resultText = "";
    private String lastFloatingLog = null;
    private int lastFloatingLogState = -1;

    GuestPresentationController(Activity activity, HostShell shell, GuestSurfaceHost surfaceHost,
                                BooleanSupplier running, BooleanSupplier sessionMode) {
        this.activity = activity;
        this.shell = shell;
        this.surfaceHost = surfaceHost;
        this.running = running;
        this.sessionMode = sessionMode;
    }

    void resetSession() {
        startingWindowApplied = false;
    }

    void clearRunText() {
        progressText = "";
        errorText = "";
        resultText = "";
        lastFloatingLog = null;
        lastFloatingLogState = -1;
        shell.resetFloatingLog();
    }

    void showRunning(String title, String status) {
        shell.desktopView.setVisibility(View.GONE);
        shell.runningView.setVisibility(View.VISIBLE);
        shell.runTitleView.setText(title);
        shell.runStatusView.setText(status);
        shell.guestCardView.setVisibility(View.GONE);
        shell.guestFloatingLog.setVisibility(View.VISIBLE);
        shell.activityLoadingView.setVisibility(View.GONE);
    }

    void showDesktop() {
        shell.guestFloatingLog.setVisibility(View.VISIBLE);
    }

    void showSplash(ApkEntry entry) {
        surfaceHost.clear();
        FrameLayout splash = new FrameLayout(activity);
        splash.setBackgroundColor(0xFFFFFFFF);
        surfaceHost.showSurface(splash);
        startingWindowApplied = false;
        shell.guestCardView.setVisibility(View.VISIBLE);
        shell.guestFloatingLog.setVisibility(View.VISIBLE);
    }

    void onProgressTick() {
        if (sessionMode.getAsBoolean() && !surfaceHost.isAvailable() && !startingWindowApplied) {
            applyStartingWindowIfAvailable();
        }
        updateProgressLog();
    }

    void enterFullscreen() {
        shell.runningHeaderView.setVisibility(View.GONE);
        shell.guestActionBar.setVisibility(View.GONE);
        shell.guestCardView.setBackground(null);
        shell.guestCardView.setPadding(0, 0, 0, 0);
        shell.guestCardLayoutParams.setMargins(0, 0, 0, 0);
        shell.guestCardView.setLayoutParams(shell.guestCardLayoutParams);
        activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        activity.getWindow().setDecorFitsSystemWindows(false);
        hideSystemBars();
    }

    void exitFullscreen() {
        shell.runningHeaderView.setVisibility(View.VISIBLE);
        shell.guestActionBar.setVisibility(View.GONE);
        shell.guestCardView.setBackground(HostTheme.card(activity, HostTheme.CARD_SOFT, 20));
        shell.guestCardView.setPadding(HostTheme.dp(activity, 6), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 6), HostTheme.dp(activity, 6));
        shell.guestCardLayoutParams.setMargins(HostTheme.dp(activity, 12), 0,
                HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
        shell.guestCardView.setLayoutParams(shell.guestCardLayoutParams);
        activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        activity.getWindow().setDecorFitsSystemWindows(true);
        WindowInsetsController controller = activity.getWindow().getInsetsController();
        if (controller != null) controller.show(WindowInsets.Type.systemBars());
    }

    void hideSystemBarsIfRunning() {
        if (running.getAsBoolean() && sessionMode.getAsBoolean()) hideSystemBars();
    }

    void showStandaloneLog() {
        shell.guestCardView.setVisibility(View.GONE);
        shell.guestFloatingLog.setVisibility(View.VISIBLE);
        shell.activityLoadingView.setVisibility(View.GONE);
        shell.setFloatingLogExpanded(true);
    }

    void showGuestContent() {
        if (!surfaceHost.isAvailable()) {
            showStandaloneLog();
            return;
        }
        shell.guestCardView.setVisibility(View.VISIBLE);
        shell.guestFloatingLog.setVisibility(View.VISIBLE);
        shell.activityLoadingView.setVisibility(View.GONE);
    }

    void appendError(String message) {
        if (message == null || message.isEmpty()) return;
        String line = "[Host] " + message.trim();
        if (!errorText.contains(line)) {
            errorText = errorText.isEmpty() ? line : errorText + "\n" + line;
        }
        updateFloatingLog();
    }

    void appendResult(String result) {
        resultText = result == null ? "" : result.trim();
        updateFloatingLog();
    }

    private void applyStartingWindowIfAvailable() {
        byte[] bytes;
        try {
            bytes = NativeBridge.nativeGetStartingWindow();
        } catch (Throwable ignored) {
            return;
        }
        if (bytes == null || bytes.length < 12) return;
        ByteBuffer buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        int color = buffer.getInt();
        int gravity = buffer.getInt();
        int bitmapLength = buffer.getInt();
        if (bitmapLength < 0 || bitmapLength > buffer.remaining()) return;
        byte[] bitmapBytes = new byte[bitmapLength];
        buffer.get(bitmapBytes);
        FrameLayout splash = new FrameLayout(activity);
        splash.setBackgroundColor(color);
        if (bitmapLength > 0) {
            Bitmap bitmap = BitmapFactory.decodeByteArray(bitmapBytes, 0, bitmapLength);
            if (bitmap != null) {
                ImageView image = new ImageView(activity);
                image.setImageBitmap(bitmap);
                image.setScaleType(ImageView.ScaleType.FIT_CENTER);
                int resolvedGravity = gravity == 0 ? Gravity.CENTER : gravity;
                splash.addView(image, new FrameLayout.LayoutParams(
                        FrameLayout.LayoutParams.MATCH_PARENT,
                        FrameLayout.LayoutParams.MATCH_PARENT, resolvedGravity));
            }
        }
        surfaceHost.showSurface(splash);
        startingWindowApplied = true;
    }

    private void hideSystemBars() {
        WindowInsetsController controller = activity.getWindow().getInsetsController();
        if (controller == null) return;
        controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
        controller.setSystemBarsBehavior(
                WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    private void updateProgressLog() {
        try {
            String progress = NativeBridge.nativeGetRunProgress();
            progressText = progress == null ? "" : progress;
            updateFloatingLog();
            updateActivityLoadingState(progressText);
        } catch (Throwable error) {
            appendError("进度读取失败: " + error);
        }
    }

    private void updateActivityLoadingState(String progress) {
        int started = progress.lastIndexOf("session activity resume: starting");
        int finished = progress.lastIndexOf("phase activity.resume[");
        int failed = progress.lastIndexOf("session activity resume failed");
        boolean loading = started >= 0 && started > finished && started > failed;
        shell.activityLoadingView.setVisibility(loading ? View.VISIBLE : View.GONE);
    }

    private static String tailForDisplay(String text) {
        if (text == null || text.isEmpty()) return "";
        final int maxLines = 80;
        final int maxChars = 8192;
        int start = text.length();
        int lines = 0;
        while (start > 0 && lines < maxLines && text.length() - start < maxChars) {
            int prev = text.lastIndexOf('\n', start - 1);
            if (prev < 0) {
                start = 0;
                break;
            }
            start = prev;
            lines++;
            if (start == 0) break;
            start--;
        }
        if (start < 0) start = 0;
        String tail = text.substring(start);
        if (tail.length() > maxChars) {
            tail = tail.substring(tail.length() - maxChars);
        }
        return tail;
    }

    private void updateFloatingLog() {
        String progressDisplay = tailForDisplay(progressText);
        String combined = errorText.isEmpty()
                ? progressDisplay
                : errorText + (progressDisplay.isEmpty() ? "" : "\n\n" + progressDisplay);
        if (!resultText.isEmpty()) {
            combined += (combined.isEmpty() ? "" : "\n\n") + "== 结果 ==\n" + resultText;
        }
        boolean expanded = shell.isFloatingLogExpanded();
        if (!expanded) {
            // 折叠态只保留折叠按钮，不把整段日志塞给 TextView 触发布局。
            lastFloatingLog = null;
            int expectedState = 0;
            if (lastFloatingLogState != expectedState) {
                lastFloatingLogState = expectedState;
                shell.guestFloatingLogTitle.setText("日志");
                shell.guestFloatingLogTitle.setTextColor(0xFFB7D8D0);
                shell.guestFloatingLog.setBackground(HostTheme.card(activity, 0xF2071C24, 24));
            }
            return;
        }
        if (combined.equals(lastFloatingLog)) return;
        lastFloatingLog = combined;
        shell.guestFloatingLogText.setText(combined);
        String lower = combined.toLowerCase(Locale.ROOT);
        boolean error = lower.contains("fail") || lower.contains("error")
                || lower.contains("exception") || lower.contains("nosuch")
                || lower.contains("错误");
        int state = error ? 2 : 1;
        if (lastFloatingLogState != state) {
            lastFloatingLogState = state;
            shell.guestFloatingLogTitle.setText(error ? "VM 运行日志 · 错误" : "VM 运行日志");
            shell.guestFloatingLogTitle.setTextColor(error ? 0xFFFFB4A9 : 0xFFB7D8D0);
            shell.guestFloatingLog.setBackground(HostTheme.card(activity,
                    error ? 0xF23A1114 : 0xF2071C24, 14));
        }
        shell.guestFloatingLogScroll.postDelayed(() ->
                shell.guestFloatingLogScroll.scrollTo(
                        0, shell.guestFloatingLogText.getBottom()), 50);
    }
}
