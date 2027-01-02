package com.nestvm.host.ui;

import android.app.Activity;
import com.nestvm.host.runtime.HostServiceSnapshot;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.drawable.AdaptiveIconDrawable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.Outline;
import android.graphics.drawable.GradientDrawable;
import android.view.ViewOutlineProvider;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.runtime.SurfaceHost;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Locale;
import java.util.function.BooleanSupplier;

/** Owns host presentation state: splash, log/guest switching, fullscreen and polling text. */
final class PresentationController {
    private final Activity activity;
    private final HostShell shell;
    private final SurfaceHost surfaceHost;
    private final BooleanSupplier running;
    private final BooleanSupplier sessionMode;
    private boolean startingWindowApplied;
    private String progressText = "";
    private String errorText = "";
    private String resultText = "";
    private String lastFloatingLog = null;
    private int lastFloatingLogState = -1;
    // 运行期系统状态栏状态：默认显示、深色图标、白底；随 guest 设置更新。
    private boolean guestStatusBarVisible = true;
    private boolean guestNavigationBarVisible = true;
    private boolean guestLightStatusBar = true;
    private int guestStatusBarColor = 0xFFFFFFFF;

    PresentationController(Activity activity, HostShell shell, SurfaceHost surfaceHost,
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

    /** 新会话冷启动时恢复默认状态栏样式，等待 guest 主题/代码覆盖。 */
    void resetGuestSystemBars() {
        guestStatusBarVisible = true;
        guestNavigationBarVisible = true;
        guestLightStatusBar = true;
        guestStatusBarColor = 0xFFFFFFFF;
        HostServiceSnapshot.setGuestSystemBars(true, true);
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
        shell.setGuestVisible(true);
        shell.runTitleView.setText(title);
        shell.runStatusView.setText(status);
        shell.guestCardView.setVisibility(View.GONE);
        shell.setFloatingLogExpanded(false);
    }

    /** 从桌面恢复后台运行中的任务：不重建 Scene，直接切回已有 Guest 画面。 */
    void resumeBackgroundGuest(String title) {
        shell.desktopView.setVisibility(View.GONE);
        shell.runningView.setVisibility(View.VISIBLE);
        shell.setGuestVisible(true);
        shell.runTitleView.setText(title);
        shell.runStatusView.setText("运行中");
        enterFullscreen();
        showGuestContent();
    }

    void showSplash(ApkEntry entry) {
        surfaceHost.clear();
        FrameLayout splash = new FrameLayout(activity);
        splash.setBackgroundColor(0xFFFFFFFF);
        surfaceHost.showSurface(splash);
        startingWindowApplied = false;
        shell.guestCardView.setVisibility(View.VISIBLE);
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
        activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        activity.getWindow().setDecorFitsSystemWindows(false);
        applyRunningSystemBars();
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
        if (controller != null) {
            controller.show(WindowInsets.Type.systemBars());
            controller.setSystemBarsAppearance(
                    WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS,
                    WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
        }
        try {
            activity.getWindow().setStatusBarColor(android.graphics.Color.TRANSPARENT);
        } catch (Throwable ignored) {
        }
        shell.restoreDesktopBackdrop();
        shell.root.requestApplyInsets();
    }

    void reapplySystemBarsIfRunning() {
        // 回到桌面时后台任务仍处于 running/sessionMode（进程只是被挂起），但
        // runningView 已隐藏；此时焦点变化不能把 guest 的全屏状态栏底色重新
        // 应用到桌面，否则桌面渐变背景会被替换成 guest 的主题色（常见是黑色）。
        if (shell.runningView.getVisibility() != View.VISIBLE) return;
        if (running.getAsBoolean() && sessionMode.getAsBoolean()) applyRunningSystemBars();
    }

    /** 处理 guest 系统栏/状态栏请求（kind 与 HostUiRequestKind 对齐）。 */
    boolean applySystemUiRequest(int kind, int first, int second) {
        switch (kind) {
            case 1: // show(types)
                if ((first & WindowInsets.Type.statusBars()) != 0) {
                    guestStatusBarVisible = true;
                }
                if ((first & WindowInsets.Type.navigationBars()) != 0) {
                    guestNavigationBarVisible = true;
                }
                applyRunningSystemBars();
                return true;
            case 2: // hide(types)
                if ((first & WindowInsets.Type.statusBars()) != 0) {
                    guestStatusBarVisible = false;
                }
                if ((first & WindowInsets.Type.navigationBars()) != 0) {
                    guestNavigationBarVisible = false;
                }
                applyRunningSystemBars();
                return true;
            case 3: { // setSystemBarsAppearance(appearance, mask)
                int mask = second & WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS;
                if (mask != 0) {
                    guestLightStatusBar =
                            (first & WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS) != 0;
                    applyRunningSystemBars();
                }
                return true;
            }
            case 6: // setStatusBarColor(color)
                guestStatusBarColor = first;
                applyRunningSystemBars();
                return true;
            case 7: { // View.setSystemUiVisibility(flags)
                boolean fullscreen = (first & 0x00000004) != 0; // SYSTEM_UI_FLAG_FULLSCREEN
                boolean hideNav = (first & 0x00000002) != 0;    // SYSTEM_UI_FLAG_HIDE_NAVIGATION
                boolean light = (first & 0x00002000) != 0;      // SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
                guestStatusBarVisible = !fullscreen;
                guestNavigationBarVisible = !hideNav;
                guestLightStatusBar = light;
                applyRunningSystemBars();
                return true;
            }
            case 8: { // WindowManager.LayoutParams.flags
                boolean fullscreen = (first & 0x00000400) != 0;    // FLAG_FULLSCREEN
                boolean notFullscreen = (first & 0x00000800) != 0; // FLAG_FORCE_NOT_FULLSCREEN
                if (fullscreen) guestStatusBarVisible = false;
                if (notFullscreen) guestStatusBarVisible = true;
                applyRunningSystemBars();
                return true;
            }
            default:
                return false;
        }
    }

    void showStandaloneLog() {
        shell.guestCardView.setVisibility(View.GONE);
        shell.setFloatingLogExpanded(true);
    }

    void showGuestContent() {
        if (!surfaceHost.isAvailable()) {
            showStandaloneLog();
            return;
        }
        shell.guestCardView.setVisibility(View.VISIBLE);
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
        int iconKind = 0;
        int iconSizePx = 0;
        byte[] iconBitmap = null;
        byte[] iconBg = null;
        byte[] iconFg = null;
        if (buffer.remaining() >= 8) {
            iconKind = buffer.getInt();
            iconSizePx = buffer.getInt();
            iconBitmap = readSizedBytes(buffer);
            iconBg = readSizedBytes(buffer);
            iconFg = readSizedBytes(buffer);
        }
        FrameLayout splash = new FrameLayout(activity);
        // Android 12+ 启动窗底色可为 windowBackground drawable 提取的单一
        // 不透明色（VM 用 0 表示「需宿主从底图计算」）；解析不到底色时兜底白。
        int bgColor = color;
        if ((bgColor & 0xFF000000) == 0 && bitmapLength > 0) {
            bgColor = averageBitmapColor(bitmapBytes, 0xFFFFFFFF);
        }
        splash.setBackgroundColor(bgColor);
        boolean iconShown = false;
        if (iconKind != 0 && iconSizePx > 0) {
            Drawable iconDrawable = null;
            if (iconKind == 2) {
                Bitmap bgBmp = iconBg == null ? null
                        : BitmapFactory.decodeByteArray(iconBg, 0, iconBg.length);
                Bitmap fgBmp = iconFg == null ? null
                        : BitmapFactory.decodeByteArray(iconFg, 0, iconFg.length);
                if (fgBmp != null) {
                    Drawable bgDrawable = bgBmp != null
                            ? new BitmapDrawable(activity.getResources(), bgBmp)
                            : new ColorDrawable(Color.WHITE);
                    Drawable fgDrawable = new BitmapDrawable(activity.getResources(), fgBmp);
                    iconDrawable = new AdaptiveIconDrawable(bgDrawable, fgDrawable);
                }
            } else if (iconBitmap != null) {
                Bitmap bmp = BitmapFactory.decodeByteArray(iconBitmap, 0, iconBitmap.length);
                if (bmp != null) iconDrawable = new BitmapDrawable(activity.getResources(), bmp);
            }
            if (iconDrawable != null) {
                ImageView image = new ImageView(activity);
                image.setImageDrawable(iconDrawable);
                image.setScaleType(ImageView.ScaleType.FIT_CENTER);
                if (iconKind == 2) {
                    // Android 12+ SplashScreen 对 adaptive icon 应用系统圆形掩码。
                    image.setClipToOutline(true);
                    image.setOutlineProvider(new ViewOutlineProvider() {
                        @Override
                        public void getOutline(View view, Outline outline) {
                            outline.setOval(0, 0, view.getWidth(), view.getHeight());
                        }
                    });
                }
                splash.addView(image, new FrameLayout.LayoutParams(
                        iconSizePx, iconSizePx, Gravity.CENTER));
                iconShown = true;
            }
        }
        if (!iconShown && iconKind == 0 && bitmapLength > 0) {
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

    private static int averageBitmapColor(byte[] bytes, int fallback) {
        if (bytes == null || bytes.length == 0) return fallback;
        try {
            Bitmap bmp = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
            if (bmp == null) return fallback;
            int w = bmp.getWidth();
            int h = bmp.getHeight();
            if (w <= 0 || h <= 0) return fallback;
            int stepX = Math.max(1, w / 32);
            int stepY = Math.max(1, h / 32);
            long r = 0, g = 0, b = 0;
            int n = 0;
            for (int y = 0; y < h; y += stepY) {
                for (int x = 0; x < w; x += stepX) {
                    int px = bmp.getPixel(x, y);
                    if ((px >>> 24) < 128) continue;
                    r += (px >> 16) & 0xFF;
                    g += (px >> 8) & 0xFF;
                    b += px & 0xFF;
                    n++;
                }
            }
            bmp.recycle();
            if (n == 0) return fallback;
            return 0xFF000000 | ((int) (r / n) << 16) | ((int) (g / n) << 8) | (int) (b / n);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    private static byte[] readSizedBytes(ByteBuffer buffer) {
        if (buffer == null || buffer.remaining() < 4) return null;
        int len = buffer.getInt();
        if (len <= 0 || len > buffer.remaining()) return null;
        byte[] out = new byte[len];
        buffer.get(out);
        return out;
    }

    private void applyRunningSystemBars() {
        if (!sessionMode.getAsBoolean() && !running.getAsBoolean()) return;
        HostServiceSnapshot.setGuestSystemBars(
                guestStatusBarVisible, guestNavigationBarVisible);
        WindowInsetsController controller = activity.getWindow().getInsetsController();
        if (controller != null) {
            controller.hide(WindowInsets.Type.navigationBars());
            if (guestStatusBarVisible) {
                controller.show(WindowInsets.Type.statusBars());
            } else {
                controller.hide(WindowInsets.Type.statusBars());
            }
            controller.setSystemBarsAppearance(
                    guestLightStatusBar ? WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS : 0,
                    WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
            controller.setSystemBarsBehavior(
                    WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
        int backdrop = resolveBackdropColor();
        try {
            activity.getWindow().setStatusBarColor(backdrop);
        } catch (Throwable ignored) {
        }
        shell.setGuestStatusBackdrop(backdrop);
        shell.root.requestApplyInsets();
    }

    /** 透明/半透明状态栏颜色按图标明暗合成不透明底色（host 画面在状态栏下方）。 */
    private int resolveBackdropColor() {
        int alpha = (guestStatusBarColor >>> 24) & 0xFF;
        if (alpha == 255) return guestStatusBarColor;
        int base = guestLightStatusBar ? 0xFFFFFFFF : 0xFF000000;
        float a = alpha / 255f;
        int r = Math.round(((guestStatusBarColor >> 16) & 0xFF) * a
                + ((base >> 16) & 0xFF) * (1 - a));
        int g = Math.round(((guestStatusBarColor >> 8) & 0xFF) * a
                + ((base >> 8) & 0xFF) * (1 - a));
        int b = Math.round((guestStatusBarColor & 0xFF) * a
                + (base & 0xFF) * (1 - a));
        return 0xFF000000 | (r << 16) | (g << 8) | b;
    }

    private void updateProgressLog() {
        try {
            String progress = NativeBridge.nativeGetRunProgress();
            progressText = progress == null ? "" : progress;
            updateFloatingLog();
        } catch (Throwable error) {
            appendError("进度读取失败: " + error);
        }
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
