package com.dexvm.host.ui;

import android.content.Context;
import android.graphics.Typeface;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import com.dexvm.host.catalog.ApkEntry;

import java.util.List;
import java.util.Locale;

final class ApkGridAdapter extends BaseAdapter {
    private final Context context;
    private final List<ApkEntry> apps;

    ApkGridAdapter(Context context, List<ApkEntry> apps) {
        this.context = context;
        this.apps = apps;
    }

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
        LinearLayout tile = new LinearLayout(context);
        tile.setOrientation(LinearLayout.VERTICAL);
        tile.setGravity(Gravity.CENTER_HORIZONTAL);

        FrameLayout iconBox = new FrameLayout(context);
        iconBox.setBackground(HostTheme.card(context, HostTheme.CARD_SOFT, 18));
        tile.addView(iconBox, new LinearLayout.LayoutParams(
                HostTheme.dp(context, 64), HostTheme.dp(context, 64)));

        if (position < apps.size()) {
            bindApp(tile, iconBox, apps.get(position));
        } else {
            bindImportTile(tile, iconBox);
        }
        return tile;
    }

    private void bindApp(LinearLayout tile, FrameLayout iconBox, ApkEntry app) {
        if (app.icon != null) {
            ImageView icon = new ImageView(context);
            icon.setImageDrawable(app.icon);
            int padding = HostTheme.dp(context, 12);
            icon.setPadding(padding, padding, padding, padding);
            iconBox.addView(icon, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        } else {
            TextView glyph = new TextView(context);
            String label = app.label == null || app.label.isEmpty() ? "?" : app.label;
            glyph.setText(label.substring(0, 1).toUpperCase(Locale.getDefault()));
            glyph.setTextColor(HostTheme.ACCENT);
            glyph.setTextSize(TypedValue.COMPLEX_UNIT_SP, 22);
            glyph.setTypeface(Typeface.DEFAULT_BOLD);
            glyph.setGravity(Gravity.CENTER);
            iconBox.addView(glyph, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }
        TextView name = new TextView(context);
        name.setText(app.label);
        name.setTextColor(HostTheme.TEXT);
        name.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        name.setGravity(Gravity.CENTER);
        name.setMaxLines(2);
        name.setPadding(0, HostTheme.dp(context, 5), 0, 0);
        tile.addView(name);
    }

    private void bindImportTile(LinearLayout tile, FrameLayout iconBox) {
        TextView plus = new TextView(context);
        plus.setText("+");
        plus.setTextColor(HostTheme.TEXT_SECONDARY);
        plus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 30);
        plus.setGravity(Gravity.CENTER);
        iconBox.addView(plus, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));

        TextView label = new TextView(context);
        label.setText("导入 APK");
        label.setTextColor(HostTheme.TEXT_SECONDARY);
        label.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        label.setGravity(Gravity.CENTER);
        label.setPadding(0, HostTheme.dp(context, 5), 0, 0);
        tile.addView(label);
    }
}
