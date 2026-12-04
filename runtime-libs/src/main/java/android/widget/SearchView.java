package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/** Framework SearchView surface used by the gallery and materialized natively by the host. */
public class SearchView extends LinearLayout {
    public interface OnQueryTextListener {
        boolean onQueryTextSubmit(String query);

        boolean onQueryTextChange(String newText);
    }

    private CharSequence mText = "";
    private CharSequence mQueryHint = "";
    private OnQueryTextListener mOnQueryTextListener;

    public SearchView(Context context) {
        super(context);
    }

    public SearchView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public SearchView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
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
    }

    public void setIconifiedByDefault(boolean iconifiedByDefault) {
    }

    public void setSubmitButtonEnabled(boolean enabled) {
    }

    public void setOnQueryTextListener(OnQueryTextListener listener) {
        mOnQueryTextListener = listener;
    }
}
