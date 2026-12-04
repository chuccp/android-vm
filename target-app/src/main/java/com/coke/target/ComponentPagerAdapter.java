package com.coke.target;

import android.graphics.Color;
import android.content.Context;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;

import java.util.ArrayList;
import java.util.List;

/** View-backed pages used by the Component Lab pager. */
final class ComponentPagerAdapter extends RecyclerView.Adapter<ComponentPagerAdapter.Holder> {
    interface Pages {
        String title(int position);

        String body(int position);
    }

    private static final int PAGE_COUNT = 3;
    private final Context context;
    private final Pages pages;
    private final List<Holder> holders = new ArrayList<>();
    private int visiblePosition;

    ComponentPagerAdapter(Context context, Pages pages) {
        this.context = context;
        this.pages = pages;
        setHasStableIds(true);
    }

    @NonNull
    public Holder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        FrameLayout root = new FrameLayout(context);
        TextView[] titles = new TextView[PAGE_COUNT];
        TextView[] bodies = new TextView[PAGE_COUNT];
        for (int index = 0; index < PAGE_COUNT; index++) {
            LinearLayout page = new LinearLayout(context);
            page.setOrientation(LinearLayout.VERTICAL);
            page.setGravity(Gravity.CENTER);
            page.setPadding(24, 24, 24, 24);
            page.setBackgroundColor(Color.rgb(244, 248, 245));
            TextView title = new TextView(context);
            title.setTextColor(Color.rgb(14, 55, 49));
            title.setTextSize(18);
            title.setGravity(Gravity.CENTER);
            TextView body = new TextView(context);
            body.setTextColor(Color.rgb(105, 117, 135));
            body.setTextSize(13);
            body.setGravity(Gravity.CENTER);
            page.addView(title);
            page.addView(body);
            titles[index] = title;
            bodies[index] = body;
            root.addView(page, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
        }
        Holder holder = new Holder(root, titles, bodies);
        holders.add(holder);
        return holder;
    }

    @Override
    public void onBindViewHolder(@NonNull Holder holder, int position) {
        bindVisiblePage(holder);
        holder.itemView.setLayoutParams(new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private void bindVisiblePage(Holder holder) {
        for (int index = 0; index < PAGE_COUNT; index++) {
            View page = ((ViewGroup) holder.itemView).getChildAt(index);
            page.setVisibility(index == visiblePosition ? View.VISIBLE : View.GONE);
            holder.titles[index].setText(pages.title(index));
            holder.bodies[index].setText(pages.body(index));
        }
    }

    void showPage(int position) {
        visiblePosition = Math.max(0, Math.min(position, PAGE_COUNT - 1));
        for (Holder holder : holders) bindVisiblePage(holder);
    }

    @Override
    public int getItemCount() {
        return PAGE_COUNT;
    }

    @Override
    public long getItemId(int position) {
        return position;
    }

    static final class Holder extends RecyclerView.ViewHolder {
        final TextView[] titles;
        final TextView[] bodies;

        Holder(View itemView, TextView[] titles, TextView[] bodies) {
            super(itemView);
            this.titles = titles;
            this.bodies = bodies;
        }
    }
}
