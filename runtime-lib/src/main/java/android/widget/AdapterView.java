package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.AdapterView（lib owner）。
 *
 * <p>适配器视图基类与嵌套监听器接口。监听器必须以真实描述符存在：
 * 直跑线的合成 lambda 实现的是 {@code AdapterView$OnItemClickListener}，
 * 控件侧签名若是 Object 会因描述符不匹配抛 NoSuchMethodError。
 */
public abstract class AdapterView<T extends Adapter> extends FrameLayout {

    public interface OnItemClickListener {
        void onItemClick(AdapterView<?> parent, android.view.View view, int position, long id);
    }

    public interface OnItemLongClickListener {
        boolean onItemLongClick(AdapterView<?> parent, android.view.View view, int position,
                                long id);
    }

    public interface OnItemSelectedListener {
        void onItemSelected(AdapterView<?> parent, android.view.View view, int position, long id);

        void onNothingSelected(AdapterView<?> parent);
    }

    private OnItemClickListener mOnItemClickListener;
    private OnItemLongClickListener mOnItemLongClickListener;
    private OnItemSelectedListener mOnItemSelectedListener;
    private int mSelectedPosition = -1;

    public AdapterView(Context context) {
        super(context);
    }

    public AdapterView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public AdapterView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public AdapterView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public void setOnItemClickListener(OnItemClickListener listener) {
        mOnItemClickListener = listener;
    }

    public OnItemClickListener getOnItemClickListener() {
        return mOnItemClickListener;
    }

    public void setOnItemLongClickListener(OnItemLongClickListener listener) {
        mOnItemLongClickListener = listener;
    }

    public void setOnItemSelectedListener(OnItemSelectedListener listener) {
        mOnItemSelectedListener = listener;
    }

    public OnItemSelectedListener getOnItemSelectedListener() {
        return mOnItemSelectedListener;
    }

    public int getSelectedItemPosition() {
        return mSelectedPosition;
    }

    public int getCount() {
        return 0;
    }

    public int getPositionForView(android.view.View view) {
        return -1;
    }

    public int getFirstVisiblePosition() {
        return 0;
    }

    public int getLastVisiblePosition() {
        int count = getCount();
        return count > 0 ? count - 1 : 0;
    }

    public android.view.View getSelectedView() {
        return null;
    }

    public Object getSelectedItem() {
        return null;
    }

    public long getSelectedItemId() {
        return -1L;
    }

    public void setSelection(int position) {
        mSelectedPosition = position;
    }

    public void setSelectionFromTop(int position, int y) {
        mSelectedPosition = position;
    }

    public void setEmptyView(android.view.View emptyView) {
    }

    public android.view.View getEmptyView() {
        return null;
    }

    public boolean performItemClick(android.view.View view, int position, long id) {
        if (mOnItemClickListener != null) {
            mOnItemClickListener.onItemClick(this, view, position, id);
            return true;
        }
        return false;
    }

    public OnItemLongClickListener getOnItemLongClickListener() {
        return mOnItemLongClickListener;
    }
}
