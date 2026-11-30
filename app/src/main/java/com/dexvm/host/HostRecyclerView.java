package com.dexvm.host;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;

import androidx.annotation.NonNull;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

/**
 * RecyclerView host for bridged guest children.
 *
 * <p>The VM bridge already owns item materialization and identity. A single adapter item
 * preserves that child order while the real RecyclerView provides native vertical scrolling.
 */
final class HostRecyclerView extends RecyclerView {
    private final LinearLayout content;

    HostRecyclerView(Context context) {
        super(context);
        setLayoutManager(new LinearLayoutManager(context, VERTICAL, false));
        setNestedScrollingEnabled(true);
        content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        setAdapter(new Adapter<ContentHolder>() {
            @NonNull
            @Override
            public ContentHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
                return new ContentHolder(content);
            }

            @Override
            public void onBindViewHolder(@NonNull ContentHolder holder, int position) {
            }

            @Override
            public int getItemCount() {
                return 1;
            }
        });
    }

    void addGuestChild(View child, ViewGroup.LayoutParams params) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        content.addView(child, params);
        getAdapter().notifyDataSetChanged();
        requestLayout();
    }

    private static final class ContentHolder extends ViewHolder {
        ContentHolder(@NonNull View itemView) {
            super(itemView);
        }
    }
}
