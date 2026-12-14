package android.widget;

import android.content.Context;
import android.util.AttributeSet;

import java.util.HashSet;
import java.util.Set;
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
    private final Set<Integer> expandedGroups = new HashSet<>();

    /** AOSP 同形：可展开列表适配器（描述符必须是 ExpandableListAdapter）。 */
    public <T extends ExpandableListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        rebuildRows();
    }

    public ExpandableListAdapter getExpandableListAdapter() {
        return mAdapter;
    }

    /**
     * 逐组、逐子项生成真实行视图并纵向堆叠。
     *
     * <p>此前该控件只是空壳：适配器行从不物化，260dp 区域恒为空白，页面滚动到
     * 这一段就只剩一块空卡片（表现为"滚到底内容消失"）。AOSP 里组行始终显示，
     * 子行按展开态出现。
     */
    private void rebuildRows() {
        removeAllViews();
        if (mAdapter == null) return;
        final int groups = mAdapter.getGroupCount();
        for (int g = 0; g < groups; g++) {
            android.view.View groupView =
                    mAdapter.getGroupView(g, isGroupExpanded(g), null, this);
            if (groupView != null) addView(groupView);
            if (!isGroupExpanded(g)) continue;
            final int children = mAdapter.getChildrenCount(g);
            for (int c = 0; c < children; c++) {
                android.view.View childView = mAdapter.getChildView(
                        g, c, c == children - 1, null, this);
                if (childView != null) addView(childView);
            }
        }
        requestLayout();
        invalidate();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        int total = 0;
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            int childWidthSpec = MeasureSpec.makeMeasureSpec(
                    widthMode == MeasureSpec.UNSPECIFIED ? 0 : widthSize,
                    MeasureSpec.AT_MOST);
            child.measure(childWidthSpec, MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
            total += child.getMeasuredHeight();
        }
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        int height = heightMode == MeasureSpec.UNSPECIFIED
                ? total : Math.min(total, MeasureSpec.getSize(heightMeasureSpec));
        setMeasuredDimension(widthSize, height);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int y = 0;
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            child.layout(0, y, child.getMeasuredWidth(), y + child.getMeasuredHeight());
            y += child.getMeasuredHeight();
        }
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
        if (!expandedGroups.remove(groupPos)) return false;
        rebuildRows();
        return true;
    }

    public boolean expandGroup(int groupPos) {
        if (!expandedGroups.add(groupPos)) return false;
        rebuildRows();
        return true;
    }

    public boolean isGroupExpanded(int groupPosition) {
        return expandedGroups.contains(groupPosition);
    }

    public int getFlatPositionForConnector(int flatListPosition) {
        return flatListPosition;
    }
}
