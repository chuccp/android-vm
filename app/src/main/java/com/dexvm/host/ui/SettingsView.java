package com.dexvm.host.ui;

import android.app.Activity;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import com.dexvm.host.catalog.ApkEntry;
import com.dexvm.host.settings.VmSettings;

import java.io.File;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/** 桌面“设置”页：虚拟环境语言、应用列表与应用详情。 */
final class SettingsView {
    interface Listener {
        void onLocaleChanged();

        void onClosed();
    }

    final FrameLayout root;
    private final Activity activity;
    private final List<ApkEntry> apps;
    private final Listener listener;
    private final FrameLayout page;
    private boolean showingDetail;

    SettingsView(Activity activity, List<ApkEntry> apps, Listener listener) {
        this.activity = activity;
        this.apps = apps;
        this.listener = listener;
        root = new FrameLayout(activity);
        root.setBackground(new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0xFFFBFCFE, 0xFFEDF2FA, HostTheme.BG_BOTTOM}));
        root.setClickable(true);
        root.setVisibility(View.GONE);
        page = new FrameLayout(activity);
        root.addView(page, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
    }

    boolean isOpen() {
        return root.getVisibility() == View.VISIBLE;
    }

    void open() {
        showingDetail = false;
        showMain();
        root.setVisibility(View.VISIBLE);
    }

    void close() {
        if (root.getVisibility() != View.VISIBLE) return;
        root.setVisibility(View.GONE);
        showingDetail = false;
        listener.onClosed();
    }

    /** 返回键：详情页回设置主页，设置主页回桌面。 */
    boolean handleBack() {
        if (!isOpen()) return false;
        if (showingDetail) {
            showingDetail = false;
            showMain();
        } else {
            close();
        }
        return true;
    }

    private void showMain() {
        showingDetail = false;
        page.removeAllViews();
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        column.addView(buildTopBar("设置", "‹ 返回", this::close),
                new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT,
                        LinearLayout.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        scroll.setFillViewport(true);
        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 28));
        scroll.addView(content, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT));

        content.addView(sectionTitle("虚拟环境语言"));
        content.addView(buildLanguageCard());
        content.addView(hintText("设置虚拟环境使用的语言，新启动的应用生效"));
        content.addView(sectionTitle("应用列表（" + apps.size() + "）"));
        content.addView(buildAppListCard());

        column.addView(scroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        page.addView(column, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
    }

    private void showDetail(ApkEntry app) {
        showingDetail = true;
        page.removeAllViews();
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        column.addView(buildTopBar("应用详情", "‹ 设置", () -> {
            showingDetail = false;
            showMain();
        }), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        scroll.setFillViewport(true);
        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 8),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 28));

        LinearLayout heading = new LinearLayout(activity);
        heading.setOrientation(LinearLayout.HORIZONTAL);
        heading.setGravity(Gravity.CENTER_VERTICAL);
        heading.setPadding(0, HostTheme.dp(activity, 4), 0, HostTheme.dp(activity, 16));
        heading.addView(buildIcon(app, 60), new LinearLayout.LayoutParams(
                HostTheme.dp(activity, 60), HostTheme.dp(activity, 60)));
        LinearLayout headingText = new LinearLayout(activity);
        headingText.setOrientation(LinearLayout.VERTICAL);
        headingText.setPadding(HostTheme.dp(activity, 14), 0, 0, 0);
        TextView name = text(app.label == null || app.label.isEmpty() ? app.apk.getName() : app.label,
                20, HostTheme.TEXT);
        name.setTypeface(Typeface.DEFAULT_BOLD);
        headingText.addView(name);
        TextView sub = text(app.packageName == null || app.packageName.isEmpty()
                ? app.apk.getName() : app.packageName, 12, HostTheme.TEXT_SECONDARY);
        sub.setPadding(0, HostTheme.dp(activity, 4), 0, 0);
        headingText.addView(sub);
        heading.addView(headingText, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        content.addView(heading);

        LinearLayout detailCard = card();
        addDetailRow(detailCard, "应用名称",
                app.label == null || app.label.isEmpty() ? "未知" : app.label, true);
        addDetailRow(detailCard, "包名",
                emptyTo(app.packageName, "未知"), true);
        String versionName = emptyTo(app.versionName, "未知");
        if (app.versionCode > 0) versionName += "（" + app.versionCode + "）";
        addDetailRow(detailCard, "版本", versionName, false);
        addDetailRow(detailCard, "进程名", emptyTo(app.processName, "未知"), true);
        File apk = app.apk;
        addDetailRow(detailCard, "APK 大小", formatSize(apk.length()), false);
        addDetailRow(detailCard, "导入时间", formatTime(apk.lastModified()), false);
        addDetailRow(detailCard, "文件路径", apk.getAbsolutePath(), true);
        content.addView(detailCard);

        scroll.addView(content, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT));
        column.addView(scroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        page.addView(column, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
    }

    private LinearLayout buildTopBar(String titleText, String backText, Runnable backAction) {
        LinearLayout bar = new LinearLayout(activity);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(HostTheme.dp(activity, 6), HostTheme.dp(activity, 10),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 8));
        TextView back = text(backText, 14, HostTheme.ACCENT);
        back.setPadding(HostTheme.dp(activity, 10), HostTheme.dp(activity, 8),
                HostTheme.dp(activity, 10), HostTheme.dp(activity, 8));
        back.setOnClickListener(view -> backAction.run());
        bar.addView(back);
        TextView title = text(titleText, 17, HostTheme.TEXT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(HostTheme.dp(activity, 6), 0, 0, 0);
        bar.addView(title);
        return bar;
    }

    private LinearLayout buildLanguageCard() {
        LinearLayout card = card();
        String selected = VmSettings.getLocaleTag(activity);
        String[][] languages = VmSettings.LANGUAGES;
        for (int i = 0; i < languages.length; i++) {
            String tag = languages[i][0];
            String label = languages[i][1];
            boolean checked = tag.equals(selected);
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(HostTheme.dp(activity, 14), HostTheme.dp(activity, 13),
                    HostTheme.dp(activity, 14), HostTheme.dp(activity, 13));
            TextView name = text(label, 15, checked ? HostTheme.ACCENT : HostTheme.TEXT);
            if (checked) name.setTypeface(Typeface.DEFAULT_BOLD);
            row.addView(name, new LinearLayout.LayoutParams(
                    0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
            if (checked) {
                TextView mark = text("✓", 15, HostTheme.ACCENT);
                mark.setTypeface(Typeface.DEFAULT_BOLD);
                row.addView(mark);
            }
            row.setOnClickListener(view -> {
                VmSettings.setLocaleTag(activity, tag);
                listener.onLocaleChanged();
                showMain();
            });
            card.addView(row, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            if (i < languages.length - 1) card.addView(divider());
        }
        return card;
    }

    private LinearLayout buildAppListCard() {
        LinearLayout card = card();
        if (apps.isEmpty()) {
            TextView empty = text("暂无已安装应用", 14, HostTheme.TEXT_SECONDARY);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, HostTheme.dp(activity, 24), 0, HostTheme.dp(activity, 24));
            card.addView(empty, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            return card;
        }
        for (int i = 0; i < apps.size(); i++) {
            final ApkEntry app = apps.get(i);
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 10),
                    HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
            row.addView(buildIcon(app, 40), new LinearLayout.LayoutParams(
                    HostTheme.dp(activity, 40), HostTheme.dp(activity, 40)));
            LinearLayout texts = new LinearLayout(activity);
            texts.setOrientation(LinearLayout.VERTICAL);
            texts.setPadding(HostTheme.dp(activity, 12), 0, HostTheme.dp(activity, 8), 0);
            TextView name = text(app.label == null || app.label.isEmpty()
                    ? app.apk.getName() : app.label, 14, HostTheme.TEXT);
            name.setMaxLines(1);
            name.setEllipsize(TextUtils.TruncateAt.END);
            texts.addView(name);
            String info = emptyTo(app.packageName, app.apk.getName());
            if (app.versionName != null && !app.versionName.isEmpty()) {
                info += " · " + app.versionName;
            }
            TextView sub = text(info, 11, HostTheme.TEXT_SECONDARY);
            sub.setMaxLines(1);
            sub.setEllipsize(TextUtils.TruncateAt.END);
            sub.setPadding(0, HostTheme.dp(activity, 2), 0, 0);
            texts.addView(sub);
            row.addView(texts, new LinearLayout.LayoutParams(
                    0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
            row.addView(text("›", 18, HostTheme.TEXT_SECONDARY));
            row.setOnClickListener(view -> showDetail(app));
            card.addView(row, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            if (i < apps.size() - 1) card.addView(divider());
        }
        return card;
    }

    private View buildIcon(ApkEntry app, int sizeDp) {
        FrameLayout box = new FrameLayout(activity);
        box.setBackground(HostTheme.card(activity, HostTheme.CARD_SOFT, 14));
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
            TextView glyph = text(label.substring(0, 1).toUpperCase(Locale.getDefault()),
                    sizeDp * 0.42f, HostTheme.ACCENT);
            glyph.setTypeface(Typeface.DEFAULT_BOLD);
            glyph.setGravity(Gravity.CENTER);
            box.addView(glyph, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }
        return box;
    }

    private void addDetailRow(LinearLayout card, String label, String value,
                              boolean selectable) {
        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.VERTICAL);
        row.setPadding(HostTheme.dp(activity, 14), HostTheme.dp(activity, 10),
                HostTheme.dp(activity, 14), HostTheme.dp(activity, 10));
        TextView labelView = text(label, 11, HostTheme.TEXT_SECONDARY);
        row.addView(labelView);
        TextView valueView = text(value, 14, HostTheme.TEXT);
        valueView.setPadding(0, HostTheme.dp(activity, 3), 0, 0);
        if (selectable) valueView.setTextIsSelectable(true);
        row.addView(valueView);
        card.addView(row, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        if (card.getChildCount() > 1) {
            // 行间分隔线插在当前行之前
            View last = row;
            int index = card.indexOfChild(last);
            card.addView(divider(), index);
        }
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(activity);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(HostTheme.card(activity, HostTheme.CARD, 14));
        return card;
    }

    private View divider() {
        View divider = new View(activity);
        divider.setBackgroundColor(0x12000000);
        divider.setLayoutParams(new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, HostTheme.dp(activity, 0.5f))));
        return divider;
    }

    private TextView sectionTitle(String value) {
        TextView title = text(value, 12, HostTheme.TEXT_SECONDARY);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(HostTheme.dp(activity, 4), HostTheme.dp(activity, 16),
                HostTheme.dp(activity, 4), HostTheme.dp(activity, 8));
        return title;
    }

    private TextView hintText(String value) {
        TextView hint = text(value, 11, HostTheme.TEXT_SECONDARY);
        hint.setPadding(HostTheme.dp(activity, 4), HostTheme.dp(activity, 8),
                HostTheme.dp(activity, 4), 0);
        return hint;
    }

    private TextView text(String value, float sizeSp, int color) {
        TextView view = new TextView(activity);
        view.setText(value);
        view.setTextColor(color);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        return view;
    }

    private static String emptyTo(String value, String fallback) {
        return value == null || value.isEmpty() ? fallback : value;
    }

    private static String formatSize(long bytes) {
        if (bytes <= 0) return "未知";
        if (bytes < 1024) return bytes + " B";
        double kb = bytes / 1024.0;
        if (kb < 1024) return String.format(Locale.US, "%.1f KB", kb);
        return String.format(Locale.US, "%.2f MB", kb / 1024.0);
    }

    private static String formatTime(long millis) {
        if (millis <= 0) return "未知";
        return new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(new Date(millis));
    }
}
