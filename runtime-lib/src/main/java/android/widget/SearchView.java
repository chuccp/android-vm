package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.SearchView（lib owner）。
 *
 * <p>状态面 + 查询监听器。
 */
public class SearchView extends LinearLayout {

    public SearchView(Context context) {
        super(context);
    }

    public SearchView(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public SearchView(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public SearchView(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnQueryTextListener {
        boolean onQueryTextSubmit(String query);

        boolean onQueryTextChange(String newText);
    }

    public interface OnCloseListener {
        boolean onClose();
    }

    private OnQueryTextListener mOnQueryTextListener;

    public void setOnQueryTextListener(OnQueryTextListener listener) {
        mOnQueryTextListener = listener;
    }

    private CharSequence mQuery = "";
    private CharSequence mQueryHint = "";

    /**
     * AOSP 同形：提示词与查询串是真实状态。
     *
     * <p>此前两个 setter 都是空方法、getQuery 恒返回空串，任何设置都读不回来，
     * 宿主 SearchView 也就永远没有提示词（高级控件段只剩放大镜与分隔线）。
     */
    public void setQueryHint(CharSequence hint) {
        mQueryHint = hint == null ? "" : hint;
    }

    public CharSequence getQueryHint() {
        return mQueryHint;
    }

    public void setQuery(CharSequence query, boolean submit) {
        mQuery = query == null ? "" : query;
        if (submit && mOnQueryTextListener != null) {
            mOnQueryTextListener.onQueryTextSubmit(mQuery.toString());
        }
    }

    public CharSequence getQuery() {
        return mQuery;
    }

    public void clearFocus() {
    }

    // ---- 常用配置面（直跑线夹具直接调用）----

    private boolean mIconifiedByDefault = true;
    private boolean mIconified = true;
    private boolean mSubmitButtonEnabled;
    private boolean mQueryHintVisible;

    public void setIconifiedByDefault(boolean iconified) {
        mIconifiedByDefault = iconified;
    }

    public boolean isIconfiedByDefault() {
        return mIconifiedByDefault;
    }

    public void setIconified(boolean iconify) {
        mIconified = iconify;
    }

    public boolean isIconified() {
        return mIconified;
    }

    public void setSubmitButtonEnabled(boolean enabled) {
        mSubmitButtonEnabled = enabled;
    }

    public boolean isSubmitButtonEnabled() {
        return mSubmitButtonEnabled;
    }

    public void setQueryHintTextColor(int color) {
    }

    public void setMaxWidth(int maxWidth) {
    }

    public void setImeOptions(int imeOptions) {
    }

    public void setInputType(int inputType) {
    }
}
