package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.ListView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ListView extends AdapterView<ListAdapter> {

    public ListView(Context context) {
        super(context);
    }

    public ListView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private android.widget.ListAdapter mAdapter;

    /** AOSP 同形：数据适配器。 */
    public <T extends android.widget.ListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        rebuildItemViews();
    }

    /** AOSP 同形：适配器就位后逐条生成子视图并纵向堆叠（否则列表区恒空白）。 */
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
        int height = MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED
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
}
