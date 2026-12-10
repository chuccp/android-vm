package com.dexvm.host.ui;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.GradientDrawable;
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
        shell.runLogView.setText("");
        shell.resetFloatingLog();
    }

    void showRunning(String title, String status) {
        shell.desktopView.setVisibility(View.GONE);
        shell.runningView.setVisibility(View.VISIBLE);
        shell.runTitleView.setText(title);
        shell.runStatusView.setText(status);
        shell.guestCardView.setVisibility(View.GONE);
        shell.logCardView.setVisibility(View.VISIBLE);
        shell.logToggleView.setVisibility(View.GONE);
        shell.guestFloatingLog.setVisibility(View.GONE);
        shell.activityLoadingView.setVisibility(View.GONE);
    }

    void showSplash(ApkEntry entry) {
        surfaceHost.clear();
        FrameLayout splash = new FrameLayout(activity);
        splash.setBackgroundColor(0xFFFFFFFF);
        surfaceHost.showSurface(splash);
        startingWindowApplied = false;
        shell.guestCardView.setVisibility(View.VISIBLE);
        shell.logCardView.setVisibility(View.GONE);
        shell.logToggleView.setVisibility(View.VISIBLE);
        shell.logToggleView.setText("日志");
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

    void showLogContent() {
        shell.logCardView.setVisibility(View.VISIBLE);
        shell.guestCardView.setVisibility(View.GONE);
        shell.guestFloatingLog.setVisibility(View.GONE);
        shell.activityLoadingView.setVisibility(View.GONE);
        shell.logToggleView.setVisibility(surfaceHost.isAvailable() ? View.VISIBLE : View.GONE);
        shell.logToggleView.setText("画面");
    }

    void showGuestContent() {
        if (!surfaceHost.isAvailable()) {
            showLogContent();
            return;
        }
        shell.logCardView.setVisibility(View.GONE);
        shell.guestCardView.setVisibility(View.VISIBLE);
        shell.guestFloatingLog.setVisibility(View.VISIBLE);
        shell.activityLoadingView.setVisibility(View.GONE);
        shell.logToggleView.setVisibility(View.VISIBLE);
        shell.logToggleView.setText("日志");
    }

    void toggleLog() {
        if (shell.logCardView.getVisibility() == View.VISIBLE) {
            showGuestContent();
        } else {
            showLogContent();
        }
    }

    void appendError(String message) {
        if (message == null || message.isEmpty()) return;
        String line = "[Host] " + message.trim();
        if (!errorText.contains(line)) {
            errorText = errorText.isEmpty() ? line : errorText + "\n" + line;
        }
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
            if (progressText.equals(shell.runLogView.getText().toString())) return;
            boolean atBottom = shell.runLogScroll.getChildCount() > 0
                    && shell.runLogScroll.getScrollY() + shell.runLogScroll.getHeight()
                    >= shell.runLogView.getHeight() - 24;
            shell.runLogView.setText(progressText);
            if (atBottom) {
                shell.runLogScroll.post(() ->
                        shell.runLogScroll.scrollTo(0, shell.runLogView.getBottom()));
            }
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

    private void updateFloatingLog() {
        String combined = errorText.isEmpty()
                ? progressText
                : errorText + (progressText.isEmpty() ? "" : "\n\n" + progressText);
        if (combined.equals(shell.guestFloatingLogText.getText().toString())) return;
        shell.guestFloatingLogText.setText(combined);
        String lower = combined.toLowerCase(Locale.ROOT);
        boolean error = lower.contains("fail") || lower.contains("error")
                || lower.contains("exception") || lower.contains("nosuch")
                || lower.contains("错误");
        shell.guestFloatingLogTitle.setText(shell.isFloatingLogExpanded()
                ? (error ? "VM 运行日志 · 错误" : "VM 运行日志")
                : "日志");
        shell.guestFloatingLogTitle.setTextColor(error ? 0xFFFFB4A9 : 0xFFB7D8D0);
        shell.guestFloatingLog.setBackground(HostTheme.card(activity,
                error ? 0xF23A1114 : 0xF2071C24,
                shell.isFloatingLogExpanded() ? 14 : 24));
        if (shell.isFloatingLogExpanded()) {
            shell.guestFloatingLogScroll.postDelayed(() ->
                    shell.guestFloatingLogScroll.scrollTo(
                            0, shell.guestFloatingLogText.getBottom()), 50);
        }
    }
}
