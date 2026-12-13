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
