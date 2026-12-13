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

    public void setQueryHint(CharSequence hint) {
    }

    public void setQuery(CharSequence query, boolean submit) {
    }

    public CharSequence getQuery() {
        return "";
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
