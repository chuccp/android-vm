package com.dexvm.host.legacy;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.GridView;

import java.util.ArrayList;
import java.util.List;

/** Native GridView whose cells are the materialized guest item views. */
final class HostGridView extends GridView implements GuestChildContainer {
    private final List<View> items = new ArrayList<>();
    private final CellAdapter adapter = new CellAdapter();

    HostGridView(Context context) {
        super(context);
        setNumColumns(2);
    }

    @Override
    public void addGuestChild(View child) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        items.add(child);
        if (getAdapter() == null) setAdapter(adapter);
        adapter.notifyDataSetChanged();
    }

    @Override
    public void removeGuestChild(View child) {
        if (items.remove(child)) adapter.notifyDataSetChanged();
    }

    @Override
    public void clearGuestChildren() {
        items.clear();
        adapter.notifyDataSetChanged();
    }

    void applyColumns(int columns) {
        if (columns <= 0 || columns == getNumColumns()) return;
        boolean attached = getAdapter() != null;
        if (attached) setAdapter(null);
        setNumColumns(columns);
        if (attached) setAdapter(adapter);
    }

    private final class CellAdapter extends BaseAdapter {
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
            View cell = items.get(position);
            int cellHeight = Math.round(
                    48f * cell.getResources().getDisplayMetrics().density);
            cell.setLayoutParams(new LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    cellHeight));
            return cell;
        }
    }
}
