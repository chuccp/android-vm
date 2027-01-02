package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest 侧 android.widget.TableLayout（lib owner）。
 *
 * <p>AOSP TableLayout 的列测量与 TableRow 协作：每个 TableRow 子项按表格内容宽度
 * 精确测量；android:stretchColumns 指定的列在 TableRow 内吃掉剩余宽度。此前
 * 直接复用 LinearLayout 的垂直语义，TableRow 内 layout_width=0dp 的单元格被量成
 * 0 宽，导致文字/标签列整体消失，只剩左右图标。
 */
public class TableLayout extends LinearLayout {

    /** 位图形式保存 android:stretchColumns 指定的列（列号 0..30）。 */
    public int mStretchColumnMask = 0;

    public TableLayout(Context context) {
        super(context);
        setOrientation(VERTICAL);
    }

    public TableLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
        setOrientation(VERTICAL);
    }

    public TableLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        setOrientation(VERTICAL);
    }

    public TableLayout(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setOrientation(VERTICAL);
    }

    public void setStretchAllColumns(boolean stretchAll) {
        if (stretchAll) mStretchColumnMask = 0x7fffffff;
        else mStretchColumnMask = 0;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();
        int maxWidth = 0;
        int totalHeight = 0;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            ViewGroup.LayoutParams lp = child.getLayoutParams();
            int ml = 0, mt = 0, mr = 0, mb = 0;
            if (lp instanceof ViewGroup.MarginLayoutParams) {
                ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
                ml = mlp.leftMargin; mt = mlp.topMargin;
                mr = mlp.rightMargin; mb = mlp.bottomMargin;
            }
            final int cw = lp != null ? lp.width : ViewGroup.LayoutParams.WRAP_CONTENT;
            final int ch = lp != null ? lp.height : ViewGroup.LayoutParams.WRAP_CONTENT;
            int childWidthSpec;
            if (child instanceof TableRow && widthMode != MeasureSpec.UNSPECIFIED) {
                childWidthSpec = MeasureSpec.makeMeasureSpec(
                        Math.max(0, widthSize - padH - ml - mr), MeasureSpec.EXACTLY);
            } else {
                childWidthSpec = ViewGroup.getChildMeasureSpec(
                        widthMeasureSpec, padH + ml + mr, cw);
            }
            final int childHeightSpec = ViewGroup.getChildMeasureSpec(
                    heightMeasureSpec, padV + mt + mb, ch);
            child.measure(childWidthSpec, childHeightSpec);
            maxWidth = Math.max(maxWidth, child.getMeasuredWidth() + ml + mr);
            totalHeight += child.getMeasuredHeight() + mt + mb;
        }
        setMeasuredDimension(
                View.resolveSize(Math.max(maxWidth + padH, getSuggestedMinimumWidth()),
                        widthMeasureSpec),
                View.resolveSize(Math.max(totalHeight + padV, getSuggestedMinimumHeight()),
                        heightMeasureSpec));
    }

    public class LayoutParams extends android.widget.LinearLayout.LayoutParams {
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
