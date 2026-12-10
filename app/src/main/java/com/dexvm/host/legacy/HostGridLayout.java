package com.dexvm.host.legacy;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;

/** Platform GridLayout that preserves guest-provided child geometry. */
final class HostGridLayout extends android.widget.GridLayout {
    private int appliedColumnCount = 2;

    HostGridLayout(Context context) {
        super(context);
    }

    void applyColumnCount(int columnCount) {
        int next = Math.max(1, columnCount);
        if (next == appliedColumnCount) return;
        appliedColumnCount = next;
        requestLayout();
    }

    @Override
    protected LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams();
    }

    @Override
    protected LayoutParams generateLayoutParams(ViewGroup.LayoutParams params) {
        return new LayoutParams(params);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int availableWidth = MeasureSpec.getSize(widthMeasureSpec);
        boolean exactWidth = MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.EXACTLY;
        int contentWidth = exactWidth
                ? Math.max(0, availableWidth - getPaddingLeft() - getPaddingRight())
                : 0;
        int cellWidth = contentWidth > 0
                ? Math.max(1, contentWidth / appliedColumnCount)
                : 0;
        int measuredMaxWidth = 0;
        int[] rowHeights = new int[Math.max(1,
                (getChildCount() + appliedColumnCount - 1) / appliedColumnCount)];
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.MarginLayoutParams lp =
                    (ViewGroup.MarginLayoutParams) child.getLayoutParams();
            int horizontalMargins = lp.leftMargin + lp.rightMargin;
            int widthForChild = cellWidth > 0
                    ? Math.max(0, cellWidth - horizontalMargins)
                    : 0;
            int childWidthSpec;
            if (widthForChild > 0) {
                childWidthSpec = MeasureSpec.makeMeasureSpec(
                        widthForChild,
                        lp.width == ViewGroup.LayoutParams.MATCH_PARENT || lp.width == 0
                                ? MeasureSpec.EXACTLY : MeasureSpec.AT_MOST);
            } else {
                childWidthSpec = getChildMeasureSpec(widthMeasureSpec,
                        getPaddingLeft() + getPaddingRight() + horizontalMargins, lp.width);
            }
            child.measure(childWidthSpec,
                    getChildMeasureSpec(heightMeasureSpec,
                            getPaddingTop() + getPaddingBottom()
                                    + lp.topMargin + lp.bottomMargin,
                            lp.height));
            measuredMaxWidth = Math.max(measuredMaxWidth, cellWidth > 0
                    ? cellWidth
                    : child.getMeasuredWidth() + horizontalMargins);
            int row = i / appliedColumnCount;
            rowHeights[row] = Math.max(rowHeights[row],
                    lp.topMargin + child.getMeasuredHeight() + lp.bottomMargin);
        }
        int width = exactWidth
                ? availableWidth
                : Math.min(availableWidth,
                        getPaddingLeft() + cellWidth * appliedColumnCount
                                + getPaddingRight());
        if (!exactWidth && cellWidth == 0) {
            width = getPaddingLeft() + measuredMaxWidth + getPaddingRight();
        }
        int height = getPaddingTop() + getPaddingBottom();
        for (int rowHeight : rowHeights) height += rowHeight;
        setMeasuredDimension(resolveSize(width, widthMeasureSpec),
                resolveSize(height, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        int contentWidth = Math.max(0,
                getWidth() - getPaddingLeft() - getPaddingRight());
        int cellWidth = Math.max(1, contentWidth / appliedColumnCount);
        int[] rowHeights = new int[Math.max(1,
                (getChildCount() + appliedColumnCount - 1) / appliedColumnCount)];
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.MarginLayoutParams lp =
                    (ViewGroup.MarginLayoutParams) child.getLayoutParams();
            int row = i / appliedColumnCount;
            rowHeights[row] = Math.max(rowHeights[row],
                    lp.topMargin + child.getMeasuredHeight() + lp.bottomMargin);
        }
        int[] rowTops = new int[rowHeights.length];
        int y = getPaddingTop();
        for (int row = 0; row < rowHeights.length; row++) {
            rowTops[row] = y;
            y += rowHeights[row];
        }
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.MarginLayoutParams lp =
                    (ViewGroup.MarginLayoutParams) child.getLayoutParams();
            int column = i % appliedColumnCount;
            int row = i / appliedColumnCount;
            int childLeft = getPaddingLeft() + column * cellWidth + lp.leftMargin;
            int childTop = rowTops[row] + lp.topMargin;
            int childWidth = Math.max(0,
                    cellWidth - lp.leftMargin - lp.rightMargin);
            child.layout(childLeft, childTop,
                    childLeft + childWidth,
                    childTop + child.getMeasuredHeight());
        }
    }
}
