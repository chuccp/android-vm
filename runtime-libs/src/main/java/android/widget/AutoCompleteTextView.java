package android.widget;

import android.content.Context;
import android.database.DataSetObserver;
import android.util.AttributeSet;

/**
 * 自动完成输入框（AOSP android.widget.AutoCompleteTextView 公开面；§31.7 C 档
 * lib——宿主物化层换成宿主真 AutoCompleteTextView 出画）。
 *
 * <p>guest 侧维护适配器与建议项镜像（mSuggestions：宿主据此重建原生下拉项，
 * 键入仍走 EditText 文本回灌通道）。
 */
public class AutoCompleteTextView extends EditText {

    private ListAdapter mAdapter;
    private int mThreshold = 2;
    private boolean mPopupShowing;
    /** 建议项标题镜像（每次 setAdapter 重建；快照侧按字段名读取）。 */
    private String[] mSuggestions = new String[0];
    private AdapterView.OnItemClickListener mOnItemClickListener;
    private CharSequence mCompletionHint;
    private final DataSetObserver mDataSetObserver = new DataSetObserver() {
        @Override public void onChanged() {
            rebuildSuggestions();
        }

        @Override public void onInvalidated() {
            rebuildSuggestions();
        }
    };

    public AutoCompleteTextView(Context context) {
        super(context);
    }

    public AutoCompleteTextView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public AutoCompleteTextView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public void setAdapter(ListAdapter adapter) {
        if (this.mAdapter != null) {
            this.mAdapter.unregisterDataSetObserver(mDataSetObserver);
        }
        this.mAdapter = adapter;
        if (adapter != null) {
            adapter.registerDataSetObserver(mDataSetObserver);
        }
        rebuildSuggestions();
    }

    private void rebuildSuggestions() {
        ListAdapter adapter = this.mAdapter;
        if (adapter != null) {
            int count = adapter.getCount();
            String[] suggestions = new String[count];
            for (int i = 0; i < count; i++) {
                Object item = adapter.getItem(i);
                suggestions[i] = item == null ? "" : item.toString();
            }
            this.mSuggestions = suggestions;
        } else {
            this.mSuggestions = new String[0];
        }
    }

    public ListAdapter getAdapter() {
        return this.mAdapter;
    }

    public void setThreshold(int threshold) {
        this.mThreshold = threshold;
    }

    public int getThreshold() {
        return this.mThreshold;
    }

    public boolean enoughToFilter() {
        return length() >= this.mThreshold;
    }

    public void showDropDown() {
        this.mPopupShowing = true;
    }

    public void dismissDropDown() {
        this.mPopupShowing = false;
    }

    public boolean isPopupShowing() {
        return this.mPopupShowing;
    }

    public void setOnItemClickListener(AdapterView.OnItemClickListener listener) {
        this.mOnItemClickListener = listener;
    }

    public AdapterView.OnItemClickListener getOnItemClickListener() {
        return this.mOnItemClickListener;
    }

    public void setCompletionHint(CharSequence hint) {
        this.mCompletionHint = hint;
    }

    public CharSequence getCompletionHint() {
        return this.mCompletionHint;
    }

    public void performCompletion() {
        ListAdapter adapter = getAdapter();
        if (adapter == null || adapter.getCount() == 0) return;
        CharSequence current = getText();
        String prefix = current == null ? "" : current.toString().trim();
        int start = 0;
        if (prefix.length() > 0) {
            String[] suggestions = mSuggestions;
            for (int i = 0; i < suggestions.length; i++) {
                if (suggestions[i] != null
                        && suggestions[i].toLowerCase().startsWith(prefix.toLowerCase())) {
                    start = i;
                    break;
                }
            }
        }
        Object item = adapter.getItem(start);
        if (item != null) {
            setText(item.toString());
            setSelection(length());
            dismissDropDown();
        }
    }

    public void performValidation() {
    }

    public boolean onHostItemSelected(int position) {
        ListAdapter adapter = getAdapter();
        if (adapter == null || position < 0 || position >= adapter.getCount()) return false;
        Object item = adapter.getItem(position);
        if (item != null) {
            setText(item.toString());
            setSelection(length());
        }
        dismissDropDown();
        if (mOnItemClickListener != null) {
            long id = adapter.getItemId(position);
            mOnItemClickListener.onItemClick(null, this, position, id);
        }
        return true;
    }
}
