package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.CollapsibleActionView;
import android.view.KeyEvent;
import android.view.View;

/** Framework SearchView surface used by the gallery and materialized natively by the host. */
public class SearchView extends LinearLayout implements CollapsibleActionView {
    public interface OnQueryTextListener {
        boolean onQueryTextSubmit(String query);

        boolean onQueryTextChange(String newText);
    }

    private CharSequence mText = "";
    private CharSequence mQueryHint = "";
    private OnQueryTextListener mOnQueryTextListener;
    private android.widget.SearchView$OnCloseListener mOnCloseListener;
    private android.widget.SearchView$OnSuggestionListener mOnSuggestionListener;
    private View.OnClickListener mOnSearchClickListener;
    private View.OnFocusChangeListener mOnQueryTextFocusChangeListener;
    private CursorAdapter mSuggestionsAdapter;
    private android.app.SearchableInfo mSearchableInfo;
    private boolean mIconified = true;
    private boolean mIconifiedByDefault = true;
    private boolean mSubmitButtonEnabled;
    private boolean mQueryRefinementEnabled;
    private int mImeOptions;
    private int mInputType;
    private int mMaxWidth = Integer.MAX_VALUE;

    public SearchView(Context context) {
        super(context);
    }

    public SearchView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public SearchView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public SearchView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        this(context, attrs, defStyleAttr);
    }

    public void setQuery(CharSequence query, boolean submit) {
        mText = query == null ? "" : query;
        if (mOnQueryTextListener != null) {
            String text = mText.toString();
            mOnQueryTextListener.onQueryTextChange(text);
            if (submit) mOnQueryTextListener.onQueryTextSubmit(text);
        }
    }

    public CharSequence getQuery() {
        return mText;
    }

    public void setQueryHint(CharSequence hint) {
        mQueryHint = hint == null ? "" : hint;
    }

    public CharSequence getQueryHint() {
        return mQueryHint;
    }

    public void setIconified(boolean iconified) {
        mIconified = iconified;
        if (!iconified) requestFocus();
    }

    public void setIconifiedByDefault(boolean iconifiedByDefault) {
        mIconifiedByDefault = iconifiedByDefault;
        mIconified = iconifiedByDefault;
    }

    public boolean isIconified() { return mIconified; }
    public boolean isIconifiedByDefault() { return mIconifiedByDefault; }
    @Deprecated public boolean isIconfiedByDefault() { return mIconifiedByDefault; }

    public void setSubmitButtonEnabled(boolean enabled) {
        mSubmitButtonEnabled = enabled;
    }
    public boolean isSubmitButtonEnabled() { return mSubmitButtonEnabled; }
    public void setQueryRefinementEnabled(boolean enabled) {
        mQueryRefinementEnabled = enabled;
    }
    public boolean isQueryRefinementEnabled() { return mQueryRefinementEnabled; }

    public void setOnQueryTextListener(OnQueryTextListener listener) {
        mOnQueryTextListener = listener;
    }

    public void setOnCloseListener(android.widget.SearchView$OnCloseListener listener) {
        mOnCloseListener = listener;
    }
    public void setOnSuggestionListener(
            android.widget.SearchView$OnSuggestionListener listener) {
        mOnSuggestionListener = listener;
    }
    public void setOnSearchClickListener(View.OnClickListener listener) {
        mOnSearchClickListener = listener;
        super.setOnClickListener(listener);
    }
    public void setOnQueryTextFocusChangeListener(View.OnFocusChangeListener listener) {
        mOnQueryTextFocusChangeListener = listener;
    }
    public void setSuggestionsAdapter(CursorAdapter adapter) {
        mSuggestionsAdapter = adapter;
    }
    public CursorAdapter getSuggestionsAdapter() { return mSuggestionsAdapter; }
    public void setSearchableInfo(android.app.SearchableInfo info) {
        mSearchableInfo = info;
    }
    public void setImeOptions(int options) { mImeOptions = options; }
    public int getImeOptions() { return mImeOptions; }
    public void setInputType(int type) { mInputType = type; }
    public int getInputType() { return mInputType; }
    public void setMaxWidth(int width) { mMaxWidth = Math.max(0, width); }
    public int getMaxWidth() { return mMaxWidth; }

    @Override public void onActionViewCollapsed() {
        setIconified(true);
    }
    @Override public void onActionViewExpanded() {
        setIconified(false);
    }

    @Override public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_ENTER) {
            String query = mText.toString();
            if (mOnQueryTextListener != null) mOnQueryTextListener.onQueryTextSubmit(query);
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_ESCAPE && mOnCloseListener != null) {
            if (!mOnCloseListener.onClose()) setIconified(true);
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override public void clearFocus() {
        super.clearFocus();
        if (mOnQueryTextFocusChangeListener != null) {
            mOnQueryTextFocusChangeListener.onFocusChange(this, false);
        }
    }

    @Override public boolean requestFocus(int direction, android.graphics.Rect previouslyFocusedRect) {
        boolean focused = super.requestFocus(direction, previouslyFocusedRect);
        if (focused && mOnQueryTextFocusChangeListener != null) {
            mOnQueryTextFocusChangeListener.onFocusChange(this, true);
        }
        return focused;
    }

    @Override public void onWindowFocusChanged(boolean hasWindowFocus) {
        super.onWindowFocusChanged(hasWindowFocus);
    }

    @Override public CharSequence getAccessibilityClassName() {
        return SearchView.class.getName();
    }
}
