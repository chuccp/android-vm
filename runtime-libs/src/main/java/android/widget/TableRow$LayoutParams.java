package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

public class TableRow$LayoutParams extends LinearLayout.LayoutParams {
    public int column = -1;
    public int span = 1;

    public TableRow$LayoutParams() { super(0, 0); }
    public TableRow$LayoutParams(int column) {
        super(0, 0);
        this.column = column;
    }
    public TableRow$LayoutParams(Context context, AttributeSet attrs) {
        this(0, 0);
    }
    public TableRow$LayoutParams(int width, int height) {
        super(width, height);
    }
    public TableRow$LayoutParams(int width, int height, float weight) {
        super(width, height, weight);
    }
    public TableRow$LayoutParams(ViewGroup.LayoutParams source) {
        super(source);
        copyFromTableRow(source);
    }
    public TableRow$LayoutParams(ViewGroup.MarginLayoutParams source) {
        super(source);
        copyFromTableRow(source);
    }
    private void copyFromTableRow(Object source) {
        if (source instanceof TableRow$LayoutParams) {
            TableRow$LayoutParams params = (TableRow$LayoutParams) source;
            column = params.column;
            span = params.span;
        }
    }
}
