package com.nestvm.host.ui;

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import com.nestvm.host.catalog.ApkEntry;

import java.util.List;
import java.util.Locale;

final class ApkGridAdapter extends BaseAdapter {
    interface RunningState {
        boolean isBackgroundRunning(ApkEntry app);
    }

    private static final int ICON_BOX_DP = 62;

    private final Context context;
    private final List<ApkEntry> apps;
    private final RunningState runningState;

    ApkGridAdapter(Context context, List<ApkEntry> apps, RunningState runningState) {
        this.context = context;
        this.apps = apps;
        this.runningState = runningState;
    }

    @Override
    public int getCount() {
        return apps.size() + 2;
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
        LinearLayout tile = new LinearLayout(context);
        tile.setOrientation(LinearLayout.VERTICAL);
        tile.setGravity(Gravity.CENTER_HORIZONTAL);
        tile.setPadding(HostTheme.dp(context, 2), HostTheme.dp(context, 1),
                HostTheme.dp(context, 2), HostTheme.dp(context, 1));
        addPressFeedback(tile);

        FrameLayout iconBox = new FrameLayout(context);
        tile.addView(iconBox, new LinearLayout.LayoutParams(
                HostTheme.dp(context, ICON_BOX_DP), HostTheme.dp(context, ICON_BOX_DP)));

        if (position < apps.size()) {
            bindApp(tile, iconBox, apps.get(position));
        } else if (position == apps.size()) {
            bindSettingsTile(tile, iconBox);
        } else {
            bindImportTile(tile, iconBox);
        }
        return tile;
    }

    private void bindApp(LinearLayout tile, FrameLayout iconBox, ApkEntry app) {
        Drawable drawable = app.icon;
        if (drawable != null) {
            iconBox.setBackground(HostTheme.card(context, HostTheme.CARD_SOFT,
                    ICON_BOX_DP / 3f, 0xFFE7EEF8, 1f));
            ImageView icon = new ImageView(context);
            icon.setImageDrawable(drawable);
            int padding = HostTheme.dp(context, 11);
            icon.setPadding(padding, padding, padding, padding);
            iconBox.addView(icon, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        } else {
            iconBox.setBackground(HostTheme.card(context, 0xFFE9F1FF,
                    ICON_BOX_DP / 3f, 0xFFD9E6FB, 1f));
            appendGlyph(iconBox, firstChar(app), 22f, HostTheme.ACCENT);
        }
        if (runningState != null && runningState.isBackgroundRunning(app)) {
            addBackgroundBadge(iconBox);
        }
        tile.addView(buildLabel(app.label, HostTheme.TEXT));
    }

    /** 应用在后台继续运行时，在图标右上角显示小圆点。 */
    private void addBackgroundBadge(FrameLayout iconBox) {
        int size = HostTheme.dp(context, 12);
        int inset = HostTheme.dp(context, 4);
        View badge = new View(context);
        GradientDrawable circle = new GradientDrawable();
        circle.setShape(GradientDrawable.OVAL);
        circle.setColor(0xFF34C759);
        circle.setStroke(Math.max(1, HostTheme.dp(context, 1.5f)), 0xFFFFFFFF);
        badge.setBackground(circle);
        badge.setElevation(HostTheme.dp(context, 2));
        badge.setContentDescription("后台运行中");
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(size, size);
        params.gravity = Gravity.TOP | Gravity.END;
        params.setMargins(0, inset, inset, 0);
        iconBox.addView(badge, params);
    }

    private void bindSettingsTile(LinearLayout tile, FrameLayout iconBox) {
        iconBox.setBackground(HostTheme.card(context, 0xFFE9F1FF,
                ICON_BOX_DP / 3f, 0xFFD9E6FB, 1f));
        appendGlyph(iconBox, "⚙", 27f, HostTheme.ACCENT);
        tile.addView(buildLabel("设置", HostTheme.TEXT));
    }

    private void bindImportTile(LinearLayout tile, FrameLayout iconBox) {
        iconBox.setBackground(HostTheme.dashedCard(context, 0x80FFFFFF,
                ICON_BOX_DP / 3f, 0xFFAFC0D8, 1.2f, 5f, 4f));
        appendGlyph(iconBox, "+", 28f, 0xFF6B7D96);
        tile.addView(buildLabel("导入 APK", HostTheme.TEXT_SECONDARY));
    }

    private void appendGlyph(FrameLayout iconBox, String glyphText, float sizeSp, int color) {
        TextView glyph = new TextView(context);
        glyph.setText(glyphText);
        glyph.setTextColor(color);
        glyph.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        glyph.setTypeface(Typeface.DEFAULT_BOLD);
        glyph.setGravity(Gravity.CENTER);
        iconBox.addView(glyph, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
    }

    private TextView buildLabel(String value, int color) {
        TextView label = new TextView(context);
        label.setText(value);
        label.setTextColor(color);
        label.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        label.setGravity(Gravity.CENTER);
        label.setMaxLines(1);
        label.setEllipsize(TextUtils.TruncateAt.END);
        label.setPadding(HostTheme.dp(context, 2), HostTheme.dp(context, 6),
                HostTheme.dp(context, 2), 0);
        return label;
    }

    private static String firstChar(ApkEntry app) {
        String label = app.label == null || app.label.isEmpty() ? app.apk.getName() : app.label;
        if (label == null || label.isEmpty()) return "?";
        return label.substring(0, 1).toUpperCase(Locale.getDefault());
    }

    private static void addPressFeedback(View tile) {
        tile.setOnTouchListener((view, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    view.setAlpha(0.58f);
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    view.setAlpha(1f);
                    break;
                default:
                    break;
            }
            return false;
        });
    }
}
