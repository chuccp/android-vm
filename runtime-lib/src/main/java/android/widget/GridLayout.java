package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.GridLayout（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link LinearLayout} 的既有语义，绘制仍由宿主按场景节点完成。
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

    public void setColumnCount(int columnCount) {
        mColumnCount = columnCount;
    }

    public int getColumnCount() {
        return mColumnCount;
    }

    public void setRowCount(int rowCount) {
        mRowCount = rowCount;
    }

    public int getRowCount() {
        return mRowCount;
    }

    public void setOrientation(int orientation) {
        mOrientation = orientation;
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
}
