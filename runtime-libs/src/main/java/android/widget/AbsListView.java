package android.widget;
import android.view.ActionMode;
import android.util.SparseBooleanArray;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

import java.util.HashSet;
import java.util.Set;

/**
 * 抽象列表视图（AOSP android.widget.AbsListView 公开面；§31.7 C 档 lib 骨架——
 * 列表选择/滚动态）。
 */
public abstract class AbsListView extends AdapterView<ListAdapter> {

    public static final int TRANSCRIPT_MODE_DISABLED = 0;
    public static final int TRANSCRIPT_MODE_NORMAL = 1;
    public static final int TRANSCRIPT_MODE_ALWAYS_SCROLL = 2;

    public static final int CHOICE_MODE_NONE = 0;
    public static final int CHOICE_MODE_SINGLE = 1;
    public static final int CHOICE_MODE_MULTIPLE = 2;
    public static final int CHOICE_MODE_MULTIPLE_MODAL = 3;

    int mTranscriptMode = TRANSCRIPT_MODE_DISABLED;
    int mChoiceMode = CHOICE_MODE_NONE;
    private final Set<Integer> mCheckedPositions = new HashSet<>();
    private OnScrollListener mOnScrollListener;
    private boolean mFastScrollEnabled;
    private boolean mFastScrollAlwaysVisible;
    private boolean mSmoothScrollbarEnabled = true;
    private boolean mStackFromBottom;
    private int mCacheColorHint;

    public AbsListView(Context context) {
        super(context);
    }

    public AbsListView(Context context, AttributeSet attrs) {
        this(context);
    }

    public void setTranscriptMode(int mode) {
        this.mTranscriptMode = mode;
    }

    public int getTranscriptMode() {
        return this.mTranscriptMode;
    }

    public void setCacheColorHint(int color) {
        this.mCacheColorHint = color;
    }

    public void setChoiceMode(int choiceMode) {
        this.mChoiceMode = choiceMode;
    }

    public int getChoiceMode() {
        return this.mChoiceMode;
    }

    public void setItemChecked(int position, boolean value) {
        if (mChoiceMode == CHOICE_MODE_NONE || position < 0) return;
        if (mChoiceMode == CHOICE_MODE_SINGLE) {
            mCheckedPositions.clear();
            if (value) mCheckedPositions.add(position);
        } else if (value) {
            mCheckedPositions.add(position);
        } else {
            mCheckedPositions.remove(position);
        }
        if (value) {
            mSelectedPosition = position;
            mSelectedRowId = getItemIdAtPosition(position);
        }
        requestLayout();
        invalidate();
    }

    public boolean isItemChecked(int position) {
        return mCheckedPositions.contains(position);
    }

    public int getCheckedItemCount() {
        return mCheckedPositions.size();
    }

    public SparseBooleanArray getCheckedItemPositions() {
        if (mChoiceMode == CHOICE_MODE_NONE) return null;
        SparseBooleanArray positions = new SparseBooleanArray();
        for (Integer position : mCheckedPositions) {
            positions.put(position, true);
        }
        return positions;
    }

    public long[] getCheckedItemIds() {
        long[] ids = new long[mCheckedPositions.size()];
        int index = 0;
        for (Integer position : mCheckedPositions) {
            ids[index++] = getItemIdAtPosition(position);
        }
        return ids;
    }

    public void clearChoices() {
        mCheckedPositions.clear();
        requestLayout();
        invalidate();
    }

    public void setFastScrollEnabled(boolean enabled) {
        this.mFastScrollEnabled = enabled;
    }

    public void setFastScrollAlwaysVisible(boolean alwaysShow) {
        this.mFastScrollAlwaysVisible = alwaysShow;
    }

    public void setSmoothScrollbarEnabled(boolean enabled) {
        this.mSmoothScrollbarEnabled = enabled;
    }

    public void setStackFromBottom(boolean stackFromBottom) {
        this.mStackFromBottom = stackFromBottom;
    }

    public void setSelectionFromTop(int position, int y) {
        setSelection(position);
    }

    public void setSelectionAfterHeaderView() {
    }

    public void setOnScrollListener(OnScrollListener l) {
        this.mOnScrollListener = l;
    }

    public OnScrollListener getOnScrollListener() {
        return this.mOnScrollListener;
    }

    public void setOnItemClickListener(OnItemClickListener listener) {
        super.setOnItemClickListener(listener);
    }

    public void setMultiChoiceModeListener(MultiChoiceModeListener listener) {
    }

    public void deferNotifyDataSetChanged() {
        requestLayout();
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        setMeasuredDimension(0, 0);
    }

    @Override
    public void setAdapter(ListAdapter adapter) {
        mCheckedPositions.clear();
        super.setAdapter(adapter);
    }

    @Override
    public int getCount() {
        return super.getCount();
    }

    @Override
    public ListAdapter getAdapter() {
        return super.getAdapter();
    }

    @Override
    public View getSelectedView() {
        return super.getSelectedView();
    }

    @Override
    public void setSelection(int position) {
        super.setSelection(position);
        requestLayout();
        invalidate();
    }

    /** 滚动监听（AOSP AbsListView.OnScrollListener）。 */
    public interface OnScrollListener {
        int SCROLL_STATE_IDLE = 0;
        int SCROLL_STATE_TOUCH_SCROLL = 1;
        int SCROLL_STATE_FLING = 2;

        void onScrollStateChanged(AbsListView view, int scrollState);

        void onScroll(AbsListView view, int firstVisibleItem, int visibleItemCount,
                      int totalItemCount);
    }

    /** 多选模式监听（AOSP AbsListView.MultiChoiceModeListener）。 */
    public interface MultiChoiceModeListener extends ActionMode.Callback {
        void onItemCheckedStateChanged(ActionMode mode, int position, long id, boolean checked);
    }
}
