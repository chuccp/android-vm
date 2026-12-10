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
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;

public class LinearLayout extends ViewGroup {
    public static final int HORIZONTAL = 0;
    public static final int VERTICAL = 1;

    public static final int SHOW_DIVIDER_NONE = 0;
    public static final int SHOW_DIVIDER_BEGINNING = 1;
    public static final int SHOW_DIVIDER_MIDDLE = 2;
    public static final int SHOW_DIVIDER_END = 4;

    private int mOrientation = HORIZONTAL;
    private int mGravity = Gravity.START | Gravity.TOP;
    private float mWeightSum = -1.0f;
    private boolean mBaselineAligned = true;
    private int mBaselineAlignedChildIndex = -1;
    private boolean mUseLargestChild;
    private int mShowDividers = SHOW_DIVIDER_NONE;
    private int mDividerPadding;
    private Drawable mDivider;

    public LinearLayout(Context context) {
        super(context);
    }

    public LinearLayout(Context context, AttributeSet attrs) {
        this(context);
    }

    public LinearLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public LinearLayout(Context context, AttributeSet attrs, int defStyleAttr,
                        int defStyleRes) {
        this(context);
    }

    public int getOrientation() {
        return mOrientation;
    }

    public void setOrientation(int orientation) {
        if (orientation != HORIZONTAL && orientation != VERTICAL) {
            throw new IllegalArgumentException("Invalid orientation: " + orientation);
        }
        if (mOrientation != orientation) {
            mOrientation = orientation;
            requestLayout();
        }
    }

    public int getGravity() {
        return mGravity;
    }

    public void setGravity(int gravity) {
        if (mGravity != gravity) {
            mGravity = gravity;
            requestLayout();
        }
    }

    public void setHorizontalGravity(int horizontalGravity) {
        setGravity((mGravity & ~Gravity.HORIZONTAL_GRAVITY_MASK)
                | (horizontalGravity & Gravity.HORIZONTAL_GRAVITY_MASK));
    }

    public void setVerticalGravity(int verticalGravity) {
        setGravity((mGravity & ~Gravity.VERTICAL_GRAVITY_MASK)
                | (verticalGravity & Gravity.VERTICAL_GRAVITY_MASK));
    }

    public boolean isBaselineAligned() {
        return mBaselineAligned;
    }

    public void setBaselineAligned(boolean baselineAligned) {
        mBaselineAligned = baselineAligned;
    }

    public int getBaselineAlignedChildIndex() {
        return mBaselineAlignedChildIndex;
    }

    public void setBaselineAlignedChildIndex(int index) {
        if (index < 0 || index >= getChildCount()) {
            throw new IllegalArgumentException("Invalid baseline child index");
        }
        mBaselineAlignedChildIndex = index;
    }

    public float getWeightSum() {
        return mWeightSum;
    }

    public void setWeightSum(float weightSum) {
        mWeightSum = Math.max(0.0f, weightSum);
    }

    public boolean isMeasureWithLargestChildEnabled() {
        return mUseLargestChild;
    }

    public void setMeasureWithLargestChildEnabled(boolean enabled) {
        mUseLargestChild = enabled;
    }

    public void setDividerDrawable(Drawable divider) {
        mDivider = divider;
    }

    public Drawable getDividerDrawable() {
        return mDivider;
    }

    public void setDividerPadding(int padding) {
        mDividerPadding = padding;
    }

    public int getDividerPadding() {
        return mDividerPadding;
    }

    public void setShowDividers(int showDividers) {
        mShowDividers = showDividers;
        requestLayout();
    }

    public int getShowDividers() {
        return mShowDividers;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        if (mOrientation == VERTICAL) {
            measureVertical(widthMeasureSpec, heightMeasureSpec);
        } else {
            measureHorizontal(widthMeasureSpec, heightMeasureSpec);
        }
    }

    private LayoutParams childLayoutParams(View child) {
        ViewGroup.LayoutParams params = child.getGuestLayoutParams();
        if (params instanceof LayoutParams) return (LayoutParams) params;
        if (params == null) return generateDefaultLayoutParams();
        return generateLayoutParams(params);
    }

    private void measureHorizontal(int widthMeasureSpec, int heightMeasureSpec) {
        final int count = getGuestChildCount();
        int totalWeight = 0;
        int totalLength = getPaddingLeft() + getPaddingRight();
        int maxHeight = getPaddingTop() + getPaddingBottom();
        int alternativeMaxHeight = maxHeight;
        float totalWeightFloat = 0.0f;
        int weightChildCount = 0;
        int parentWidth = MeasureSpec.getSize(widthMeasureSpec)
                - getPaddingLeft() - getPaddingRight();

        for (int i = 0; i < count; i++) {
            View child = getGuestChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            LayoutParams lp = childLayoutParams(child);
            float weight = Math.max(0.0f, lp.weight);
            totalWeightFloat += weight;
            if (weight > 0.0f) weightChildCount++;
            int childWidthSpec;
            if (weight > 0.0f && MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.EXACTLY) {
                childWidthSpec = MeasureSpec.makeMeasureSpec(0, MeasureSpec.EXACTLY);
            } else {
                childWidthSpec = getChildMeasureSpec(
                        widthMeasureSpec,
                        getPaddingLeft() + getPaddingRight()
                                + lp.leftMargin + lp.rightMargin,
                        lp.width);
            }
            int childHeightSpec = getChildMeasureSpec(
                    heightMeasureSpec,
                    getPaddingTop() + getPaddingBottom()
                            + lp.topMargin + lp.bottomMargin,
                    lp.height);
            child.measure(childWidthSpec, childHeightSpec);
            totalLength += child.getMeasuredWidth() + lp.leftMargin + lp.rightMargin;
            int childHeight = child.getMeasuredHeight() + lp.topMargin + lp.bottomMargin;
            maxHeight = Math.max(maxHeight, childHeight);
            alternativeMaxHeight = Math.max(alternativeMaxHeight, childHeight);
        }

        if (totalWeightFloat > 0.0f
                && MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.EXACTLY) {
            float remaining = Math.max(0.0f, parentWidth - totalLength);
            float weightSum = mWeightSum > 0.0f ? mWeightSum : totalWeightFloat;
            for (int i = 0; i < count; i++) {
                View child = getGuestChildAt(i);
                if (child == null || child.getVisibility() == GONE) continue;
                LayoutParams lp = childLayoutParams(child);
                if (lp.weight <= 0.0f) continue;
                int share = (int) (remaining * lp.weight / weightSum);
                int childHeightSpec = getChildMeasureSpec(
                        heightMeasureSpec,
                        getPaddingTop() + getPaddingBottom()
                                + lp.topMargin + lp.bottomMargin,
                        lp.height);
                child.measure(MeasureSpec.makeMeasureSpec(
                                Math.max(0, child.getMeasuredWidth() + share),
                                MeasureSpec.EXACTLY),
                        childHeightSpec);
            }
        }

        setMeasuredDimension(resolveSize(totalLength, widthMeasureSpec),
                resolveSize(maxHeight, heightMeasureSpec));
    }

    private void measureVertical(int widthMeasureSpec, int heightMeasureSpec) {
        final int count = getGuestChildCount();
        int totalLength = getPaddingTop() + getPaddingBottom();
        int maxWidth = getPaddingLeft() + getPaddingRight();
        int parentHeight = MeasureSpec.getSize(heightMeasureSpec)
                - getPaddingTop() - getPaddingBottom();
        float totalWeight = 0.0f;

        for (int i = 0; i < count; i++) {
            View child = getGuestChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            LayoutParams lp = childLayoutParams(child);
            totalWeight += Math.max(0.0f, lp.weight);
            int childWidthSpec = getChildMeasureSpec(
                    widthMeasureSpec,
                    getPaddingLeft() + getPaddingRight()
                            + lp.leftMargin + lp.rightMargin,
                    lp.width);
            int childHeightSpec;
            if (lp.weight > 0.0f
                    && MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.EXACTLY) {
                childHeightSpec = MeasureSpec.makeMeasureSpec(0, MeasureSpec.EXACTLY);
            } else {
                childHeightSpec = getChildMeasureSpec(
                        heightMeasureSpec,
                        getPaddingTop() + getPaddingBottom()
                                + lp.topMargin + lp.bottomMargin,
                        lp.height);
            }
            child.measure(childWidthSpec, childHeightSpec);
            totalLength += child.getMeasuredHeight() + lp.topMargin + lp.bottomMargin;
            maxWidth = Math.max(maxWidth,
                    child.getMeasuredWidth() + lp.leftMargin + lp.rightMargin
                            + getPaddingLeft() + getPaddingRight());
        }

        if (totalWeight > 0.0f
                && MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.EXACTLY) {
            float remaining = Math.max(0.0f, parentHeight - totalLength);
            float weightSum = mWeightSum > 0.0f ? mWeightSum : totalWeight;
            for (int i = 0; i < count; i++) {
                View child = getGuestChildAt(i);
                if (child == null || child.getVisibility() == GONE) continue;
                LayoutParams lp = childLayoutParams(child);
                if (lp.weight <= 0.0f) continue;
                int share = (int) (remaining * lp.weight / weightSum);
                int childWidthSpec = getChildMeasureSpec(
                        widthMeasureSpec,
                        getPaddingLeft() + getPaddingRight()
                                + lp.leftMargin + lp.rightMargin,
                        lp.width);
                child.measure(childWidthSpec,
                        MeasureSpec.makeMeasureSpec(
                                Math.max(0, child.getMeasuredHeight() + share),
                                MeasureSpec.EXACTLY));
            }
        }

        setMeasuredDimension(resolveSize(maxWidth, widthMeasureSpec),
                resolveSize(totalLength, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        if (mOrientation == VERTICAL) {
            layoutVertical();
        } else {
            layoutHorizontal();
        }
    }

    private void layoutHorizontal() {
        final int count = getGuestChildCount();
        final int width = getWidth();
        int childTop = getPaddingTop();
        int childLeft = getPaddingLeft();
        for (int i = 0; i < count; i++) {
            View child = getGuestChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            LayoutParams lp = childLayoutParams(child);
            int childWidth = child.getMeasuredWidth();
            int childHeight = child.getMeasuredHeight();
            childLeft += lp.leftMargin;
            int top = childTop + lp.topMargin;
            top += gravityOffset(mGravity & Gravity.VERTICAL_GRAVITY_MASK,
                    getPaddingTop() + getPaddingBottom(), getHeight(), childHeight,
                    lp.topMargin, lp.bottomMargin);
            child.layout(childLeft, top, childLeft + childWidth, top + childHeight);
            childLeft += childWidth + lp.rightMargin;
        }
    }

    private void layoutVertical() {
        final int count = getGuestChildCount();
        int childTop = getPaddingTop();
        int childLeft = getPaddingLeft();
        for (int i = 0; i < count; i++) {
            View child = getGuestChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            LayoutParams lp = childLayoutParams(child);
            int childWidth = child.getMeasuredWidth();
            int childHeight = child.getMeasuredHeight();
            childTop += lp.topMargin;
            int left = childLeft + lp.leftMargin;
            left += gravityOffset(mGravity & Gravity.HORIZONTAL_GRAVITY_MASK,
                    getPaddingLeft() + getPaddingRight(), getWidth(), childWidth,
                    lp.leftMargin, lp.rightMargin);
            child.layout(left, childTop, left + childWidth, childTop + childHeight);
            childTop += childHeight + lp.bottomMargin;
        }
    }

    private static int gravityOffset(int gravity, int padding, int parentSize,
                                     int childSize, int leadingMargin, int trailingMargin) {
        int remaining = parentSize - padding - leadingMargin - trailingMargin - childSize;
        if ((gravity & Gravity.CENTER_HORIZONTAL) != 0
                || (gravity & Gravity.CENTER_VERTICAL) != 0
                || gravity == Gravity.CENTER) {
            return Math.max(0, remaining / 2);
        }
        if ((gravity & Gravity.RIGHT) != 0 || (gravity & Gravity.BOTTOM) != 0) {
            return Math.max(0, remaining);
        }
        return 0;
    }

    @Override
    protected LayoutParams generateDefaultLayoutParams() {
        if (mOrientation == HORIZONTAL) {
            return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        }
        return new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
    }

    @Override
    protected LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) {
        return p instanceof LayoutParams
                ? new LayoutParams((LayoutParams) p)
                : new LayoutParams(p);
    }

    @Override
    public LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    @Override
    protected boolean checkLayoutParams(ViewGroup.LayoutParams p) {
        return p instanceof LayoutParams;
    }

    public static class LayoutParams extends ViewGroup.MarginLayoutParams {
        public int gravity = -1;
        public float weight;

        public LayoutParams(Context c, AttributeSet attrs) {
            super(c, attrs);
        }

        public LayoutParams(int width, int height) {
            super(width, height);
        }

        public LayoutParams(int width, int height, float weight) {
            super(width, height);
            this.weight = weight;
        }

        public LayoutParams(ViewGroup.LayoutParams p) {
            super(p);
        }

        public LayoutParams(MarginLayoutParams source) {
            super(source);
        }

        public LayoutParams(LayoutParams source) {
            super(source);
            gravity = source.gravity;
            weight = source.weight;
        }
    }
}
