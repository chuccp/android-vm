package com.dexvm.host.legacy;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.ListView;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** Native ListView whose rows are the materialized guest item views. */
final class HostListView extends ListView implements GuestChildContainer {
    private final List<View> items = new ArrayList<>();
    private final Map<Integer, View> itemsById = new LinkedHashMap<>();
    private final RowAdapter adapter = new RowAdapter();

    HostListView(Context context) {
        super(context);
        setAdapter(adapter);
    }

    @Override
    public void addGuestChild(View child) {
        appendGuestChild(child);
    }

    @Override
    public void addGuestChild(int objectId, View child) {
        View previous = itemsById.put(objectId, child);
        if (previous != null && previous != child) items.remove(previous);
        appendGuestChild(child);
    }

    private void appendGuestChild(View child) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        items.add(child);
        adapter.notifyDataSetChanged();
    }

    @Override
    public void removeGuestChild(View child) {
        if (items.remove(child)) adapter.notifyDataSetChanged();
    }

    @Override
    public void removeGuestChild(int objectId, View child) {
        View tracked = itemsById.remove(objectId);
        View target = tracked != null ? tracked : child;
        if (target != null && items.remove(target)) adapter.notifyDataSetChanged();
    }

    @Override
    public void clearGuestChildren() {
        items.clear();
        itemsById.clear();
        setAdapter(adapter);
    }

    private final class RowAdapter extends BaseAdapter {
        @Override
        public int getCount() {
            return items.size();
        }

        @Override
        public Object getItem(int position) {
            return items.get(position);
        }

        @Override
        public long getItemId(int position) {
            return position;
        }

        @Override
        public View getView(int position, View convertView, ViewGroup parent) {
            View row = items.get(position);
            int rowHeight = Math.round(
                    48f * row.getResources().getDisplayMetrics().density);
            row.setLayoutParams(new LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    rowHeight));
            return row;
        }
    }
}
