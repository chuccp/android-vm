package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.ExpandableListView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ExpandableListView extends FrameLayout {

    public ExpandableListView(Context context) {
        super(context);
    }

    public ExpandableListView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ExpandableListView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ExpandableListView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private ExpandableListAdapter mAdapter;

    /** AOSP 同形：可展开列表适配器（描述符必须是 ExpandableListAdapter）。 */
    public <T extends ExpandableListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
    }

    public ExpandableListAdapter getExpandableListAdapter() {
        return mAdapter;
    }

    public void setOnChildClickListener(Object listener) {
    }

    public void setOnGroupClickListener(Object listener) {
    }

    public void setOnGroupCollapseListener(Object listener) {
    }

    public void setOnGroupExpandListener(Object listener) {
    }

    public boolean collapseGroup(int groupPos) {
        return false;
    }

    public boolean expandGroup(int groupPos) {
        return false;
    }

    public boolean isGroupExpanded(int groupPosition) {
        return false;
    }

    public int getFlatPositionForConnector(int flatListPosition) {
        return flatListPosition;
    }
}
