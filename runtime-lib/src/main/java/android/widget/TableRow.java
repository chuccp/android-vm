package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.TableRow（lib owner）。
 *
 * <p>AOSP TableRow 是横向 LinearLayout，并配合 TableLayout 的
 * android:stretchColumns 把指定列拉到剩余宽度。这里补齐该测量口径：固定列
 * 先按内容测量，stretched 列（layout_width=0dp）使用剩余宽度 EXACTLY 重测。
 */
public class TableRow extends LinearLayout {

    public TableRow(Context context) {
        super(context);
    }

    public TableRow(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TableRow(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TableRow(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    void setColumnCollapsed(int columnIndex, boolean collapsed) {
        if (columnIndex < 0 || columnIndex >= getChildCount()) return;
        View child = getChildAt(columnIndex);
        if (child != null) child.setVisibility(collapsed ? GONE : VISIBLE);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        if (getOrientation() != HORIZONTAL) {
            super.onMeasure(widthMeasureSpec, heightMeasureSpec);
            return;
        }
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();
        int stretchMask = 0;
        if (getParent() instanceof TableLayout) {
            stretchMask = ((TableLayout) getParent()).mStretchColumnMask;
        }
        final int count = getChildCount();
        boolean[] stretch = new boolean[count];
        int stretchCount = 0;
        int fixedUsed = 0;
        int maxHeight = 0;
        // 第一遍：固定列按内容/指定宽度测量；stretched 列先用 UNSPECIFIED 探高。
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            ViewGroup.LayoutParams lp = child.getLayoutParams();
            int cw = lp != null ? lp.width : ViewGroup.LayoutParams.WRAP_CONTENT;
            int ch = lp != null ? lp.height : ViewGroup.LayoutParams.WRAP_CONTENT;
            int ml = 0, mt = 0, mr = 0, mb = 0;
            if (lp instanceof ViewGroup.MarginLayoutParams) {
                ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
                ml = mlp.leftMargin; mt = mlp.topMargin;
                mr = mlp.rightMargin; mb = mlp.bottomMargin;
            }
            final boolean isStretch = i < 31 && (stretchMask & (1 << i)) != 0;
            if (isStretch) {
                stretch[i] = true;
                stretchCount++;
                final int probeWidth = widthMode == MeasureSpec.UNSPECIFIED
                        ? MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED)
                        : MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
                final int heightSpec = ViewGroup.getChildMeasureSpec(
                        heightMeasureSpec, padV + mt + mb, ch);
                child.measure(probeWidth, heightSpec);
            } else {
                final int childWidthSpec = ViewGroup.getChildMeasureSpec(
                        widthMeasureSpec, padH + ml + mr + fixedUsed, cw);
                final int childHeightSpec = ViewGroup.getChildMeasureSpec(
                        heightMeasureSpec, padV + mt + mb, ch);
                child.measure(childWidthSpec, childHeightSpec);
                fixedUsed += child.getMeasuredWidth() + ml + mr;
                maxHeight = Math.max(maxHeight, child.getMeasuredHeight() + mt + mb);
            }
        }
        // 第二遍：stretched 列分配 TableRow 内容区的剩余宽度。
        int remaining = 0;
        if (widthMode != MeasureSpec.UNSPECIFIED && stretchCount > 0) {
            remaining = Math.max(0, widthSize - padH - fixedUsed);
            final int share = remaining / stretchCount;
            int idx = 0;
            for (int i = 0; i < count; i++) {
                if (!stretch[i]) continue;
                View child = getChildAt(i);
                ViewGroup.LayoutParams lp = child.getLayoutParams();
                int ch = lp != null ? lp.height : ViewGroup.LayoutParams.WRAP_CONTENT;
                int ml = 0, mt = 0, mr = 0, mb = 0;
                if (lp instanceof ViewGroup.MarginLayoutParams) {
                    ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
                    ml = mlp.leftMargin; mt = mlp.topMargin;
                    mr = mlp.rightMargin; mb = mlp.bottomMargin;
                }
                final int shareWithMargins = idx == stretchCount - 1
                        ? remaining - share * (stretchCount - 1)
                        : share;
                final int childW = Math.max(0, shareWithMargins - ml - mr);
                final int childHeightSpec = ViewGroup.getChildMeasureSpec(
                        heightMeasureSpec, padV + mt + mb, ch);
                child.measure(MeasureSpec.makeMeasureSpec(childW, MeasureSpec.EXACTLY),
                        childHeightSpec);
                maxHeight = Math.max(maxHeight, child.getMeasuredHeight() + mt + mb);
                idx++;
            }
        }
        final int totalWidth = padH + fixedUsed + remaining;
        setMeasuredDimension(
                View.resolveSize(Math.max(totalWidth,
                        widthMode == MeasureSpec.UNSPECIFIED ? 0 : widthSize),
                        widthMeasureSpec),
                View.resolveSize(Math.max(maxHeight + padV, getSuggestedMinimumHeight()),
                        heightMeasureSpec));
    }

    public class LayoutParams extends android.widget.LinearLayout.LayoutParams {
        public int column = 0;
        public int span = 0;
        LayoutParams(android.content.Context a0, android.util.AttributeSet a1) {
            super((android.view.ViewGroup.LayoutParams) null);
        }
        LayoutParams(int a0, int a1) {
            super((android.view.ViewGroup.LayoutParams) null);
        }
        LayoutParams(int a0, int a1, float a2) {
            super((android.view.ViewGroup.LayoutParams) null);
        }
        LayoutParams() {
            super((android.view.ViewGroup.LayoutParams) null);
        }
        LayoutParams(int a0) {
            super((android.view.ViewGroup.LayoutParams) null);
        }
        LayoutParams(android.view.ViewGroup.LayoutParams a0) {
            super(a0);
        }
        LayoutParams(android.view.ViewGroup.MarginLayoutParams a0) {
            super((android.view.ViewGroup.LayoutParams) null);
        }
        public void setBaseAttributes(android.content.res.TypedArray a0, int a1, int a2) {
        }
    }
}
