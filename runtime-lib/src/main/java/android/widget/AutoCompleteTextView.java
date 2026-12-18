package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.AutoCompleteTextView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link EditText} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class AutoCompleteTextView extends EditText {

    public AutoCompleteTextView(Context context) {
        super(context);
    }

    public AutoCompleteTextView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public AutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public AutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private android.widget.ListAdapter mAdapter;
    private int mThreshold = 2;
    private CharSequence mCompletionHint;

    /** AOSP 同形：候选适配器（直跑线会直接 setAdapter）。 */
    public <T extends android.widget.ListAdapter> void setAdapter(T adapter) {
        mAdapter = adapter;
    }

    public android.widget.ListAdapter getAdapter() {
        return mAdapter;
    }

    public void setThreshold(int threshold) {
        mThreshold = threshold;
    }

    public int getThreshold() {
        return mThreshold;
    }

    public void setCompletionHint(CharSequence hint) {
        mCompletionHint = hint;
    }

    public CharSequence getCompletionHint() {
        return mCompletionHint;
    }

    private AdapterView.OnItemClickListener mOnItemClickListener;
    private AdapterView.OnItemSelectedListener mOnItemSelectedListener;

    /** AOSP 同形：候选点击/选中回调（描述符必须是 AdapterView 的嵌套接口）。 */
    public void setOnItemClickListener(AdapterView.OnItemClickListener listener) {
        mOnItemClickListener = listener;
    }

    public void setOnItemSelectedListener(AdapterView.OnItemSelectedListener listener) {
        mOnItemSelectedListener = listener;
    }

    public void dismissDropDown() {
    }

    public boolean isPopupShowing() {
        return false;
    }

    public void showDropDown() {
    }


    public interface OnDismissListener {


        default void onDismiss() {
        }
    }
}
