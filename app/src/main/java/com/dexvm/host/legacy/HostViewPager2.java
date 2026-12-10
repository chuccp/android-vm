package com.dexvm.host.legacy;

import android.content.Context;
import android.graphics.Color;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;
import androidx.viewpager2.widget.ViewPager2;

import java.util.ArrayList;
import java.util.List;

/** Host ViewPager2 whose pages are the materialized guest fragment views. */
final class HostViewPager2 extends FrameLayout implements GuestChildContainer {
    private final List<View> pages = new ArrayList<>();
    private final ViewPager2 pager;
    private final PageAdapter adapter;
    private final TextView indicator;

    HostViewPager2(Context context) {
        super(context);
        pager = new ViewPager2(context);
        pager.setOrientation(ViewPager2.ORIENTATION_HORIZONTAL);
        addView(pager, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        indicator = new TextView(context);
        indicator.setText("Page 1");
        indicator.setTextColor(Color.WHITE);
        indicator.setTextSize(11);
        indicator.setGravity(Gravity.CENTER);
        indicator.setBackgroundColor(0x660E3731);
        FrameLayout.LayoutParams indicatorParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        indicatorParams.bottomMargin = 8;
        addView(indicator, indicatorParams);
        adapter = new PageAdapter();
        pager.setAdapter(adapter);
    }

    @Override
    public void addGuestChild(View child) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        pages.add(child);
        adapter.notifyItemInserted(pages.size() - 1);
    }

    @Override
    public void removeGuestChild(View child) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        int index = pages.indexOf(child);
        if (index >= 0) {
            pages.remove(index);
            adapter.notifyItemRemoved(index);
        }
    }

    @Override
    public void clearGuestChildren() {
        int count = pages.size();
        for (View page : pages) {
            if (page.getParent() instanceof ViewGroup) {
                ((ViewGroup) page.getParent()).removeView(page);
            }
        }
        pages.clear();
        if (count > 0) adapter.notifyItemRangeRemoved(0, count);
    }

    void applyCurrentItem(int index) {
        if (pages.isEmpty()) return;
        int bounded = Math.max(0, index);
        if (bounded < pages.size() && pager.getCurrentItem() != bounded) {
            pager.setCurrentItem(bounded, false);
        }
        indicator.setText("Page " + (bounded + 1));
    }

    private final class PageAdapter extends RecyclerView.Adapter<PageHolder> {
        @NonNull
        @Override
        public PageHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
            FrameLayout page = new FrameLayout(parent.getContext());
            page.setLayoutParams(new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
            return new PageHolder(page);
        }

        @Override
        public void onBindViewHolder(@NonNull PageHolder holder, int position) {
            View page = pages.get(position);
            if (page.getParent() instanceof ViewGroup) {
                ((ViewGroup) page.getParent()).removeView(page);
            }
            holder.frame.addView(page, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }

        @Override
        public int getItemCount() {
            return pages.size();
        }
    }

    private static final class PageHolder extends RecyclerView.ViewHolder {
        final FrameLayout frame;

        PageHolder(FrameLayout frame) {
            super(frame);
            this.frame = frame;
        }
    }
}
