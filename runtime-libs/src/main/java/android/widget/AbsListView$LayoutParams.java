package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.ViewGroup;

public class AbsListView$LayoutParams extends ViewGroup.LayoutParams {
    public int viewType;
    public AbsListView$LayoutParams(Context context, AttributeSet attrs) {
        this(0, 0);
    }
    public AbsListView$LayoutParams(int width, int height) {
        super(width, height);
    }
    public AbsListView$LayoutParams(int width, int height, int viewType) {
        super(width, height);
        this.viewType = viewType;
    }
    public AbsListView$LayoutParams(ViewGroup.LayoutParams source) {
        super(source);
        if (source instanceof AbsListView$LayoutParams) {
            viewType = ((AbsListView$LayoutParams) source).viewType;
        }
    }
}
