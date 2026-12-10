package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/**
 * 列表视图（AOSP android.widget.ListView 公开面；§31.7 C 档 lib）。
 *
 * VM 面：adapter 数据在 setAdapter 时物化为 item 子 View（adapter.getView），
 * onMeasure 逐项测量、onLayout 纵向堆叠——宿主 UI 桥按 guest 子 View 树物化
 * 真 TextView 行。滚动/复用（Recycler）暂为后续面（ListView 自身高度固定，
 * 超出裁剪）。
 */
public class ListView extends AbsListView {

    public interface OnItemClickListener extends AdapterView.OnItemClickListener {
    }

    public static class FixedViewInfo {
        public View view;
        public Object data;
        public boolean isSelectable;
    }

    private final ArrayList<FixedViewInfo> mHeaderViewInfos = new ArrayList<>();
    private final ArrayList<FixedViewInfo> mFooterViewInfos = new ArrayList<>();
    private ListAdapter mBaseAdapter;
    private boolean mItemsCanFocus;
    private int mSelectionPosition;

    public ListView(Context context) {
        super(context);
    }

    public ListView(Context context, AttributeSet attrs) {
        this(context);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    @Override
    public void setAdapter(ListAdapter adapter) {
        mBaseAdapter = adapter;
        wrapAdapter();
        rebuildChildren();
    }

    private void wrapAdapter() {
        if (mHeaderViewInfos.isEmpty() && mFooterViewInfos.isEmpty()) {
            super.setAdapter(mBaseAdapter);
        } else {
            super.setAdapter(new HeaderViewListAdapter(
                    new ArrayList<>(mHeaderViewInfos),
                    new ArrayList<>(mFooterViewInfos), mBaseAdapter));
        }
    }

    private void rebuildAdapter() {
        wrapAdapter();
        rebuildChildren();
    }

    protected void rebuildChildren() {
        super.removeAllViews();
        ListAdapter adapter = getAdapter();
        if (adapter == null) {
            requestLayout();
            return;
        }
        int count = adapter.getCount();
        for (int i = 0; i < count; i++) {
            View item = adapter.getView(i, null, this);
            if (item != null) {
                addView(item);
            }
        }
        requestLayout();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int width = View.MeasureSpec.getSize(widthMeasureSpec);
        int total = getPaddingTop() + getPaddingBottom();
        int count = getChildCount();
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == View.GONE) {
                continue;
            }
            child.measure(
                    View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                    View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
            total += child.getMeasuredHeight();
        }
        setMeasuredDimension(
                View.resolveSize(width, widthMeasureSpec),
                View.resolveSize(total, heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int y = getPaddingTop();
        int x = getPaddingLeft();
        int count = getChildCount();
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == View.GONE) {
                continue;
            }
            int w = child.getMeasuredWidth();
            int h = child.getMeasuredHeight();
            child.layout(x, y, x + w, y + h);
            y += h;
        }
    }

    public void addHeaderView(View v) {
        addHeaderView(v, null, true);
    }

    public void addHeaderView(View v, Object data, boolean isSelectable) {
        FixedViewInfo info = new FixedViewInfo();
        info.view = v;
        info.data = data;
        info.isSelectable = isSelectable;
        mHeaderViewInfos.add(info);
        rebuildAdapter();
    }

    public void addFooterView(View v) {
        addFooterView(v, null, true);
    }

    public void addFooterView(View v, Object data, boolean isSelectable) {
        FixedViewInfo info = new FixedViewInfo();
        info.view = v;
        info.data = data;
        info.isSelectable = isSelectable;
        mFooterViewInfos.add(info);
        rebuildAdapter();
    }

    public int getHeaderViewsCount() {
        return mHeaderViewInfos.size();
    }

    public int getFooterViewsCount() {
        return mFooterViewInfos.size();
    }

    public boolean removeHeaderView(View v) {
        for (int i = 0; i < mHeaderViewInfos.size(); i++) {
            if (mHeaderViewInfos.get(i).view == v) {
                mHeaderViewInfos.remove(i);
                rebuildAdapter();
                return true;
            }
        }
        return false;
    }

    public boolean removeFooterView(View v) {
        for (int i = 0; i < mFooterViewInfos.size(); i++) {
            FixedViewInfo info = mFooterViewInfos.get(i);
            if (info.view == v) {
                if (mBaseAdapter != null && mBaseAdapter.getCount() > 0) {
                    mFooterViewInfos.remove(i);
                    rebuildAdapter();
                    return true;
                }
                mFooterViewInfos.remove(i);
                rebuildAdapter();
                return true;
            }
        }
        return false;
    }

    public void setSelection(int position) {
        mSelectionPosition = Math.max(0, position);
        mSelectedPosition = mSelectionPosition;
        mSelectedRowId = getItemIdAtPosition(mSelectionPosition);
        requestLayout();
        invalidate();
    }

    public void setSelectionFromTop(int position, int y) {
        setSelection(position);
    }

    public void setSelectionAfterHeaderView() {
        setSelection(mHeaderViewInfos.size());
    }

    public void setItemChecked(int position, boolean value) {
        super.setItemChecked(position, value);
        if (value) setSelection(position);
    }

    public void setItemsCanFocus(boolean itemsCanFocus) {
        mItemsCanFocus = itemsCanFocus;
    }

    public boolean getItemsCanFocus() {
        return mItemsCanFocus;
    }
}
