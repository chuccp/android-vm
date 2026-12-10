package com.dexvm.host.legacy;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.widget.RadioGroup;

/** RadioGroup that keeps guest view ids so mCheckedId can be synchronized. */
final class HostRadioGroup extends RadioGroup implements GuestChildContainer {
    private static final int NO_PENDING_CHECK = Integer.MIN_VALUE;
    private int pendingCheckedId = NO_PENDING_CHECK;
    private final int rowHeight;

    HostRadioGroup(Context context) {
        super(context);
        setOrientation(VERTICAL);
        rowHeight = Math.round(32f * getResources().getDisplayMetrics().density);
    }

    @Override
    public void addGuestChild(View child) {
        if (child.getParent() instanceof ViewGroup) {
            ((ViewGroup) child.getParent()).removeView(child);
        }
        addView(child, new ViewGroup.MarginLayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                rowHeight));
        if (pendingCheckedId != NO_PENDING_CHECK) applyCheckedId(pendingCheckedId);
    }

    @Override
    public void removeGuestChild(View child) {
        removeView(child);
    }

    @Override
    public void clearGuestChildren() {
        removeAllViews();
    }

    void applyCheckedId(int checkedId) {
        pendingCheckedId = checkedId;
        if (checkedId == -1) {
            clearCheck();
            return;
        }
        View child = findViewById(checkedId);
        if (child != null) check(checkedId);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        int visibleRows = 0;
        for (int i = 0; i < getChildCount(); i++) {
            if (getChildAt(i).getVisibility() != GONE) visibleRows++;
        }
        int contentWidth = Math.max(0, width - getPaddingLeft() - getPaddingRight());
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == GONE) continue;
            child.measure(MeasureSpec.makeMeasureSpec(contentWidth, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(rowHeight, MeasureSpec.EXACTLY));
        }
        int height = visibleRows * rowHeight + getPaddingTop() + getPaddingBottom();
        setMeasuredDimension(
                resolveSize(width, widthMeasureSpec), resolveSize(height, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        int x = getPaddingLeft();
        int y = getPaddingTop();
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == GONE) continue;
            child.layout(x, y, x + child.getMeasuredWidth(), y + rowHeight);
            y += rowHeight;
        }
    }
}
