package android.widget;

/*
 * Copyright (C) 2006 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 */

import android.content.Context;
import android.util.AttributeSet;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.List;

public class RelativeLayout extends ViewGroup {
    public static final int TRUE = -1;
    public static final int LEFT_OF = 0;
    public static final int RIGHT_OF = 1;
    public static final int ABOVE = 2;
    public static final int BELOW = 3;
    public static final int ALIGN_BASELINE = 4;
    public static final int ALIGN_LEFT = 5;
    public static final int ALIGN_TOP = 6;
    public static final int ALIGN_RIGHT = 7;
    public static final int ALIGN_BOTTOM = 8;
    public static final int ALIGN_PARENT_LEFT = 9;
    public static final int ALIGN_PARENT_TOP = 10;
    public static final int ALIGN_PARENT_RIGHT = 11;
    public static final int ALIGN_PARENT_BOTTOM = 12;
    public static final int CENTER_IN_PARENT = 13;
    public static final int CENTER_HORIZONTAL = 14;
    public static final int CENTER_VERTICAL = 15;
    public static final int START_OF = 16;
    public static final int END_OF = 17;
    public static final int ALIGN_START = 18;
    public static final int ALIGN_END = 19;
    public static final int ALIGN_PARENT_START = 20;
    public static final int ALIGN_PARENT_END = 21;
    public static final int RULES_LENGTH = 22;

    private int mGravity = Gravity.START | Gravity.TOP;

    public RelativeLayout(Context context) {
        super(context);
    }

    public RelativeLayout(Context context, AttributeSet attrs) {
        this(context);
    }

    public RelativeLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public RelativeLayout(Context context, AttributeSet attrs, int defStyleAttr,
                          int defStyleRes) {
        this(context);
    }

    public void setGravity(int gravity) {
        mGravity = gravity;
        requestLayout();
    }

    public int getGravity() {
        return mGravity;
    }

    @Override
    public void requestLayout() {
        super.requestLayout();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int count = getChildCount();
        final int parentWidth = MeasureSpec.getSize(widthMeasureSpec);
        final int parentHeight = MeasureSpec.getSize(heightMeasureSpec);
        final int paddingLeft = getPaddingLeft();
        final int paddingTop = getPaddingTop();
        final int paddingRight = getPaddingRight();
        final int paddingBottom = getPaddingBottom();

        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            RelativeLayout$LayoutParams lp = (RelativeLayout$LayoutParams) child.getLayoutParams();
            int widthSpec = getChildMeasureSpec(widthMeasureSpec,
                    paddingLeft + paddingRight + lp.leftMargin + lp.rightMargin, lp.width);
            int heightSpec = getChildMeasureSpec(heightMeasureSpec,
                    paddingTop + paddingBottom + lp.topMargin + lp.bottomMargin, lp.height);
            child.measure(widthSpec, heightSpec);
        }

        int maxWidth = paddingLeft + paddingRight;
        int maxHeight = paddingTop + paddingBottom;
        for (int pass = 0; pass < count + 1; pass++) {
            boolean changed = false;
            for (int i = 0; i < count; i++) {
                View child = getChildAt(i);
                if (child == null || child.getVisibility() == GONE) continue;
                RelativeLayout$LayoutParams lp = (RelativeLayout$LayoutParams) child.getLayoutParams();
                int[] box = resolveChildBox(child, lp, parentWidth, parentHeight);
                int desiredWidth = Math.max(child.getMeasuredWidth(), box[2] - box[0]);
                int desiredHeight = Math.max(child.getMeasuredHeight(), box[3] - box[1]);
                if (desiredWidth != child.getMeasuredWidth()
                        || desiredHeight != child.getMeasuredHeight()) {
                    child.measure(MeasureSpec.makeMeasureSpec(
                                    Math.max(0, desiredWidth), MeasureSpec.EXACTLY),
                            MeasureSpec.makeMeasureSpec(
                                    Math.max(0, desiredHeight), MeasureSpec.EXACTLY));
                    changed = true;
                }
                box = resolveChildBox(child, lp, parentWidth, parentHeight);
                maxWidth = Math.max(maxWidth, box[2] + lp.rightMargin);
                maxHeight = Math.max(maxHeight, box[3] + lp.bottomMargin);
            }
            if (!changed) break;
        }
        setMeasuredDimension(resolveSize(maxWidth, widthMeasureSpec),
                resolveSize(maxHeight, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        final int width = r - l;
        final int height = b - t;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            RelativeLayout$LayoutParams lp = (RelativeLayout$LayoutParams) child.getLayoutParams();
            int[] box = resolveChildBox(child, lp, width, height);
            child.layout(box[0], box[1], box[2], box[3]);
        }
    }

    private int[] resolveChildBox(View child, RelativeLayout$LayoutParams lp, int parentWidth,
                                  int parentHeight) {
        final int paddingLeft = getPaddingLeft();
        final int paddingTop = getPaddingTop();
        final int paddingRight = getPaddingRight();
        final int paddingBottom = getPaddingBottom();
        int width = child.getMeasuredWidth();
        int height = child.getMeasuredHeight();
        int left = paddingLeft + lp.leftMargin;
        int top = paddingTop + lp.topMargin;
        int right = left + width;
        int bottom = top + height;

        View anchor;
        if (lp.hasRule(ALIGN_PARENT_LEFT) || lp.hasRule(ALIGN_PARENT_START)
                || lp.hasRule(ALIGN_PARENT_RIGHT) || lp.hasRule(ALIGN_PARENT_END)
                || lp.hasRule(CENTER_IN_PARENT) || lp.hasRule(CENTER_HORIZONTAL)) {
            left = gravityHorizontal(lp, paddingLeft, parentWidth - paddingRight,
                    lp.leftMargin, lp.rightMargin, width);
            right = left + width;
        }
        if (lp.hasRule(ALIGN_PARENT_TOP) || lp.hasRule(ALIGN_PARENT_BOTTOM)
                || lp.hasRule(CENTER_IN_PARENT) || lp.hasRule(CENTER_VERTICAL)) {
            top = gravityVertical(lp, paddingTop, parentHeight - paddingBottom,
                    lp.topMargin, lp.bottomMargin, height);
            bottom = top + height;
        }

        anchor = findRuleAnchor(lp, LEFT_OF, START_OF);
        if (anchor != null) {
            right = anchor.getLeft() - lp.rightMargin;
            left = right - width;
        }
        anchor = findRuleAnchor(lp, RIGHT_OF, END_OF);
        if (anchor != null) {
            left = anchor.getRight() + lp.leftMargin;
            right = left + width;
        }
        anchor = findRuleAnchor(lp, ALIGN_LEFT, ALIGN_START);
        if (anchor != null) {
            left = anchor.getLeft() + lp.leftMargin;
            right = left + width;
        }
        anchor = findRuleAnchor(lp, ALIGN_RIGHT, ALIGN_END);
        if (anchor != null) {
            right = anchor.getRight() - lp.rightMargin;
            left = right - width;
        }
        anchor = findRuleAnchor(lp, ABOVE, -1);
        if (anchor != null) {
            bottom = anchor.getTop() - lp.bottomMargin;
            top = bottom - height;
        }
        anchor = findRuleAnchor(lp, BELOW, -1);
        if (anchor != null) {
            top = anchor.getBottom() + lp.topMargin;
            bottom = top + height;
        }
        anchor = findRuleAnchor(lp, ALIGN_TOP, -1);
        if (anchor != null) {
            top = anchor.getTop() + lp.topMargin;
            bottom = top + height;
        }
        anchor = findRuleAnchor(lp, ALIGN_BOTTOM, -1);
        if (anchor != null) {
            bottom = anchor.getBottom() - lp.bottomMargin;
            top = bottom - height;
        }
        return new int[] {left, top, right, bottom};
    }

    private View findRuleAnchor(RelativeLayout$LayoutParams lp, int first, int second) {
        int id = lp.getRule(first);
        if (id == 0 && second >= 0) id = lp.getRule(second);
        return id == 0 ? null : findViewById(id);
    }

    private int gravityHorizontal(RelativeLayout$LayoutParams lp, int start, int end,
                                  int leadingMargin, int trailingMargin, int size) {
        boolean right = lp.hasRule(ALIGN_PARENT_RIGHT) || lp.hasRule(ALIGN_PARENT_END);
        boolean center = lp.hasRule(CENTER_IN_PARENT) || lp.hasRule(CENTER_HORIZONTAL);
        if (center) return start + Math.max(0, end - start - leadingMargin - trailingMargin
                - size) / 2 + leadingMargin;
        if (right) return end - trailingMargin - size;
        return start + leadingMargin;
    }

    private int gravityVertical(RelativeLayout$LayoutParams lp, int start, int end,
                                int leadingMargin, int trailingMargin, int size) {
        boolean bottom = lp.hasRule(ALIGN_PARENT_BOTTOM);
        boolean center = lp.hasRule(CENTER_IN_PARENT) || lp.hasRule(CENTER_VERTICAL);
        if (center) return start + Math.max(0, end - start - leadingMargin - trailingMargin
                - size) / 2 + leadingMargin;
        if (bottom) return end - trailingMargin - size;
        return start + leadingMargin;
    }

    @Override
    protected RelativeLayout$LayoutParams generateDefaultLayoutParams() {
        return new RelativeLayout$LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
    }

    @Override
    protected RelativeLayout$LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) {
        return p instanceof RelativeLayout$LayoutParams
                ? new RelativeLayout$LayoutParams((RelativeLayout$LayoutParams) p)
                : new RelativeLayout$LayoutParams((ViewGroup.LayoutParams) p);
    }

    @Override
    public RelativeLayout$LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new RelativeLayout$LayoutParams(getContext(), attrs);
    }

    @Override
    protected boolean checkLayoutParams(ViewGroup.LayoutParams p) {
        return p instanceof RelativeLayout$LayoutParams;
    }
}
