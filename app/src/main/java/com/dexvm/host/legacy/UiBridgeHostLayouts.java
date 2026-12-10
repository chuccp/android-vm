package com.dexvm.host.legacy;

import android.annotation.SuppressLint;
import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.RelativeLayout;
import android.widget.TableLayout;
import android.widget.TableRow;

import java.util.ArrayList;
import java.util.Map;

/** Host-side measure/layout for guest container geometry and fallback layout params. */
final class UiBridgeHostLayouts {
    static final int LAYOUT_FRAME = 0;
    static final int LAYOUT_VERTICAL = 1;
    static final int LAYOUT_HORIZONTAL = 2;

    @SuppressLint("ViewConstructor")
    static final class Linear extends LinearLayout {
        private final Map<View, Boolean> absoluteViews;
        private final Map<View, Integer> childGravity;
        private final Map<View, Float> childWeight;
        int gravityProp;
        int orientationProp = LAYOUT_VERTICAL;

        Linear(Context context, Map<View, Boolean> absoluteViews,
               Map<View, Integer> childGravity, Map<View, Float> childWeight) {
            super(context);
            this.absoluteViews = absoluteViews;
            this.childGravity = childGravity;
            this.childWeight = childWeight;
            setOrientation(VERTICAL);
        }

        @Override
        protected void onMeasure(int widthSpec, int heightSpec) {
            int mode = orientationProp == LAYOUT_VERTICAL
                    ? LAYOUT_VERTICAL : LAYOUT_HORIZONTAL;
            int[] extent = measureLayoutChildren(this, widthSpec, heightSpec, mode,
                    absoluteViews, childWeight);
            setMeasuredDimension(
                    View.resolveSize(Math.max(extent[0], getSuggestedMinimumWidth()), widthSpec),
                    View.resolveSize(Math.max(extent[1], getSuggestedMinimumHeight()), heightSpec));
        }

        @Override
        protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
            int mode = orientationProp == LAYOUT_VERTICAL
                    ? LAYOUT_VERTICAL : LAYOUT_HORIZONTAL;
            layoutChildren(this, mode, gravityProp, absoluteViews, childGravity);
        }
    }

    @SuppressLint("ViewConstructor")
    static final class Frame extends FrameLayout {
        private final Map<View, Boolean> absoluteViews;
        private final Map<View, Integer> childGravity;

        Frame(Context context, Map<View, Boolean> absoluteViews,
              Map<View, Integer> childGravity) {
            super(context);
            this.absoluteViews = absoluteViews;
            this.childGravity = childGravity;
        }

        @Override
        protected FrameLayout.LayoutParams generateDefaultLayoutParams() {
            return new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT);
        }

        @Override
        protected void onMeasure(int widthSpec, int heightSpec) {
            int[] extent = measureLayoutChildren(this, widthSpec, heightSpec, LAYOUT_FRAME,
                    absoluteViews, java.util.Collections.emptyMap());
            setMeasuredDimension(
                    View.resolveSize(Math.max(extent[0], getSuggestedMinimumWidth()), widthSpec),
                    View.resolveSize(Math.max(extent[1], getSuggestedMinimumHeight()), heightSpec));
        }

        @Override
        protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
            layoutChildren(this, LAYOUT_FRAME, 0, absoluteViews, childGravity);
        }
    }

    @SuppressLint("ViewConstructor")
    static final class Relative extends RelativeLayout {
        private final Map<View, Boolean> absoluteViews;
        private final Map<View, Integer> childGravity;

        Relative(Context context, Map<View, Boolean> absoluteViews,
                 Map<View, Integer> childGravity) {
            super(context);
            this.absoluteViews = absoluteViews;
            this.childGravity = childGravity;
        }

        @Override
        protected void onMeasure(int widthSpec, int heightSpec) {
            int[] extent = measureLayoutChildren(this, widthSpec, heightSpec, LAYOUT_FRAME,
                    absoluteViews, java.util.Collections.emptyMap());
            setMeasuredDimension(
                    View.resolveSize(Math.max(extent[0], getSuggestedMinimumWidth()), widthSpec),
                    View.resolveSize(Math.max(extent[1], getSuggestedMinimumHeight()), heightSpec));
        }

        @Override
        protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
            layoutChildren(this, LAYOUT_FRAME, 0, absoluteViews, childGravity);
        }
    }

    @SuppressLint("ViewConstructor")
    static final class Table extends TableLayout {
        private final Map<View, Boolean> absoluteViews;
        private final Map<View, Integer> childGravity;

        Table(Context context, Map<View, Boolean> absoluteViews,
              Map<View, Integer> childGravity) {
            super(context);
            this.absoluteViews = absoluteViews;
            this.childGravity = childGravity;
        }

        @Override
        protected void onMeasure(int widthSpec, int heightSpec) {
            int[] extent = measureLayoutChildren(this, widthSpec, heightSpec, LAYOUT_VERTICAL,
                    absoluteViews, java.util.Collections.emptyMap());
            setMeasuredDimension(
                    View.resolveSize(Math.max(extent[0], getSuggestedMinimumWidth()), widthSpec),
                    View.resolveSize(Math.max(extent[1], getSuggestedMinimumHeight()), heightSpec));
        }

        @Override
        protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
            layoutChildren(this, LAYOUT_VERTICAL, 0, absoluteViews, childGravity);
        }
    }

    @SuppressLint("ViewConstructor")
    static final class Row extends TableRow {
        private final Map<View, Boolean> absoluteViews;
        private final Map<View, Integer> childGravity;

        Row(Context context, Map<View, Boolean> absoluteViews,
            Map<View, Integer> childGravity) {
            super(context);
            this.absoluteViews = absoluteViews;
            this.childGravity = childGravity;
        }

        @Override
        protected void onMeasure(int widthSpec, int heightSpec) {
            int[] extent = measureLayoutChildren(this, widthSpec, heightSpec, LAYOUT_HORIZONTAL,
                    absoluteViews, java.util.Collections.emptyMap());
            setMeasuredDimension(
                    View.resolveSize(Math.max(extent[0], getSuggestedMinimumWidth()), widthSpec),
                    View.resolveSize(Math.max(extent[1], getSuggestedMinimumHeight()), heightSpec));
        }

        @Override
        protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
            layoutChildren(this, LAYOUT_HORIZONTAL, 0, absoluteViews, childGravity);
        }
    }

    private static int[] measureLayoutChildren(ViewGroup group, int widthSpec, int heightSpec,
                                         int mode, Map<View, Boolean> absoluteViews,
                                         Map<View, Float> childWeight) {
        int parentWidth = View.MeasureSpec.getSize(widthSpec);
        int parentHeight = View.MeasureSpec.getSize(heightSpec);
        int contentWidth = Math.max(0,
                parentWidth - group.getPaddingLeft() - group.getPaddingRight());
        int contentHeight = Math.max(0,
                parentHeight - group.getPaddingTop() - group.getPaddingBottom());
        int maxWidth = 0;
        int maxHeight = 0;
        int totalWidth = 0;
        int totalHeight = 0;
        ArrayList<View> weighted = new ArrayList<>();
        float totalWeight = 0f;
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.MarginLayoutParams lp =
                    (ViewGroup.MarginLayoutParams) child.getLayoutParams();
            int horizontalMargin = lp.leftMargin + lp.rightMargin;
            int verticalMargin = lp.topMargin + lp.bottomMargin;
            boolean absolute = absoluteViews.containsKey(child)
                    && lp.width > 0 && lp.height > 0;
            int childWidth;
            int childHeight;
            if (absolute) {
                child.measure(View.MeasureSpec.makeMeasureSpec(
                                lp.width, View.MeasureSpec.EXACTLY),
                        View.MeasureSpec.makeMeasureSpec(
                                lp.height, View.MeasureSpec.EXACTLY));
                childWidth = lp.leftMargin + child.getMeasuredWidth() + lp.rightMargin;
                childHeight = lp.topMargin + child.getMeasuredHeight() + lp.bottomMargin;
                maxWidth = Math.max(maxWidth, childWidth);
                maxHeight = Math.max(maxHeight, childHeight);
                if (mode == LAYOUT_VERTICAL) totalHeight = Math.max(totalHeight, childHeight);
                if (mode == LAYOUT_HORIZONTAL) totalWidth = Math.max(totalWidth, childWidth);
            } else {
                child.measure(makeChildSpec(contentWidth, widthSpec, lp.width,
                                horizontalMargin),
                        makeChildSpec(contentHeight, heightSpec, lp.height,
                                verticalMargin));
                childWidth = child.getMeasuredWidth() + horizontalMargin;
                childHeight = child.getMeasuredHeight() + verticalMargin;
                maxWidth = Math.max(maxWidth, childWidth);
                maxHeight = Math.max(maxHeight, childHeight);
                if (mode == LAYOUT_VERTICAL) totalHeight += childHeight;
                else if (mode == LAYOUT_HORIZONTAL) totalWidth += childWidth;
                Float weight = childWeight.get(child);
                if (weight != null && weight > 0) {
                    weighted.add(child);
                    totalWeight += weight;
                }
            }
        }
        if ((mode == LAYOUT_VERTICAL || mode == LAYOUT_HORIZONTAL) && totalWeight > 0) {
            int available = mode == LAYOUT_VERTICAL ? contentHeight : contentWidth;
            int used = mode == LAYOUT_VERTICAL ? totalHeight : totalWidth;
            int extra = available - used;
            if (extra > 0) {
                for (View child : weighted) {
                    Float weight = childWeight.get(child);
                    if (weight == null || weight <= 0) continue;
                    int share = (int) (extra * weight / totalWeight);
                    int width = child.getMeasuredWidth();
                    int height = child.getMeasuredHeight();
                    if (mode == LAYOUT_VERTICAL) height += share;
                    else width += share;
                    child.measure(View.MeasureSpec.makeMeasureSpec(
                                    width, View.MeasureSpec.EXACTLY),
                            View.MeasureSpec.makeMeasureSpec(
                                    height, View.MeasureSpec.EXACTLY));
                }
                if (mode == LAYOUT_VERTICAL) totalHeight = available;
                else totalWidth = available;
            }
        }
        int extentWidth = mode == LAYOUT_HORIZONTAL ? totalWidth : maxWidth;
        int extentHeight = mode == LAYOUT_VERTICAL ? totalHeight : maxHeight;
        return new int[] {
                Math.max(extentWidth + group.getPaddingLeft() + group.getPaddingRight(), 0),
                Math.max(extentHeight + group.getPaddingTop() + group.getPaddingBottom(), 0)};
    }

    private static int makeChildSpec(int contentSize, int parentSpec, int childDimension,
                                     int margins) {
        int parentMode = View.MeasureSpec.getMode(parentSpec);
        int size = Math.max(0, contentSize - margins);
        if (childDimension >= 0) {
            int dimension = childDimension;
            if (dimension > 16384 && size > 0) dimension = size;
            return View.MeasureSpec.makeMeasureSpec(dimension, View.MeasureSpec.EXACTLY);
        }
        if (childDimension == ViewGroup.LayoutParams.MATCH_PARENT) {
            return View.MeasureSpec.makeMeasureSpec(size,
                    parentMode == View.MeasureSpec.UNSPECIFIED
                            ? View.MeasureSpec.UNSPECIFIED : View.MeasureSpec.EXACTLY);
        }
        return View.MeasureSpec.makeMeasureSpec(size,
                parentMode == View.MeasureSpec.UNSPECIFIED
                        ? View.MeasureSpec.UNSPECIFIED : View.MeasureSpec.AT_MOST);
    }

    private static void layoutChildren(ViewGroup group, int mode, int gravityProp,
                                       Map<View, Boolean> absoluteViews,
                                       Map<View, Integer> childGravity) {
        int groupWidth = group.getWidth();
        int groupHeight = group.getHeight();
        int contentWidth = Math.max(0,
                groupWidth - group.getPaddingLeft() - group.getPaddingRight());
        int contentHeight = Math.max(0,
                groupHeight - group.getPaddingTop() - group.getPaddingBottom());
        int usedHeight = 0;
        int usedWidth = 0;
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.MarginLayoutParams lp =
                    (ViewGroup.MarginLayoutParams) child.getLayoutParams();
            boolean absolute = absoluteViews.containsKey(child)
                    && lp.width > 0 && lp.height > 0;
            if (absolute) continue;
            usedHeight += child.getMeasuredHeight() + lp.topMargin + lp.bottomMargin;
            usedWidth += child.getMeasuredWidth() + lp.leftMargin + lp.rightMargin;
        }
        int x = group.getPaddingLeft();
        int y = group.getPaddingTop();
        if (mode == LAYOUT_VERTICAL) {
            int vertical = gravityProp & 0x70;
            if (vertical == 0x10) {
                y += Math.max(0, (contentHeight - usedHeight) / 2);
            } else if (vertical == 0x50) {
                y += Math.max(0, contentHeight - usedHeight);
            }
        } else if (mode == LAYOUT_HORIZONTAL) {
            int horizontal = gravityProp & 0x7;
            if (horizontal == 0x1) {
                x += Math.max(0, (contentWidth - usedWidth) / 2);
            } else if (horizontal == 0x5) {
                x += Math.max(0, contentWidth - usedWidth);
            }
        }
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.MarginLayoutParams lp =
                    (ViewGroup.MarginLayoutParams) child.getLayoutParams();
            int childWidth = child.getMeasuredWidth();
            int childHeight = child.getMeasuredHeight();
            int left;
            int top;
            boolean absolute = absoluteViews.containsKey(child)
                    && lp.width > 0 && lp.height > 0;
            if (absolute) {
                left = lp.leftMargin;
                top = lp.topMargin;
                x = Math.max(x, left + childWidth + lp.rightMargin);
                y = Math.max(y, top + childHeight + lp.bottomMargin);
            } else if (mode == LAYOUT_VERTICAL) {
                left = group.getPaddingLeft() + lp.leftMargin;
                if ((gravityProp & 0x1) != 0) {
                    left = Math.max(group.getPaddingLeft(),
                            group.getPaddingLeft() + (contentWidth - childWidth) / 2);
                }
                top = y + lp.topMargin;
                y = top + childHeight + lp.bottomMargin;
            } else if (mode == LAYOUT_HORIZONTAL) {
                top = group.getPaddingTop() + lp.topMargin;
                if ((gravityProp & 0x10) != 0) {
                    top = Math.max(group.getPaddingTop(),
                            group.getPaddingTop() + (contentHeight - childHeight) / 2);
                }
                left = x + lp.leftMargin;
                x = left + childWidth + lp.rightMargin;
            } else {
                Integer gravityValue = childGravity.get(child);
                int gravity = gravityValue != null ? gravityValue : 0;
                left = group.getPaddingLeft() + lp.leftMargin;
                top = group.getPaddingTop() + lp.topMargin;
                int horizontal = gravity & 0x7;
                if (horizontal == 5) {
                    left = groupWidth - group.getPaddingRight()
                            - lp.rightMargin - childWidth;
                } else if (horizontal == 1) {
                    left = group.getPaddingLeft() + (contentWidth - childWidth) / 2;
                }
                int vertical = gravity & 0x70;
                if (vertical == 0x50) {
                    top = groupHeight - group.getPaddingBottom()
                            - lp.bottomMargin - childHeight;
                } else if (vertical == 0x10) {
                    top = group.getPaddingTop() + (contentHeight - childHeight) / 2;
                }
            }
            child.layout(left, top, left + childWidth, top + childHeight);
        }
    }

    private UiBridgeHostLayouts() {
    }
}
