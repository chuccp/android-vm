package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.Spinner（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class Spinner extends AdapterView<SpinnerAdapter> {

    public Spinner(Context context) {
        super(context);
    }

    public Spinner(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public Spinner(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public Spinner(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private android.widget.SpinnerAdapter mAdapter;

    public <T extends android.widget.SpinnerAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
        // AOSP 同形：Spinner 只显示当前选中项，没有条目视图就只剩空白。
        removeAllViews();
        if (adapter != null && adapter.getCount() > 0) {
            android.view.View child = adapter.getView(0, null, this);
            if (child != null) addView(child);
        }
        requestLayout();
        invalidate();
    }

    public android.widget.SpinnerAdapter getAdapter() {
        return mAdapter;
    }

    public void setSelection(int position) {
    }

    public int getSelectedItemPosition() {
        return 0;
    }

    public Object getSelectedItem() {
        return null;
    }

    public void setOnItemSelectedListener(AdapterView.OnItemSelectedListener listener) {
        super.setOnItemSelectedListener(listener);
    }
}
