package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.SearchView（lib owner）。
 *
 * <p>状态面 + 查询监听器。
 */
public class SearchView extends LinearLayout {

    public SearchView(Context context) {
        this(context, null);
    }

    public SearchView(Context context, android.util.AttributeSet attrs) {
        this(context, attrs, 0x01010480);
    }

    public SearchView(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public SearchView(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        if (attrs != null) {
            android.content.res.TypedArray a = context.obtainStyledAttributes(attrs,
                    new int[]{0x0101011f, 0x01010358, 0x010102fa});
            if (a != null) {
                mMaxWidth = a.getDimensionPixelSize(0, mMaxWidth);
                String hint = a.getString(1);
                if (hint != null) mQueryHint = hint;
                mIconifiedByDefault = a.getBoolean(2, mIconifiedByDefault);
                mIconified = mIconifiedByDefault;
                a.recycle();
            }
        }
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
        mIconified = iconified;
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

    private int mMaxWidth;

    public void setMaxWidth(int maxWidth) {
        mMaxWidth = maxWidth;
        requestLayout();
    }

    private int dp(float value) {
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        return Math.round(value * density);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = MeasureSpec.getSize(widthMeasureSpec);
        if (mMaxWidth > 0 && width > mMaxWidth) {
            width = mMaxWidth;
        }
        int desiredHeight = dp(48f) + getPaddingTop() + getPaddingBottom();
        int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int height = heightMode == MeasureSpec.EXACTLY ? heightSize
                : (heightMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredHeight, heightSize) : desiredHeight);
        setMeasuredDimension(width, height);
    }

    public void setImeOptions(int imeOptions) {
    }

    public void setInputType(int inputType) {
    }
}
