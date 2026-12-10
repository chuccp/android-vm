package com.dexvm.host.legacy;

import android.content.Context;
import android.graphics.Color;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.StackView;
import android.widget.TextView;

/** Native StackView populated from the guest adapter's projected items. */
final class HostStackView extends StackView {
    private String[] items = new String[0];

    HostStackView(Context context) {
        super(context);
    }

    void applyItems(String packedItems, int selectedPosition) {
        String next = packedItems == null ? "" : packedItems;
        String[] nextItems = next.isEmpty() ? new String[0] : next.split("\n", -1);
        boolean changed = nextItems.length != items.length;
        if (!changed) {
            for (int i = 0; i < items.length; i++) {
                if (!items[i].equals(nextItems[i])) {
                    changed = true;
                    break;
                }
            }
        }
        if (!changed) {
            applySelection(selectedPosition);
            return;
        }
        items = nextItems;
        setAdapter(new BaseAdapter() {
            @Override public int getCount() { return items.length; }
            @Override public Object getItem(int position) { return items[position]; }
            @Override public long getItemId(int position) { return position; }
            @Override public View getView(int position, View convertView, ViewGroup parent) {
                TextView text = convertView instanceof TextView
                        ? (TextView) convertView : new TextView(getContext());
                text.setText(items[position]);
                text.setTextSize(14f);
                text.setTextColor(Color.rgb(14, 55, 49));
                text.setGravity(Gravity.CENTER);
                text.setPadding(dp(8), dp(8), dp(8), dp(8));
                return text;
            }
        });
        applySelection(selectedPosition);
    }

    private void applySelection(int selectedPosition) {
        if (items.length == 0) return;
        int target = Math.max(0, Math.min(selectedPosition, items.length - 1));
        if (getDisplayedChild() != target) setDisplayedChild(target);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
