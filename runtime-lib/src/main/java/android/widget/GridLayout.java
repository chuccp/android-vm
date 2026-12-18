package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;
/**
 * Guest 侧 android.widget.GridLayout（lib owner）。
 *
 * <p>此前直接复用 {@link LinearLayout} 的线性摆放：组件实验室 SDK 卡片里的
 * 2×2 网格（{@code layout_width="0dp" + layout_columnWeight="1"}）四个单元格
 * 全被量成 0 宽（实测节点 bounds=[0,0][0,284]），"网格 A/B/C/D" 在桥接侧
 * 完全不显示。这里按 columnCount 做真正的行列摆放：0dp 宽的子项按列宽铺满
 * （AOSP 里由 layout_columnWeight 分配），行高取该行子项的最大高度。
 */
public class GridLayout extends LinearLayout {

    public GridLayout(Context context) {
        super(context);
    }

    public GridLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public GridLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public GridLayout(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private int mColumnCount = 1;
    private int mRowCount = 1;
    private int mOrientation = HORIZONTAL;

    /** onMeasure 算出的列宽与各行行高，onLayout 直接复用。 */
    private int mColumnWidth;
    private int[] mRowHeights = new int[0];

    public void setColumnCount(int columnCount) {
        if (columnCount > 0) mColumnCount = columnCount;
        requestLayout();
        android.content.VmContext.requestLayout(this);
    }

    public int getColumnCount() {
        return mColumnCount;
    }

    public void setRowCount(int rowCount) {
        if (rowCount > 0) mRowCount = rowCount;
        requestLayout();
    }

    public int getRowCount() {
        return mRowCount;
    }

    public void setOrientation(int orientation) {
        mOrientation = orientation;
        requestLayout();
        android.content.VmContext.requestLayout(this);
    }

    public int getOrientation() {
        return mOrientation;
    }

    public void setUseDefaultMargins(boolean useDefaultMargins) {
    }

    public void setAlignmentMode(int alignmentMode) {
    }

    public void setColumnOrderPreserved(boolean columnOrderPreserved) {
    }

    public void setRowOrderPreserved(boolean rowOrderPreserved) {
    }

    private static int horizontalMargin(View child) {
        ViewGroup.LayoutParams lp = child.getLayoutParams();
        if (lp instanceof ViewGroup.MarginLayoutParams) {
            ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
            return mlp.leftMargin + mlp.rightMargin;
        }
        return 0;
    }

    private static int verticalMargin(View child) {
        ViewGroup.LayoutParams lp = child.getLayoutParams();
        if (lp instanceof ViewGroup.MarginLayoutParams) {
            ViewGroup.MarginLayoutParams mlp = (ViewGroup.MarginLayoutParams) lp;
            return mlp.topMargin + mlp.bottomMargin;
        }
        return 0;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int columns = Math.max(1, mColumnCount);
        final int padH = getPaddingLeft() + getPaddingRight();
        final int padV = getPaddingTop() + getPaddingBottom();
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int available = widthMode == MeasureSpec.UNSPECIFIED
                ? 0 : Math.max(0, widthSize - padH);
        final int columnWidth = columns > 0 ? available / columns : available;
        mColumnWidth = columnWidth;

        final int count = getChildCount();
        final int rows = Math.max(1, (count + columns - 1) / columns);
        int[] rowHeights = new int[rows];

        int index = 0;
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            final ViewGroup.LayoutParams lp = child.getLayoutParams();
            final int lpWidth = lp != null ? lp.width : ViewGroup.LayoutParams.WRAP_CONTENT;
            final int lpHeight = lp != null ? lp.height : ViewGroup.LayoutParams.WRAP_CONTENT;

            final int cellWidth = Math.max(0, columnWidth - horizontalMargin(child));
            final int childWidthSpec;
            if (lpWidth == 0 || lpWidth == ViewGroup.LayoutParams.MATCH_PARENT) {
                // 0dp + layout_columnWeight / match_parent：铺满整列。
                childWidthSpec = MeasureSpec.makeMeasureSpec(cellWidth, MeasureSpec.EXACTLY);
            } else if (lpWidth > 0) {
                childWidthSpec = MeasureSpec.makeMeasureSpec(lpWidth, MeasureSpec.EXACTLY);
            } else {
                childWidthSpec = MeasureSpec.makeMeasureSpec(cellWidth, MeasureSpec.AT_MOST);
            }

            final int childHeightSpec;
            if (lpHeight > 0) {
                childHeightSpec = MeasureSpec.makeMeasureSpec(lpHeight, MeasureSpec.EXACTLY);
            } else {
                childHeightSpec = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            }
            child.measure(childWidthSpec, childHeightSpec);

            final int row = index / columns;
            final int childHeight = child.getMeasuredHeight() + verticalMargin(child);
            if (row < rowHeights.length && childHeight > rowHeights[row]) {
                rowHeights[row] = childHeight;
            }
            index++;
        }

        int totalHeight = 0;
        for (int row = 0; row < rowHeights.length; row++) totalHeight += rowHeights[row];
        mRowHeights = rowHeights;

        int width = available + padH;
        if (widthMode == MeasureSpec.EXACTLY) width = widthSize;
        else if (widthMode == MeasureSpec.AT_MOST) width = Math.min(width, widthSize);

        int height = totalHeight + padV;
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        if (heightMode == MeasureSpec.EXACTLY) height = heightSize;
        else if (heightMode == MeasureSpec.AT_MOST) height = Math.min(height, heightSize);

        setMeasuredDimension(Math.max(0, width), Math.max(0, height));
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        final int columns = Math.max(1, mColumnCount);
        final int padLeft = getPaddingLeft();
        final int padTop = getPaddingTop();
        final int columnWidth = mColumnWidth > 0
                ? mColumnWidth
                : Math.max(0, (right - left - getPaddingLeft() - getPaddingRight()) / columns);
        final int count = getChildCount();

        int index = 0;
        int y = padTop;
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            final int row = index / columns;
            final int column = index % columns;
            int marginLeft = 0;
            int marginTop = 0;
            ViewGroup.LayoutParams lp = child.getLayoutParams();
            if (lp instanceof ViewGroup.MarginLayoutParams) {
                marginLeft = ((ViewGroup.MarginLayoutParams) lp).leftMargin;
                marginTop = ((ViewGroup.MarginLayoutParams) lp).topMargin;
            }
            final int childLeft = padLeft + column * columnWidth + marginLeft;
            final int childTop = y + marginTop;
            child.layout(childLeft, childTop,
                    childLeft + child.getMeasuredWidth(),
                    childTop + child.getMeasuredHeight());
            index++;
            if (index % columns == 0) {
                y += row < mRowHeights.length ? mRowHeights[row] : 0;
            }
        }
    }

    public class Alignment {


        public Alignment() {
        }
    }

    public class LayoutParams extends android.view.ViewGroup.MarginLayoutParams {

        public android.widget.GridLayout.Spec columnSpec = null;
        public android.widget.GridLayout.Spec rowSpec = null;

        public LayoutParams(android.widget.GridLayout.Spec a0, android.widget.GridLayout.Spec a1) {
        }

        public LayoutParams() {
        }

        public LayoutParams(android.view.ViewGroup.LayoutParams a0) {
        }

        public LayoutParams(android.view.ViewGroup.MarginLayoutParams a0) {
        }

        public LayoutParams(android.widget.GridLayout.LayoutParams a0) {
        }

        public LayoutParams(android.content.Context a0, android.util.AttributeSet a1) {
        }

        public void setGravity(int a0) {
        }

        public void setBaseAttributes(android.content.res.TypedArray a0, int a1, int a2) {
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }
    }

    public class Spec {


        public Spec() {
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }
    }
}
