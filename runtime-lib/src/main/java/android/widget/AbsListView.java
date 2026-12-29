package android.widget;

/**
 * Guest 侧 android.widget.AbsListView（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AbsListView extends android.widget.AdapterView<android.widget.ListAdapter> implements android.text.TextWatcher, android.view.ViewTreeObserver.OnGlobalLayoutListener, android.widget.Filter.FilterListener, android.view.ViewTreeObserver.OnTouchModeChangeListener {

    public static final int CHOICE_MODE_MULTIPLE = 2;
    public static final int CHOICE_MODE_MULTIPLE_MODAL = 3;
    public static final int CHOICE_MODE_NONE = 0;
    public static final int CHOICE_MODE_SINGLE = 1;
    public static final int TRANSCRIPT_MODE_ALWAYS_SCROLL = 2;
    public static final int TRANSCRIPT_MODE_DISABLED = 0;
    public static final int TRANSCRIPT_MODE_NORMAL = 1;

    public AbsListView(android.content.Context a0) {
        super(a0);
    }

    public AbsListView(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0, a1);
    }

    public AbsListView(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0, a1, a2);
    }

    public AbsListView(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0, a1, a2, a3);
    }

    public void setAdapter(android.widget.ListAdapter a0) {
    }

    public int getCheckedItemCount() {
        return 0;
    }

    public boolean isItemChecked(int a0) {
        return false;
    }

    public int getCheckedItemPosition() {
        return 0;
    }

    public android.util.SparseBooleanArray getCheckedItemPositions() {
        return null;
    }

    public long[] getCheckedItemIds() {
        return null;
    }

    public void clearChoices() {
    }

    public void setItemChecked(int a0, boolean a1) {
    }

    public boolean performItemClick(android.view.View a0, int a1, long a2) {
        if (super.performItemClick(a0, a1, a2)) return true;
        if (a0 != null && a0.performClick()) return true;
        return false;
    }

    public int getChoiceMode() {
        return 0;
    }

    public void setChoiceMode(int a0) {
    }

    public void setMultiChoiceModeListener(android.widget.AbsListView.MultiChoiceModeListener a0) {
    }

    public void setFastScrollEnabled(boolean a0) {
    }

    public void setFastScrollStyle(int a0) {
    }

    public void setFastScrollAlwaysVisible(boolean a0) {
    }

    public boolean isFastScrollAlwaysVisible() {
        return false;
    }

    public int getVerticalScrollbarWidth() {
        return 0;
    }

    public boolean isFastScrollEnabled() {
        return false;
    }

    public void setVerticalScrollbarPosition(int a0) {
    }

    public void setScrollBarStyle(int a0) {
    }

    public void setSmoothScrollbarEnabled(boolean a0) {
    }

    public boolean isSmoothScrollbarEnabled() {
        return false;
    }

    public void setOnScrollListener(android.widget.AbsListView.OnScrollListener a0) {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public boolean isScrollingCacheEnabled() {
        return false;
    }

    public void setScrollingCacheEnabled(boolean a0) {
    }

    public void setTextFilterEnabled(boolean a0) {
    }

    public boolean isTextFilterEnabled() {
        return false;
    }

    public void getFocusedRect(android.graphics.Rect a0) {
    }

    public boolean isStackFromBottom() {
        return false;
    }

    public void setStackFromBottom(boolean a0) {
    }

    public android.os.Parcelable onSaveInstanceState() {
        return null;
    }

    public void onRestoreInstanceState(android.os.Parcelable a0) {
    }

    public void setFilterText(java.lang.String a0) {
    }

    public java.lang.CharSequence getTextFilter() {
        return null;
    }

    public void onFocusChanged(boolean a0, int a1, android.graphics.Rect a2) {
    }

    public void requestLayout() {
        super.requestLayout();
    }

    public int computeVerticalScrollExtent() {
        return 0;
    }

    public int computeVerticalScrollOffset() {
        return 0;
    }

    public int computeVerticalScrollRange() {
        return 0;
    }

    public float getTopFadingEdgeStrength() {
        return 0.0f;
    }

    public float getBottomFadingEdgeStrength() {
        return 0.0f;
    }

    public void onMeasure(int a0, int a1) {
    }

    public void onLayout(boolean a0, int a1, int a2, int a3, int a4) {
    }

    public void layoutChildren() {
    }

    public android.view.View getSelectedView() {
        return null;
    }

    public int getListPaddingTop() {
        return 0;
    }

    public int getListPaddingBottom() {
        return 0;
    }

    public int getListPaddingLeft() {
        return 0;
    }

    public int getListPaddingRight() {
        return 0;
    }

    public void onInitializeAccessibilityNodeInfoForItem(android.view.View a0, int a1, android.view.accessibility.AccessibilityNodeInfo a2) {
    }

    public boolean isSelectedChildViewEnabled() {
        return false;
    }

    public void setSelectedChildViewEnabled(boolean a0) {
    }

    public void dispatchDraw(android.graphics.Canvas a0) {
    }

    public boolean isPaddingOffsetRequired() {
        return false;
    }

    public int getLeftPaddingOffset() {
        return 0;
    }

    public int getTopPaddingOffset() {
        return 0;
    }

    public int getRightPaddingOffset() {
        return 0;
    }

    public int getBottomPaddingOffset() {
        return 0;
    }

    public void onSizeChanged(int a0, int a1, int a2, int a3) {
    }

    public void setDrawSelectorOnTop(boolean a0) {
    }

    public boolean isDrawSelectorOnTop() {
        return false;
    }

    public void setSelector(int a0) {
    }

    public void setSelector(android.graphics.drawable.Drawable a0) {
    }

    public android.graphics.drawable.Drawable getSelector() {
        return null;
    }

    public void setScrollIndicators(android.view.View a0, android.view.View a1) {
    }

    public void drawableStateChanged() {
    }

    public boolean verifyDrawable(android.graphics.drawable.Drawable a0) {
        return false;
    }

    public void jumpDrawablesToCurrentState() {
    }

    public void onAttachedToWindow() {
    }

    public void onDetachedFromWindow() {
    }

    public void onWindowFocusChanged(boolean a0) {
    }

    public void onRtlPropertiesChanged(int a0) {
    }

    public void onCancelPendingInputEvents() {
    }

    public android.view.ContextMenu.ContextMenuInfo getContextMenuInfo() {
        return null;
    }

    public boolean showContextMenu() {
        return false;
    }

    public boolean showContextMenu(float a0, float a1) {
        return false;
    }

    public boolean showContextMenuForChild(android.view.View a0) {
        return false;
    }

    public boolean showContextMenuForChild(android.view.View a0, float a1, float a2) {
        return false;
    }

    public boolean onKeyDown(int a0, android.view.KeyEvent a1) {
        return false;
    }

    public boolean onKeyUp(int a0, android.view.KeyEvent a1) {
        return false;
    }

    public void dispatchSetPressed(boolean a0) {
    }

    public void dispatchDrawableHotspotChanged(float a0, float a1) {
    }

    public int pointToPosition(int a0, int a1) {
        return 0;
    }

    public long pointToRowId(int a0, int a1) {
        return 0L;
    }

    public void onTouchModeChanged(boolean a0) {
    }

    private android.widget.LegacyDragScroller mDragScroller;

    private android.widget.LegacyDragScroller dragScroller() {
        if (mDragScroller == null) {
            mDragScroller = new android.widget.LegacyDragScroller(this, false);
        }
        return mDragScroller;
    }

    public boolean onTouchEvent(android.view.MotionEvent a0) {
        return dragScroller().onTouchEvent(a0);
    }

    @Override
    public void computeScroll() {
        if (mDragScroller != null) mDragScroller.computeScroll();
    }

    public void onOverScrolled(int a0, int a1, boolean a2, boolean a3) {
    }

    public boolean onGenericMotionEvent(android.view.MotionEvent a0) {
        return false;
    }

    public void fling(int a0) {
    }

    public boolean onStartNestedScroll(android.view.View a0, android.view.View a1, int a2) {
        return false;
    }

    public void onNestedScrollAccepted(android.view.View a0, android.view.View a1, int a2) {
    }

    public void onNestedScroll(android.view.View a0, int a1, int a2, int a3, int a4) {
    }

    public boolean onNestedFling(android.view.View a0, float a1, float a2, boolean a3) {
        return false;
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public void requestDisallowInterceptTouchEvent(boolean a0) {
    }

    public boolean onInterceptHoverEvent(android.view.MotionEvent a0) {
        return false;
    }

    public android.view.PointerIcon onResolvePointerIcon(android.view.MotionEvent a0, int a1) {
        return null;
    }

    public boolean onInterceptTouchEvent(android.view.MotionEvent a0) {
        return dragScroller().onInterceptTouchEvent(a0);
    }

    public void addTouchables(java.util.ArrayList<android.view.View> a0) {
    }

    public void setFriction(float a0) {
    }

    public void setVelocityScale(float a0) {
    }

    public void smoothScrollToPosition(int a0) {
    }

    public void smoothScrollToPositionFromTop(int a0, int a1, int a2) {
    }

    public void smoothScrollToPositionFromTop(int a0, int a1) {
    }

    public void smoothScrollToPosition(int a0, int a1) {
    }

    public void smoothScrollBy(int a0, int a1) {
    }

    public void scrollListBy(int a0) {
    }

    public boolean canScrollList(int a0) {
        return false;
    }

    public void invalidateViews() {
    }

    public void handleDataChanged() {
    }

    public void onDisplayHint(int a0) {
    }

    public boolean isInFilterMode() {
        return false;
    }

    public android.view.inputmethod.InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo a0) {
        return null;
    }

    public boolean checkInputConnectionProxy(android.view.View a0) {
        return false;
    }

    public void clearTextFilter() {
    }

    public boolean hasTextFilter() {
        return false;
    }

    public void onGlobalLayout() {
    }

    public void beforeTextChanged(java.lang.CharSequence a0, int a1, int a2, int a3) {
    }

    public void onTextChanged(java.lang.CharSequence a0, int a1, int a2, int a3) {
    }

    public void afterTextChanged(android.text.Editable a0) {
    }

    public void onFilterComplete(int a0) {
    }

    @Override
    protected android.view.ViewGroup.LayoutParams generateDefaultLayoutParams() {
        return new AbsListView.LayoutParams(
                android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    @Override
    protected android.view.ViewGroup.LayoutParams generateLayoutParams(
            android.view.ViewGroup.LayoutParams p) {
        return new AbsListView.LayoutParams(
                p != null ? p.width : android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                p != null ? p.height : android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    @Override
    public android.view.ViewGroup.LayoutParams generateLayoutParams(android.util.AttributeSet attrs) {
        return new AbsListView.LayoutParams(getContext(), attrs);
    }

    @Override
    protected boolean checkLayoutParams(android.view.ViewGroup.LayoutParams p) {
        return p instanceof AbsListView.LayoutParams;
    }

    public void setTranscriptMode(int a0) {
    }

    public int getTranscriptMode() {
        return 0;
    }

    public int getSolidColor() {
        return 0;
    }

    public void setCacheColorHint(int a0) {
    }

    public int getCacheColorHint() {
        return 0;
    }

    public void reclaimViews(java.util.List<android.view.View> a0) {
    }

    public void setRemoteViewsAdapter(android.content.Intent a0) {
    }

    public void deferNotifyDataSetChanged() {
    }

    public boolean onRemoteAdapterConnected() {
        return false;
    }

    public void onRemoteAdapterDisconnected() {
    }

    public void setEdgeEffectColor(int a0) {
    }

    public void setBottomEdgeEffectColor(int a0) {
    }

    public void setTopEdgeEffectColor(int a0) {
    }

    public int getTopEdgeEffectColor() {
        return 0;
    }

    public int getBottomEdgeEffectColor() {
        return 0;
    }

    public void setRecyclerListener(android.widget.AbsListView.RecyclerListener a0) {
    }

    public void onProvideContentCaptureStructure(android.view.ViewStructure a0, int a1) {
    }

    public void setSelectionFromTop(int a0, int a1) {
    }

    public static class LayoutParams extends android.view.ViewGroup.LayoutParams {

        public int viewType;
        public boolean isScrap;

        public LayoutParams(android.content.Context context, android.util.AttributeSet attrs) {
            super(android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
            if (context == null || attrs == null) return;
            android.content.res.TypedArray a = context.obtainStyledAttributes(attrs,
                    new int[] { android.R.attr.layout_width, android.R.attr.layout_height });
            this.width = a.getLayoutDimension(0,
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
            this.height = a.getLayoutDimension(1,
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
            a.recycle();
        }

        public LayoutParams(int width, int height) {
            super(width, height);
        }

        public LayoutParams(int width, int height, int viewType) {
            super(width, height);
            this.viewType = viewType;
        }

        public LayoutParams(android.view.ViewGroup.LayoutParams source) {
            super(source);
        }
    }

    public interface MultiChoiceModeListener extends android.view.ActionMode.Callback {

        default void onItemCheckedStateChanged(android.view.ActionMode a0, int a1, long a2, boolean a3) {
        }
    }

    public interface OnScrollListener {

        public static final int SCROLL_STATE_FLING = 2;
        public static final int SCROLL_STATE_IDLE = 0;
        public static final int SCROLL_STATE_TOUCH_SCROLL = 1;

        default void onScrollStateChanged(android.widget.AbsListView a0, int a1) {
        }

        default void onScroll(android.widget.AbsListView a0, int a1, int a2, int a3) {
        }
    }

    public interface RecyclerListener {

        default void onMovedToScrapHeap(android.view.View a0) {
        }
    }

    public interface SelectionBoundsAdjuster {

        default void adjustListItemSelectionBounds(android.graphics.Rect a0) {
        }
    }
}
