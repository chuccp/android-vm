package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.GridView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class GridView extends AdapterView<ListAdapter> {

    public GridView(Context context) {
        super(context);
    }

    public GridView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public GridView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public GridView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private android.widget.ListAdapter mAdapter;

    /** AOSP 同形：数据适配器。 */
    public <T extends android.widget.ListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        rebuildItemViews();
    }

    /** AOSP 同形：适配器就位后逐条生成子视图并按列数排布（否则网格区恒空白）。 */
    private void rebuildItemViews() {
        removeAllViews();
        if (mAdapter == null) return;
        final int count = mAdapter.getCount();
        for (int i = 0; i < count; i++) {
            android.view.View child = mAdapter.getView(i, null, this);
            if (child != null) addView(child);
        }
        requestLayout();
        invalidate();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int columns = Math.max(1, mNumColumns);
        final int available = widthMode == MeasureSpec.UNSPECIFIED ? 0 : widthSize;
        final int cellWidth = columns == 0 ? available : available / columns;
        int rows = 0;
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            android.view.ViewGroup.LayoutParams lp = child.getLayoutParams();
            final int cw = lp != null ? lp.width
                    : android.view.ViewGroup.LayoutParams.MATCH_PARENT;
            final int ch = lp != null ? lp.height
                    : android.view.ViewGroup.LayoutParams.WRAP_CONTENT;
            final int childWidthSpec;
            if (cw == android.view.ViewGroup.LayoutParams.MATCH_PARENT) {
                childWidthSpec = MeasureSpec.makeMeasureSpec(cellWidth, MeasureSpec.EXACTLY);
            } else if (cw > 0) {
                childWidthSpec = MeasureSpec.makeMeasureSpec(cw, MeasureSpec.EXACTLY);
            } else {
                childWidthSpec = MeasureSpec.makeMeasureSpec(cellWidth, MeasureSpec.AT_MOST);
            }
            final int childHeightSpec;
            if (ch > 0) {
                childHeightSpec = MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY);
            } else if (ch == android.view.ViewGroup.LayoutParams.MATCH_PARENT) {
                childHeightSpec = MeasureSpec.makeMeasureSpec(
                        MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED
                                ? 0 : MeasureSpec.getSize(heightMeasureSpec),
                        MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED
                                ? MeasureSpec.UNSPECIFIED : MeasureSpec.AT_MOST);
            } else {
                childHeightSpec = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            }
            child.measure(childWidthSpec, childHeightSpec);
            if (i % columns == 0) rows++;
        }
        int height = MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED
                ? rows * Math.max(1, getChildHeight(0)) : MeasureSpec.getSize(heightMeasureSpec);
        setMeasuredDimension(widthSize, height);
    }

    private int getChildHeight(int index) {
        android.view.View child = getChildAt(index);
        return child == null ? 0 : child.getMeasuredHeight();
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        final int columns = Math.max(1, mNumColumns);
        final int width = r - l;
        final int cellWidth = columns == 0 ? width : width / columns;
        int rowHeight = 0;
        int column = 0;
        int y = 0;
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            if (column == 0) rowHeight = child.getMeasuredHeight();
            int left = column * cellWidth;
            child.layout(left, y, left + cellWidth, y + child.getMeasuredHeight());
            rowHeight = Math.max(rowHeight, child.getMeasuredHeight());
            column++;
            if (column >= columns) {
                column = 0;
                y += rowHeight;
            }
        }
    }
    

    public android.widget.ListAdapter getAdapter() {
        return mAdapter;
    }

    public void setSelection(int position) {
    }

    public int getFirstVisiblePosition() {
        return 0;
    }

    public int getLastVisiblePosition() {
        return 0;
    }

    public void smoothScrollToPosition(int position) {
    }

    public void setOnItemClickListener(OnItemClickListener listener) {
        super.setOnItemClickListener(listener);
    }

    // ---- 列配置面（直跑线会直接调用 setNumColumns 等）----

    private int mNumColumns = 1;
    private int mHorizontalSpacing;
    private int mVerticalSpacing;
    private int mStretchMode;
    private int mColumnWidth = -1;
    private int mGravity;

    public void setNumColumns(int numColumns) {
        mNumColumns = numColumns;
    }

    public int getNumColumns() {
        return mNumColumns;
    }

    public void setHorizontalSpacing(int horizontalSpacing) {
        mHorizontalSpacing = horizontalSpacing;
    }

    public int getHorizontalSpacing() {
        return mHorizontalSpacing;
    }

    public void setVerticalSpacing(int verticalSpacing) {
        mVerticalSpacing = verticalSpacing;
    }

    public int getVerticalSpacing() {
        return mVerticalSpacing;
    }

    public void setStretchMode(int stretchMode) {
        mStretchMode = stretchMode;
    }

    public int getStretchMode() {
        return mStretchMode;
    }

    public void setColumnWidth(int columnWidth) {
        mColumnWidth = columnWidth;
    }

    public int getColumnWidth() {
        return mColumnWidth;
    }

    public void setGravity(int gravity) {
        mGravity = gravity;
    }

    public int getGravity() {
        return mGravity;
    }

    private LegacyDragScroller mDrag;

    private LegacyDragScroller drag() {
        if (mDrag == null) mDrag = new LegacyDragScroller(this, false);
        return mDrag;
    }

    @Override
    public boolean onInterceptTouchEvent(android.view.MotionEvent ev) {
        return drag().onInterceptTouchEvent(ev);
    }

    @Override
    public boolean onTouchEvent(android.view.MotionEvent ev) {
        return drag().onTouchEvent(ev);
    }

    @Override
    public void computeScroll() {
        if (mDrag != null) mDrag.computeScroll();
    }
}
