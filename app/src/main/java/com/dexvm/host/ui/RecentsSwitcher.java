package com.dexvm.host.ui;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import com.dexvm.host.NativeBridge;
import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.runtime.GuestAppTask;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** 最近任务切换面板：应用图标 + 名称 + VM 堆内存 / CPU 占用（每秒刷新）。 */
final class RecentsSwitcher {
    interface Listener {
        void onTaskChosen(GuestAppTask task);
    }

    private RecentsSwitcher() {}

    static AlertDialog show(Activity activity, List<GuestAppTask> tasks,
                            GuestAppTask activeTask, boolean running,
                            Listener listener) {
        final Activity ui = activity;
        final List<RowHolder> rows = new ArrayList<>();

        LinearLayout list = new LinearLayout(ui);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(0, HostTheme.dp(ui, 4), 0, HostTheme.dp(ui, 4));

        final AlertDialog[] dialogHolder = new AlertDialog[1];

        if (tasks.isEmpty()) {
            LinearLayout empty = new LinearLayout(ui);
            empty.setOrientation(LinearLayout.VERTICAL);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(HostTheme.dp(ui, 24), HostTheme.dp(ui, 40),
                    HostTheme.dp(ui, 24), HostTheme.dp(ui, 40));
            TextView emptyTitle = new TextView(ui);
            emptyTitle.setText("没有应用在运行");
            emptyTitle.setTextColor(HostTheme.TEXT);
            emptyTitle.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 16);
            emptyTitle.setGravity(Gravity.CENTER);
            empty.addView(emptyTitle);
            TextView emptyHint = new TextView(ui);
            emptyHint.setText("从桌面打开应用后会显示在这里");
            emptyHint.setTextColor(HostTheme.TEXT_SECONDARY);
            emptyHint.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 12);
            emptyHint.setGravity(Gravity.CENTER);
            emptyHint.setPadding(0, HostTheme.dp(ui, 8), 0, 0);
            empty.addView(emptyHint);
            list.addView(empty, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
        }

        for (int i = 0; i < tasks.size(); i++) {
            final GuestAppTask task = tasks.get(i);
            boolean isCurrent = task == activeTask && running;
            LinearLayout row = new LinearLayout(ui);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(HostTheme.dp(ui, 16), HostTheme.dp(ui, 10),
                    HostTheme.dp(ui, 16), HostTheme.dp(ui, 10));
            row.setBackgroundColor(isCurrent ? 0x14315CAB : 0x00000000);

            FrameLayout iconBox = buildIcon(ui, task.entry, 44);
            row.addView(iconBox, new LinearLayout.LayoutParams(
                    HostTheme.dp(ui, 44), HostTheme.dp(ui, 44)));

            LinearLayout texts = new LinearLayout(ui);
            texts.setOrientation(LinearLayout.VERTICAL);
            texts.setPadding(HostTheme.dp(ui, 12), 0, HostTheme.dp(ui, 8), 0);

            TextView nameView = new TextView(ui);
            String label = task.entry.label;
            if (label == null || label.isEmpty()) label = task.entry.apk.getName();
            nameView.setText(label);
            nameView.setTextColor(HostTheme.TEXT);
            nameView.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 15);
            if (isCurrent) nameView.setTypeface(Typeface.DEFAULT_BOLD);
            nameView.setMaxLines(1);
            nameView.setEllipsize(TextUtils.TruncateAt.END);
            texts.addView(nameView);

            TextView statsView = new TextView(ui);
            statsView.setText("内存 — · CPU —");
            statsView.setTextColor(HostTheme.TEXT_SECONDARY);
            statsView.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 12);
            statsView.setSingleLine(true);
            statsView.setEllipsize(TextUtils.TruncateAt.END);
            statsView.setPadding(0, HostTheme.dp(ui, 3), 0, 0);
            texts.addView(statsView);

            row.addView(texts, new LinearLayout.LayoutParams(
                    0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

            TextView statusView = new TextView(ui);
            statusView.setText(isCurrent ? "当前"
                    : ("starting".equals(task.state) ? "启动中" : "后台"));
            statusView.setTextColor(isCurrent ? HostTheme.ACCENT : HostTheme.TEXT_SECONDARY);
            statusView.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 11);
            if (isCurrent) statusView.setTypeface(Typeface.DEFAULT_BOLD);
            row.addView(statusView);

            row.setOnClickListener(v -> {
                if (dialogHolder[0] != null) dialogHolder[0].dismiss();
                listener.onTaskChosen(task);
            });
            list.addView(row, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            if (i < tasks.size() - 1) {
                View divider = new View(ui);
                divider.setBackgroundColor(0x1A000000);
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, HostTheme.dp(ui, 0.5f)));
                lp.setMargins(HostTheme.dp(ui, 72), 0, 0, 0);
                list.addView(divider, lp);
            }
            rows.add(new RowHolder(task, statsView));
        }

        ScrollView scroll = new ScrollView(ui);
        scroll.addView(list, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT));
        final AlertDialog dialog = new AlertDialog.Builder(ui)
                .setTitle("最近任务")
                .setView(scroll)
                .setNegativeButton("关闭", null)
                .create();
        dialogHolder[0] = dialog;

        final Handler handler = new Handler(Looper.getMainLooper());
        final Runnable refresher = new Runnable() {
            @Override
            public void run() {
                if (!dialog.isShowing()) return;
                refreshRows(rows);
                handler.postDelayed(this, 1000);
            }
        };
        dialog.setOnShowListener(d -> {
            refreshRows(rows);
            handler.postDelayed(refresher, 1000);
        });
        dialog.setOnDismissListener(d -> handler.removeCallbacks(refresher));
        dialog.show();
        return dialog;
    }

    private static void refreshRows(List<RowHolder> rows) {
        for (RowHolder row : rows) {
            row.stats.setText(describeStats(row.task));
        }
    }

    private static String describeStats(GuestAppTask task) {
        int processId = task.processId;
        if (processId <= 0) return "内存 — · CPU —";
        long[] stats = null;
        try {
            stats = NativeBridge.nativeGetAppProcessStats(processId);
        } catch (Throwable ignored) {
        }
        if (stats == null || stats.length < 4 || stats[0] != 1) {
            return "内存 — · CPU —";
        }
        long used = stats[1];
        long capacity = stats[2];
        long deciPercent = stats[3];
        StringBuilder out = new StringBuilder("内存 ");
        out.append(formatBytes(used));
        if (capacity > 0) {
            out.append(" / ").append(formatBytes(capacity));
        }
        out.append(" · CPU ");
        double percent = deciPercent / 10.0;
        if (percent >= 100.0) {
            out.append(String.format(Locale.US, "%.0f%%", percent));
        } else {
            out.append(String.format(Locale.US, "%.1f%%", percent));
        }
        return out.toString();
    }

    private static String formatBytes(long bytes) {
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1024L * 1024L) {
            return String.format(Locale.US, "%.0f KB", bytes / 1024.0);
        }
        double mb = bytes / (1024.0 * 1024.0);
        if (mb >= 100.0) return String.format(Locale.US, "%.0f MB", mb);
        return String.format(Locale.US, "%.1f MB", mb);
    }

    private static FrameLayout buildIcon(Activity activity, ApkEntry app, int sizeDp) {
        FrameLayout box = new FrameLayout(activity);
        box.setBackground(HostTheme.card(activity, 0xFFF1F4F9, 14));
        Drawable icon = app.icon;
        if (icon != null) {
            ImageView image = new ImageView(activity);
            image.setImageDrawable(icon);
            int padding = HostTheme.dp(activity, sizeDp / 6);
            image.setPadding(padding, padding, padding, padding);
            box.addView(image, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        } else {
            String label = app.label == null || app.label.isEmpty()
                    ? app.apk.getName() : app.label;
            TextView glyph = new TextView(activity);
            glyph.setText(label.substring(0, 1).toUpperCase(Locale.getDefault()));
            glyph.setTextColor(HostTheme.ACCENT);
            glyph.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, sizeDp * 0.42f);
            glyph.setTypeface(Typeface.DEFAULT_BOLD);
            glyph.setGravity(Gravity.CENTER);
            box.addView(glyph, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }
        return box;
    }

    private static final class RowHolder {
        final GuestAppTask task;
        final TextView stats;

        RowHolder(GuestAppTask task, TextView stats) {
            this.task = task;
            this.stats = stats;
        }
    }
}