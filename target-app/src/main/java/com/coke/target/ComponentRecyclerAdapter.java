package com.coke.target;

import android.content.Context;
import android.graphics.Color;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;

/** Small RecyclerView adapter used by the Component Lab. */
final class ComponentRecyclerAdapter
        extends RecyclerView.Adapter<ComponentRecyclerAdapter.Holder> {
    interface OnItemClick {
        void onClick(String title);
    }

    private final String[] items;
    private final OnItemClick listener;

    ComponentRecyclerAdapter(String[] items, OnItemClick listener) {
        this.items = items;
        this.listener = listener;
        setHasStableIds(true);
    }

    @Override
    public long getItemId(int position) {
        return position;
    }

    @NonNull
    @Override
    public Holder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        Context context = parent.getContext();
        LinearLayout row = new LinearLayout(context);
        row.setOrientation(LinearLayout.VERTICAL);
        row.setPadding(24, 18, 24, 18);
        TextView title = new TextView(context);
        title.setTextColor(Color.rgb(22, 27, 38));
        title.setTextSize(15);
        TextView detail = new TextView(context);
        detail.setText("RecyclerView item · click to select");
        detail.setTextColor(Color.rgb(105, 117, 135));
        detail.setTextSize(11);
        row.addView(title);
        row.addView(detail);
        return new Holder(row, title);
    }

    @Override
    public void onBindViewHolder(@NonNull Holder holder, int position) {
        String title = items[position];
        holder.title.setText(title);
        holder.itemView.setBackgroundColor(position % 2 == 0
                ? Color.rgb(244, 248, 245)
                : Color.rgb(234, 240, 251));
        holder.itemView.setOnClickListener(view -> listener.onClick(title));
    }

    @Override
    public int getItemCount() {
        return items.length;
    }

    static final class Holder extends RecyclerView.ViewHolder {
        final TextView title;

        Holder(@NonNull View itemView, TextView title) {
            super(itemView);
            this.title = title;
        }
    }
}
