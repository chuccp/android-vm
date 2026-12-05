package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewGroup;

/**
 * Guest GridLayout with deterministic row-major placement. Host materialization
 * uses the platform GridLayout while guest geometry remains the layout source.
 */
public class GridLayout extends ViewGroup {
    public static final int HORIZONTAL = 0;
    public static final int VERTICAL = 1;
    public static final int UNDEFINED = Integer.MIN_VALUE;
    public static final int ALIGN_BOUNDS = 0;
    public static final int ALIGN_MARGINS = 1;

    public abstract static class Alignment {
        Alignment() {
        }
    }

    private static final class NamedAlignment extends Alignment {
    }

    public static final Alignment BASELINE = new NamedAlignment();
    public static final Alignment BOTTOM = new NamedAlignment();
    public static final Alignment CENTER = new NamedAlignment();
    public static final Alignment END = new NamedAlignment();
    public static final Alignment FILL = new NamedAlignment();
    public static final Alignment LEFT = new NamedAlignment();
    public static final Alignment RIGHT = new NamedAlignment();
    public static final Alignment START = new NamedAlignment();
    public static final Alignment TOP = new NamedAlignment();

    public static class Spec {
        final int start;
        final int size;
        final int end;
        final Alignment alignment;
        final float weight;

        private Spec(int start, int size, int end, Alignment alignment, float weight) {
            this.start = start;
            this.size = size;
            this.end = end;
            this.alignment = alignment;
            this.weight = weight;
        }
    }

    private int columnCount = UNDEFINED;
    private int rowCount = UNDEFINED;
    private int orientation = HORIZONTAL;
    private int alignmentMode = ALIGN_BOUNDS;
    private boolean useDefaultMargins;
    private boolean columnOrderPreserved = true;
    private boolean rowOrderPreserved = true;

    public GridLayout(Context context) {
        super(context);
    }

    public GridLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public GridLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public GridLayout(Context context, AttributeSet attrs, int defStyleAttr,
                      int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }

    public static Spec spec(int start) {
        return spec(start, 1, 1, FILL, 0f);
    }

    public static Spec spec(int start, float weight) {
        return spec(start, 1, 1, FILL, weight);
    }

    public static Spec spec(int start, int size) {
        return spec(start, size, 1, FILL, 0f);
    }

    public static Spec spec(int start, int size, float weight) {
        return spec(start, size, 1, FILL, weight);
    }

    public static Spec spec(int start, Alignment alignment) {
        return spec(start, 1, 1, alignment, 0f);
    }

    public static Spec spec(int start, int size, Alignment alignment) {
        return spec(start, size, 1, alignment, 0f);
    }

    public static Spec spec(int start, Alignment alignment, float weight) {
        return spec(start, 1, 1, alignment, weight);
    }

    public static Spec spec(int start, int size, Alignment alignment, float weight) {
        return spec(start, size, 1, alignment, weight);
    }

    private static Spec spec(int start, int size, int end, Alignment alignment,
                             float weight) {
        return new Spec(start == UNDEFINED ? 0 : start, size, end,
                alignment == null ? FILL : alignment, weight);
    }

    public void setColumnCount(int value) {
        columnCount = value;
        requestLayout();
    }

    public int getColumnCount() {
        return columnCount;
    }

    public void setRowCount(int value) {
        rowCount = value;
        requestLayout();
    }

    public int getRowCount() {
        return rowCount == UNDEFINED
                ? (columnCount == UNDEFINED ? 0 : (getChildCount() + columnCount - 1) / columnCount)
                : rowCount;
    }

    public void setOrientation(int value) {
        orientation = value;
        requestLayout();
    }

    public int getOrientation() {
        return orientation;
    }

    public void setAlignmentMode(int value) {
        alignmentMode = value;
        requestLayout();
    }

    public int getAlignmentMode() {
        return alignmentMode;
    }

    public void setUseDefaultMargins(boolean value) {
        useDefaultMargins = value;
        requestLayout();
    }

    public boolean getUseDefaultMargins() {
        return useDefaultMargins;
    }

    public void setColumnOrderPreserved(boolean value) {
        columnOrderPreserved = value;
    }

    public boolean isColumnOrderPreserved() {
        return columnOrderPreserved;
    }

    public void setRowOrderPreserved(boolean value) {
        rowOrderPreserved = value;
    }

    public boolean isRowOrderPreserved() {
        return rowOrderPreserved;
    }

    @Override
    protected LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
    }

    @Override
    public LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    @Override
    protected LayoutParams generateLayoutParams(ViewGroup.LayoutParams params) {
        return new LayoutParams(params);
    }

    @Override
    protected boolean checkLayoutParams(ViewGroup.LayoutParams params) {
        return params instanceof LayoutParams;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int columns = columnCount == UNDEFINED ? 2 : Math.max(1, columnCount);
        int rows = rowCount == UNDEFINED
                ? Math.max(1, (getChildCount() + columns - 1) / columns)
                : Math.max(1, rowCount);
        int[] columnWidths = new int[columns];
        int[] rowHeights = new int[rows];
        int paddingH = getPaddingLeft() + getPaddingRight();
        int paddingV = getPaddingTop() + getPaddingBottom();
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == View.GONE) continue;
            measureChild(child, widthMeasureSpec, heightMeasureSpec);
            int column = i % columns;
            int row = i / columns;
            columnWidths[column] = Math.max(columnWidths[column], child.getMeasuredWidth());
            rowHeights[row] = Math.max(rowHeights[row], child.getMeasuredHeight());
        }
        int width = paddingH;
        int height = paddingV;
        for (int value : columnWidths) width += value;
        for (int value : rowHeights) height += value;
        setMeasuredDimension(resolveSize(width, widthMeasureSpec),
                resolveSize(height, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        int columns = columnCount == UNDEFINED ? 2 : Math.max(1, columnCount);
        int[] columnWidths = new int[columns];
        int[] rowHeights = new int[Math.max(1, getChildCount())];
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == View.GONE) continue;
            int column = i % columns;
            int row = i / columns;
            columnWidths[column] = Math.max(columnWidths[column], child.getMeasuredWidth());
            rowHeights[row] = Math.max(rowHeights[row], child.getMeasuredHeight());
        }
        int[] rowTops = new int[rowHeights.length];
        int y = getPaddingTop();
        for (int row = 0; row < rowHeights.length; row++) {
            rowTops[row] = y;
            y += rowHeights[row];
        }
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == View.GONE) continue;
            int column = i % columns;
            int row = i / columns;
            int x = getPaddingLeft();
            for (int c = 0; c < column; c++) x += columnWidths[c];
            child.layout(x, rowTops[row], x + child.getMeasuredWidth(),
                    rowTops[row] + child.getMeasuredHeight());
        }
    }

    public static class LayoutParams extends ViewGroup.MarginLayoutParams {
        public Spec columnSpec;
        public Spec rowSpec;
        private int gravity;

        public LayoutParams() {
            this(WRAP_CONTENT, WRAP_CONTENT);
        }

        public LayoutParams(int width, int height) {
            super(width, height);
            columnSpec = spec(UNDEFINED);
            rowSpec = spec(UNDEFINED);
        }

        public LayoutParams(Context context, AttributeSet attrs) {
            super(context, attrs);
            columnSpec = spec(UNDEFINED);
            rowSpec = spec(UNDEFINED);
        }

        public LayoutParams(ViewGroup.LayoutParams source) {
            super(source);
            columnSpec = spec(UNDEFINED);
            rowSpec = spec(UNDEFINED);
        }

        public LayoutParams(ViewGroup.MarginLayoutParams source) {
            super(source);
            columnSpec = spec(UNDEFINED);
            rowSpec = spec(UNDEFINED);
        }

        public LayoutParams(LayoutParams source) {
            super(source);
            columnSpec = source.columnSpec;
            rowSpec = source.rowSpec;
            gravity = source.gravity;
        }

        public LayoutParams(Spec columnSpec, Spec rowSpec) {
            super(WRAP_CONTENT, WRAP_CONTENT);
            this.columnSpec = columnSpec;
            this.rowSpec = rowSpec;
        }

        public void setGravity(int value) {
            gravity = value;
        }
    }
}
