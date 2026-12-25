package com.nestvm.host.ui;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.FileReader;
import java.util.Locale;

/**
 * 调试模式透明浮窗：在 guest 应用打开期间显示宿主进程（含 VM guest）内存与 CPU 占用。
 * 支持按住拖动并限制在宿主界面范围内；隐藏时停止采样。
 */
final class DebugOverlayView extends LinearLayout {
    private static final long SAMPLE_INTERVAL_MS = 500L;
    private static final int COLOR_BG = 0x9E0B1220;
    private static final int COLOR_STROKE = 0x33FFFFFF;
    private static final int COLOR_TEXT = 0xFFEAF2FF;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ActivityManager activityManager;
    private final ActivityManager.MemoryInfo memoryInfo = new ActivityManager.MemoryInfo();
    private final TextView memoryLine;
    private final TextView cpuLine;
    private final long clockTicksPerSecond;
    private final int cpuCores;

    private boolean enabled;
    private boolean appVisible;
    private boolean sampling;
    private long lastCpuTicks = -1;
    private long lastSampleMs;
    private float lastCpuPercent;
    private String lastMemoryText = "";

    private final int touchSlop;
    private float downRawX;
    private float downRawY;
    private int startLeftMargin;
    private int startTopMargin;
    private boolean dragging;

    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            if (!sampling) return;
            sampleAndRender();
            handler.postDelayed(this, SAMPLE_INTERVAL_MS);
        }
    };

    DebugOverlayView(Activity activity) {
        super(activity);
        setOrientation(VERTICAL);
        setGravity(Gravity.START);
        setPadding(HostTheme.dp(activity, 9), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 9), HostTheme.dp(activity, 6));
        setBackground(buildBackground(activity));
        setElevation(HostTheme.dp(activity, 12));
        setClickable(true);
        setFocusable(false);
        setContentDescription("调试浮窗，可按住拖动");
        setVisibility(GONE);
        touchSlop = ViewConfiguration.get(activity).getScaledTouchSlop();

        activityManager =
                (ActivityManager) activity.getApplicationContext()
                        .getSystemService(Context.ACTIVITY_SERVICE);
        clockTicksPerSecond = readClockTicksPerSecond();
        cpuCores = Math.max(1, Runtime.getRuntime().availableProcessors());

        memoryLine = createLine(activity);
        cpuLine = createLine(activity);
        addView(memoryLine);
        addView(cpuLine);
    }

    private static GradientDrawable buildBackground(Context context) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(COLOR_BG);
        bg.setCornerRadius(HostTheme.dp(context, 12));
        bg.setStroke(Math.max(1, HostTheme.dp(context, 0.5f)), COLOR_STROKE);
        return bg;
    }

    private static TextView createLine(Context context) {
        TextView view = new TextView(context);
        view.setTextColor(COLOR_TEXT);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        view.setTypeface(Typeface.MONOSPACE);
        view.setIncludeFontPadding(false);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.END);
        return view;
    }

    void setDebugEnabled(boolean enabled) {
        this.enabled = enabled;
        updateVisibility();
    }

    void setAppVisible(boolean visible) {
        this.appVisible = visible;
        updateVisibility();
    }

    private void updateVisibility() {
        boolean shouldShow = enabled && appVisible;
        setVisibility(shouldShow ? VISIBLE : GONE);
        if (shouldShow && !sampling) {
            sampling = true;
            lastCpuTicks = -1;
            lastSampleMs = 0L;
            lastMemoryText = "";
            handler.removeCallbacks(tick);
            tick.run();
        } else if (!shouldShow) {
            dragging = false;
            setAlpha(1f);
            if (sampling) {
                sampling = false;
                handler.removeCallbacks(tick);
            }
        }
    }

    void release() {
        sampling = false;
        handler.removeCallbacks(tick);
    }

    /** 按住浮窗可拖动，位置限制在父容器可见范围内。 */
    @Override
    public boolean onTouchEvent(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                ViewParent parent = getParent();
                if (!(parent instanceof ViewGroup)) return false;
                ViewGroup group = (ViewGroup) parent;
                downRawX = event.getRawX();
                downRawY = event.getRawY();
                startLeftMargin = getLeft() - group.getPaddingLeft();
                startTopMargin = getTop() - group.getPaddingTop();
                dragging = false;
                setAlpha(0.92f);
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                float dx = event.getRawX() - downRawX;
                float dy = event.getRawY() - downRawY;
                if (!dragging && Math.hypot(dx, dy) > touchSlop) {
                    dragging = true;
                    setAlpha(0.78f);
                }
                if (dragging) updateDragPosition(dx, dy);
                return true;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                dragging = false;
                setAlpha(1f);
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void updateDragPosition(float dx, float dy) {
        ViewParent parent = getParent();
        if (!(parent instanceof ViewGroup)) return;
        ViewGroup group = (ViewGroup) parent;
        if (!(getLayoutParams() instanceof FrameLayout.LayoutParams)) return;
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) getLayoutParams();
        int availW = group.getWidth() - group.getPaddingLeft() - group.getPaddingRight();
        int availH = group.getHeight() - group.getPaddingTop() - group.getPaddingBottom();
        int maxLeft = Math.max(0, availW - getWidth());
        int maxTop = Math.max(0, availH - getHeight());
        int left = Math.max(0, Math.min(Math.round(startLeftMargin + dx), maxLeft));
        int top = Math.max(0, Math.min(Math.round(startTopMargin + dy), maxTop));
        lp.gravity = Gravity.TOP | Gravity.START;
        lp.leftMargin = left;
        lp.topMargin = top;
        lp.rightMargin = 0;
        setLayoutParams(lp);
    }

    private void sampleAndRender() {
        long now = SystemClock.elapsedRealtime();
        long cpuTicks = readProcessCpuTicks();
        if (lastCpuTicks >= 0 && lastSampleMs > 0 && cpuTicks >= lastCpuTicks) {
            long wallMs = now - lastSampleMs;
            if (wallMs > 0) {
                double cpuSeconds =
                        (cpuTicks - lastCpuTicks) / (double) clockTicksPerSecond;
                lastCpuPercent =
                        (float) Math.max(0.0, cpuSeconds * 1000.0 / wallMs * 100.0);
            }
        }
        lastCpuTicks = cpuTicks;
        lastSampleMs = now;

        String memoryText = buildMemoryText();
        if (!memoryText.equals(lastMemoryText)) {
            lastMemoryText = memoryText;
            memoryLine.setText(memoryText);
        }
        cpuLine.setText(String.format(Locale.US, "CPU %.1f%%  ·  %d 核",
                lastCpuPercent, cpuCores));
    }

    private String buildMemoryText() {
        long rssBytes = readProcessRssBytes();
        long availBytes = 0L;
        if (activityManager != null) {
            try {
                activityManager.getMemoryInfo(memoryInfo);
                availBytes = memoryInfo.availMem;
            } catch (Throwable ignored) {
            }
        }
        String rss = rssBytes > 0 ? formatBytes(rssBytes) : "--";
        String avail = availBytes > 0 ? formatBytes(availBytes) : "--";
        return "内存 " + rss + "  ·  可用 " + avail;
    }

    private static long readClockTicksPerSecond() {
        try {
            return android.system.Os.sysconf(android.system.OsConstants._SC_CLK_TCK);
        } catch (Throwable ignored) {
            return 100L;
        }
    }

    private static long readProcessCpuTicks() {
        String stat = readTextFile("/proc/self/stat");
        if (stat.isEmpty()) return 0L;
        try {
            int endComm = stat.lastIndexOf(')');
            if (endComm < 0 || endComm + 2 >= stat.length()) return 0L;
            String[] fields = stat.substring(endComm + 2).trim().split("\\s+");
            // /proc/<pid>/stat 字段 14=utime、15=stime；comm 之后第 1 项是字段 3(state)。
            if (fields.length < 13) return 0L;
            return Long.parseLong(fields[11]) + Long.parseLong(fields[12]);
        } catch (Throwable ignored) {
            return 0L;
        }
    }

    private static long readProcessRssBytes() {
        String status = readTextFile("/proc/self/status");
        if (status.isEmpty()) return 0L;
        for (String line : status.split("\n")) {
            if (!line.startsWith("VmRSS:")) continue;
            String digits = line.substring(6).trim();
            int space = digits.indexOf(' ');
            if (space > 0) digits = digits.substring(0, space);
            try {
                return Long.parseLong(digits) * 1024L;
            } catch (NumberFormatException ignored) {
                return 0L;
            }
        }
        return 0L;
    }

    private static String readTextFile(String path) {
        StringBuilder out = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(new FileReader(path))) {
            String line;
            while ((line = reader.readLine()) != null) {
                out.append(line).append('\n');
            }
        } catch (Throwable ignored) {
            return "";
        }
        return out.toString();
    }

    private static String formatBytes(long bytes) {
        if (bytes <= 0) return "--";
        double mb = bytes / (1024.0 * 1024.0);
        if (mb < 1024.0) return String.format(Locale.US, "%.0f MB", mb);
        return String.format(Locale.US, "%.2f GB", mb / 1024.0);
    }
}
