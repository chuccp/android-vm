package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import java.util.ArrayList;
import java.util.List;
/**
 * Guest 侧 android.widget.ListView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ListView extends AbsListView {

    public ListView(Context context) {
        super(context);
    }

    public ListView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ListView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }

    private android.widget.ListAdapter mAdapter;
    private Context mContext;
    private final android.database.DataSetObserver mDataSetObserver =
            new android.database.DataSetObserver() {
                @Override
                public void onChanged() {
                    rebuildItemViews();
                }

                @Override
                public void onInvalidated() {
                    rebuildItemViews();
                }
            };
    private final List<android.view.View> mRows = new ArrayList<>();
    private final List<android.view.View> mDividers = new ArrayList<>();
    private final List<android.view.View> mHeaderViews = new ArrayList<>();
    private final List<android.view.View> mFooterViews = new ArrayList<>();
    private int mDividerHeight = -1;
    private android.graphics.drawable.Drawable mDivider;
    private android.graphics.drawable.Drawable mOverscrollHeader;
    private android.graphics.drawable.Drawable mOverscrollFooter;
    private boolean mHeaderDividersEnabled = true;
    private boolean mFooterDividersEnabled = true;
    private boolean mItemsCanFocus;
    private int mCacheColorHint;

    public android.widget.ListAdapter getAdapter() {
        return mAdapter;
    }

    public void addHeaderView(android.view.View v) {
        addHeaderView(v, null, true);
    }

    public void addHeaderView(android.view.View v, Object data, boolean isSelectable) {
        if (v != null) mHeaderViews.add(v);
    }

    public void addFooterView(android.view.View v) {
        addFooterView(v, null, true);
    }

    public void addFooterView(android.view.View v, Object data, boolean isSelectable) {
        if (v != null) mFooterViews.add(v);
    }

    public boolean removeHeaderView(android.view.View v) {
        return mHeaderViews.remove(v);
    }

    public boolean removeFooterView(android.view.View v) {
        return mFooterViews.remove(v);
    }

    public int getHeaderViewsCount() {
        return mHeaderViews.size();
    }

    public int getFooterViewsCount() {
        return mFooterViews.size();
    }

    public android.graphics.drawable.Drawable getDivider() {
        return mDivider;
    }

    public void setDivider(android.graphics.drawable.Drawable divider) {
        mDivider = divider;
        requestLayout();
        invalidate();
    }

    public int getDividerHeight() {
        return mDividerHeight;
    }

    public void setDividerHeight(int height) {
        mDividerHeight = height;
        requestLayout();
        invalidate();
    }

    public android.graphics.drawable.Drawable getOverscrollHeader() {
        return mOverscrollHeader;
    }

    public void setOverscrollHeader(android.graphics.drawable.Drawable header) {
        mOverscrollHeader = header;
    }

    public android.graphics.drawable.Drawable getOverscrollFooter() {
        return mOverscrollFooter;
    }

    public void setOverscrollFooter(android.graphics.drawable.Drawable footer) {
        mOverscrollFooter = footer;
    }

    public void setHeaderDividersEnabled(boolean headerDividersEnabled) {
        mHeaderDividersEnabled = headerDividersEnabled;
    }

    public boolean areHeaderDividersEnabled() {
        return mHeaderDividersEnabled;
    }

    public void setFooterDividersEnabled(boolean footerDividersEnabled) {
        mFooterDividersEnabled = footerDividersEnabled;
    }

    public boolean areFooterDividersEnabled() {
        return mFooterDividersEnabled;
    }

    public boolean getItemsCanFocus() {
        return mItemsCanFocus;
    }

    public void setItemsCanFocus(boolean itemsCanFocus) {
        mItemsCanFocus = itemsCanFocus;
    }

    public void setCacheColorHint(int color) {
        mCacheColorHint = color;
    }

    public void setSelection(int position) {
    }

    public void setSelectionAfterHeaderView() {
    }

    public void smoothScrollToPosition(int position) {
    }

    public void smoothScrollByOffset(int offset) {
    }

    public void setRemoteViewsAdapter(android.content.Intent intent) {
    }

    public long[] getCheckItemIds() {
        return new long[0];
    }

    public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        return super.dispatchKeyEvent(event);
    }

    public boolean onKeyDown(int keyCode, android.view.KeyEvent event) {
        return false;
    }

    public boolean onKeyUp(int keyCode, android.view.KeyEvent event) {
        return false;
    }

    public boolean onKeyMultiple(int keyCode, int repeatCount, android.view.KeyEvent event) {
        return false;
    }

    protected boolean canAnimate() {
        return false;
    }

    public int getMaxScrollAmount() {
        return 0;
    }

    public boolean isOpaque() {
        return false;
    }

    /** AOSP 同形：数据适配器。 */
    private float mTouchDownX;
    private float mTouchDownY;
    private boolean mTouchMoved;
    private int mTouchPosition = -1;

    private int touchSlop() {
        android.view.ViewConfiguration vc = android.view.ViewConfiguration.get(getContext());
        return vc != null ? Math.max(1, vc.getScaledTouchSlop()) : 8;
    }

    private int positionAt(float x, float y) {
        final float localY = y + getScrollY();
        for (int i = 0; i < mRows.size(); i++) {
            android.view.View child = mRows.get(i);
            if (child == null || child.getVisibility() == GONE) continue;
            if (x >= child.getLeft() && x < child.getRight()
                    && localY >= child.getTop() && localY < child.getBottom()) {
                return i;
            }
        }
        return -1;
    }

    @Override
    public int pointToPosition(int x, int y) {
        return positionAt(x, y);
    }

    @Override
    public boolean onTouchEvent(android.view.MotionEvent ev) {
        final int action = ev.getActionMasked();
        if (action == android.view.MotionEvent.ACTION_DOWN) {
            mTouchDownX = ev.getX();
            mTouchDownY = ev.getY();
            mTouchMoved = false;
            mTouchPosition = positionAt(mTouchDownX, mTouchDownY);
        } else if (action == android.view.MotionEvent.ACTION_MOVE) {
            if (!mTouchMoved) {
                final int slop = touchSlop();
                if (Math.abs(ev.getX() - mTouchDownX) > slop
                        || Math.abs(ev.getY() - mTouchDownY) > slop) {
                    mTouchMoved = true;
                }
            }
        }
        boolean handled = super.onTouchEvent(ev);
        if (action == android.view.MotionEvent.ACTION_UP) {
            final int pos = mTouchPosition;
            if (!mTouchMoved && pos >= 0 && pos < mRows.size()) {
                android.view.View child = mRows.get(pos);
                long id = pos;
                if (mAdapter != null) {
                    try {
                        id = mAdapter.getItemId(pos);
                    } catch (RuntimeException ignored) {
                    }
                }
                if (performItemClick(child, pos, id)) handled = true;
            }
            mTouchPosition = -1;
            mTouchMoved = false;
        } else if (action == android.view.MotionEvent.ACTION_CANCEL) {
            mTouchPosition = -1;
            mTouchMoved = false;
        }
        return handled;
    }

    public void setAdapter(android.widget.ListAdapter adapter) {
        if (mAdapter != null) {
            try {
                mAdapter.unregisterDataSetObserver(mDataSetObserver);
            } catch (RuntimeException ignored) {
            }
        }
        mAdapter = adapter;
        mContext = getContext();
        if (mAdapter != null) {
            try {
                mAdapter.registerDataSetObserver(mDataSetObserver);
            } catch (RuntimeException ignored) {
            }
        }
        rebuildItemViews();
    }

    /** AOSP 同形：适配器就位后逐条生成子视图并纵向堆叠（否则列表区恒空白）。 */
    private void rebuildItemViews() {
        removeAllViews();
        mRows.clear();
        mDividers.clear();
        if (mAdapter == null) return;
        final int count = mAdapter.getCount();
        int rowCount = 0;
        for (int i = 0; i < count; i++) {
            android.view.View child = mAdapter.getView(i, null, this);
            if (child != null) {
                mRows.add(child);
                addView(child);
                rowCount++;
            }
        }
        // ListView 默认 divider 作为真实子视图进入场景树：宿主将平台 ListView
        // 物化为容器，不采集其 onDraw，因此分隔线不能只画在 guest Canvas。
        for (int i = 0; i < rowCount - 1; i++) {
            android.view.View divider = new android.view.View(mContext);
            divider.setBackgroundColor(0xFFE0E0E0);
            mDividers.add(divider);
            addView(divider, new LayoutParams(LayoutParams.MATCH_PARENT, dividerHeight()));
        }
        requestLayout();
        invalidate();
    }

    private int dividerHeight() {
        if (mDividerHeight >= 0) return mDividerHeight;
        return Math.max(1, Math.round(density() * 1f));
    }

    private float density() {
        if (getContext() != null && getContext().getResources() != null) {
            float d = getContext().getResources().getDisplayMetrics().density;
            if (d > 0f) return d;
        }
        return 3f;
    }

    @Override
    public void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        final int listPadH = getPaddingLeft() + getPaddingRight();
        final int listPadV = getPaddingTop() + getPaddingBottom();
        int total = listPadV;
        int dividerCount = 0;
        for (int i = 0; i < mRows.size(); i++) {
            android.view.View child = mRows.get(i);
            if (child == null || child.getVisibility() == GONE) continue;
            // AOSP AbsListView.measureScrapChild：子项按自身 LayoutParams 测量。
            android.view.ViewGroup.LayoutParams lp = child.getLayoutParams();
            final int cw = lp != null ? lp.width
                    : android.view.ViewGroup.LayoutParams.MATCH_PARENT;
            final int ch = lp != null ? lp.height
                    : android.view.ViewGroup.LayoutParams.WRAP_CONTENT;
            final int childWidthSpec = android.view.ViewGroup.getChildMeasureSpec(
                    widthMeasureSpec, listPadH, cw);
            final int childHeightSpec;
            if (ch > 0) {
                childHeightSpec = MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY);
            } else {
                childHeightSpec = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
            }
            child.measure(childWidthSpec, childHeightSpec);
            total += child.getMeasuredHeight();
            if (i < mRows.size() - 1) {
                total += dividerHeight();
                dividerCount++;
            }
        }
        final int contentWidth = Math.max(0, widthSize - listPadH);
        for (int i = 0; i < mDividers.size(); i++) {
            android.view.View d = mDividers.get(i);
            if (d != null) {
                d.measure(MeasureSpec.makeMeasureSpec(contentWidth, MeasureSpec.EXACTLY),
                        MeasureSpec.makeMeasureSpec(dividerHeight(), MeasureSpec.EXACTLY));
            }
        }
        // AOSP：EXACTLY 必须吃满父给出的高度（列表固定 120dp 时不能按内容收缩）；
        // AT_MOST 取内容与上限较小值；UNSPECIFIED 用内容高度。
        int height;
        if (heightMode == MeasureSpec.EXACTLY) {
            height = heightSize;
        } else if (heightMode == MeasureSpec.AT_MOST) {
            height = Math.min(total, heightSize);
        } else {
            height = total;
        }
        setMeasuredDimension(widthSize, height);
    }

    @Override
    public void onLayout(boolean changed, int l, int t, int r, int b) {
        final int padLeft = getPaddingLeft();
        final int padTop = getPaddingTop();
        final int listWidth = Math.max(0, getMeasuredWidth() - padLeft - getPaddingRight());
        final int dividerHeight = dividerHeight();
        int y = padTop;
        for (int i = 0; i < mRows.size(); i++) {
            android.view.View child = mRows.get(i);
            if (child == null || child.getVisibility() == GONE) continue;
            final int h = child.getMeasuredHeight();
            child.layout(padLeft, y, padLeft + listWidth, y + h);
            y += h;
            if (i < mRows.size() - 1) {
                android.view.View divider = i < mDividers.size() ? mDividers.get(i) : null;
                if (divider != null) {
                    divider.layout(padLeft, y, padLeft + listWidth, y + dividerHeight);
                }
                y += dividerHeight;
            }
        }
    }
}
