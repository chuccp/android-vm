package android.view;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.view.ViewGroup（lib owner）。
 *
 * <p>核心职责是“子视图登记”：场景导出按 mChildren 递归遍历
 * （ui_bridge_protocol.cc:1628），而借用壳的 addView 不会写 VM 树，
 * 导致真实场景永远只有一个根节点、UI 桥的物化/回读无法触发。
 * 这里用 lib 实现维护 mChildren 数组（对象槽，导出侧按 8 字节引用读取）。
 *
 * <p>measure/layout 的具体语义仍由子类或渲染管线承接，这里只保证结构。
 */
public abstract class ViewGroup extends View implements ViewParent {

    /** AOSP 同形：子视图容器（导出侧按名读取）。 */
    private View[] mChildren = new View[0];

    /** AOSP 同形：当前子视图数量（缓存，避免每次取 length）。 */
    private int mChildrenCount;

    public ViewGroup(Context context) {
        super(context);
    }

    public ViewGroup(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewGroup(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public ViewGroup(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public int getChildCount() {
        return mChildrenCount;
    }

    public View getChildAt(int index) {
        if (index < 0 || index >= mChildrenCount) return null;
        return mChildren[index];
    }

    public int indexOfChild(View child) {
        for (int i = 0; i < mChildrenCount; i++) {
            if (mChildren[i] == child) return i;
        }
        return -1;
    }

    public void addView(View child) {
        addView(child, -1);
    }

    public void addView(View child, int index) {
        if (child == null) return;
        if (index < 0 || index > mChildrenCount) index = mChildrenCount;
        View[] next = new View[mChildrenCount + 1];
        for (int i = 0; i < index; i++) next[i] = mChildren[i];
        next[index] = child;
        for (int i = index; i < mChildrenCount; i++) next[i + 1] = mChildren[i];
        mChildren = next;
        mChildrenCount++;
        // AOSP 同形：登记父指针，View.isShown()/requestLayout() 都要沿它上溯。
        child.mParent = this;
    }

    public void addView(View child, LayoutParams params) {
        addView(child, -1);
    }

    public void addView(View child, int width, int height) {
        addView(child, -1);
    }

    public void removeView(View child) {
        int index = indexOfChild(child);
        if (index < 0) return;
        View[] next = new View[mChildrenCount - 1];
        for (int i = 0; i < index; i++) next[i] = mChildren[i];
        for (int i = index + 1; i < mChildrenCount; i++) next[i - 1] = mChildren[i];
        mChildren = next;
        mChildrenCount--;
        child.mParent = null;
    }

    // ---- AOSP 子项测量面：androidx 控件（DrawerLayout/RecyclerView 等）全部依赖 ----
    // 缺这几个方法会让测量遍历抛 NoSuchMethodError，整棵树 bounds 归零、界面空白。

    /** AOSP 同形：由父 spec 与子项尺寸推导子项 MeasureSpec。 */
    public static int getChildMeasureSpec(int spec, int padding, int childDimension) {
        int specMode = MeasureSpec.getMode(spec);
        int specSize = MeasureSpec.getSize(spec);
        int size = Math.max(0, specSize - padding);
        int resultSize = 0;
        int resultMode = 0;
        switch (specMode) {
            case MeasureSpec.EXACTLY:
                if (childDimension >= 0) {
                    resultSize = childDimension;
                    resultMode = MeasureSpec.EXACTLY;
                } else if (childDimension == LayoutParams.MATCH_PARENT) {
                    resultSize = size;
                    resultMode = MeasureSpec.EXACTLY;
                } else if (childDimension == LayoutParams.WRAP_CONTENT) {
                    resultSize = size;
                    resultMode = MeasureSpec.AT_MOST;
                }
                break;
            case MeasureSpec.AT_MOST:
                if (childDimension >= 0) {
                    resultSize = childDimension;
                    resultMode = MeasureSpec.EXACTLY;
                } else if (childDimension == LayoutParams.MATCH_PARENT) {
                    resultSize = size;
                    resultMode = MeasureSpec.AT_MOST;
                } else if (childDimension == LayoutParams.WRAP_CONTENT) {
                    resultSize = size;
                    resultMode = MeasureSpec.AT_MOST;
                }
                break;
            default:
                if (childDimension >= 0) {
                    resultSize = childDimension;
                    resultMode = MeasureSpec.EXACTLY;
                } else {
                    resultSize = 0;
                    resultMode = MeasureSpec.UNSPECIFIED;
                }
                break;
        }
        return MeasureSpec.makeMeasureSpec(resultSize, resultMode);
    }

    /** AOSP 同形：按父 spec 测量所有子项。 */
    public void measureChildren(int widthMeasureSpec, int heightMeasureSpec) {
        for (int i = 0; i < mChildrenCount; i++) {
            View child = mChildren[i];
            if (child == null || child.mVisibility == GONE) continue;
            measureChild(child, widthMeasureSpec, heightMeasureSpec);
        }
    }

    protected void measureChild(View child, int parentWidthMeasureSpec,
                                int parentHeightMeasureSpec) {
        LayoutParams params = child.getLayoutParams();
        int childWidthMeasureSpec = getChildMeasureSpec(parentWidthMeasureSpec,
                getPaddingLeft() + getPaddingRight(),
                params != null ? params.width : LayoutParams.WRAP_CONTENT);
        int childHeightMeasureSpec = getChildMeasureSpec(parentHeightMeasureSpec,
                getPaddingTop() + getPaddingBottom(),
                params != null ? params.height : LayoutParams.WRAP_CONTENT);
        child.measure(childWidthMeasureSpec, childHeightMeasureSpec);
    }

    protected void measureChildWithMargins(View child, int parentWidthMeasureSpec,
                                           int widthUsed, int parentHeightMeasureSpec,
                                           int heightUsed) {
        MarginLayoutParams params = child.getLayoutParams() instanceof MarginLayoutParams
                ? (MarginLayoutParams) child.getLayoutParams() : null;
        int horizontalPadding = getPaddingLeft() + getPaddingRight();
        int verticalPadding = getPaddingTop() + getPaddingBottom();
        int childWidthMeasureSpec = getChildMeasureSpec(parentWidthMeasureSpec,
                horizontalPadding + (params != null ? params.leftMargin + params.rightMargin : 0)
                        + widthUsed,
                params != null ? params.width : LayoutParams.WRAP_CONTENT);
        int childHeightMeasureSpec = getChildMeasureSpec(parentHeightMeasureSpec,
                verticalPadding + (params != null ? params.topMargin + params.bottomMargin : 0)
                        + heightUsed,
                params != null ? params.height : LayoutParams.WRAP_CONTENT);
        child.measure(childWidthMeasureSpec, childHeightMeasureSpec);
    }

    // ---- AOSP 包内族：ViewPager2/适配器型控件在构造期直接用它挂子视图 ----

    /** AOSP 同形：把子视图挂到本容器（不经 addView 的公开语义）。 */
    void attachViewToParent(View child, int index, LayoutParams params) {
        if (child == null) return;
        if (params != null) child.setLayoutParams(params);
        if (indexOfChild(child) >= 0) return;
        addView(child, index);
    }

    void detachViewFromParent(View child) {
        removeView(child);
    }

    void detachViewFromParent(int index) {
        if (index >= 0 && index < mChildrenCount && mChildren[index] != null) {
            mChildren[index].mParent = null;
        }
    }

    void detachAllViewsFromParent() {
        for (int i = 0; i < mChildrenCount; i++) {
            if (mChildren[i] != null) mChildren[i].mParent = null;
        }
    }

    void onViewAdded(View child) {
    }

    void onViewRemoved(View child) {
    }

    public void removeViewAt(int index) {
        View child = getChildAt(index);
        if (child != null) removeView(child);
    }

    public void removeAllViews() {
        for (int i = 0; i < mChildrenCount; i++) {
            if (mChildren[i] != null) mChildren[i].mParent = null;
        }
        mChildren = new View[0];
        mChildrenCount = 0;
    }

    /** AOSP 同形：子视图可见性变化（View.setVisibility 回调入口）。 */
    void onChildVisibilityChanged(View child, int visibility) {
    }

    /** AOSP 同形：把子视图提到末尾（View.bringToFront 回调入口）。 */
    @Override
    public void bringChildToFront(View child) {
        int index = indexOfChild(child);
        if (index < 0 || index == mChildrenCount - 1) return;
        View[] next = new View[mChildrenCount];
        int at = 0;
        for (int i = 0; i < mChildrenCount; i++) {
            if (i == index) continue;
            next[at++] = mChildren[i];
        }
        next[at] = child;
        mChildren = next;
    }

    // ---- ViewParent：AOSP 同形的父容器面（布局/焦点/嵌套滚动/无障碍）----
    // 具体语义仍由渲染管线与 C++ 侧承接，这里只保证接口与父指针链路完整。

    @Override
    public void childDrawableStateChanged(View child) {
    }

    @Override
    public void childHasTransientStateChanged(View child, boolean childHasTransientState) {
    }

    @Override
    public void clearChildFocus(View child) {
    }

    @Override
    public View focusSearch(View focused, int direction) {
        return focused != null ? focused.focusSearch(direction) : null;
    }

    @Override
    public void focusableViewAvailable(View v) {
    }

    @Override
    public boolean getChildVisibleRect(View child, android.graphics.Rect r,
                                       android.graphics.Point offset) {
        return child != null && child.getVisibility() == VISIBLE;
    }

    @Override
    public int getLayoutDirection() {
        return LAYOUT_DIRECTION_LTR;
    }

    @Override
    public ViewParent getParentForAccessibility() {
        return getParent();
    }

    @Override
    public int getTextAlignment() {
        return TEXT_ALIGNMENT_INHERIT;
    }

    @Override
    public int getTextDirection() {
        return TEXT_DIRECTION_INHERIT;
    }

    @Override
    public void invalidateChild(View child, android.graphics.Rect r) {
        invalidate();
    }

    @Override
    public ViewParent invalidateChildInParent(int[] location, android.graphics.Rect r) {
        invalidate();
        return getParent();
    }

    @Override
    public boolean canResolveLayoutDirection() {
        return false;
    }

    @Override
    public boolean canResolveTextAlignment() {
        return false;
    }

    @Override
    public boolean canResolveTextDirection() {
        return false;
    }

    @Override
    public boolean isLayoutDirectionResolved() {
        return true;
    }

    @Override
    public boolean isTextAlignmentResolved() {
        return true;
    }

    @Override
    public boolean isTextDirectionResolved() {
        return true;
    }

    @Override
    public View keyboardNavigationClusterSearch(View currentCluster, int direction) {
        return null;
    }

    @Override
    public void notifySubtreeAccessibilityStateChanged(View child, View source,
                                                       int changeType) {
    }

    @Override
    public boolean onNestedFling(View target, float velocityX, float velocityY,
                                 boolean consumed) {
        return false;
    }

    @Override
    public boolean onNestedPreFling(View target, float velocityX, float velocityY) {
        return false;
    }

    @Override
    public boolean onNestedPrePerformAccessibilityAction(View target, int action,
                                                         android.os.Bundle args) {
        return false;
    }

    @Override
    public void onNestedPreScroll(View target, int dx, int dy, int[] consumed) {
    }

    @Override
    public void onNestedScroll(View target, int dxConsumed, int dyConsumed,
                               int dxUnconsumed, int dyUnconsumed) {
    }

    @Override
    public void onNestedScrollAccepted(View child, View target, int axes) {
    }

    @Override
    public boolean onStartNestedScroll(View child, View target, int nestedScrollAxes) {
        return false;
    }

    @Override
    public void onStopNestedScroll(View target) {
    }

    @Override
    public void recomputeViewAttributes(View child) {
    }

    @Override
    public void requestChildFocus(View child, View focused) {
    }

    @Override
    public void requestDisallowInterceptTouchEvent(boolean disallowIntercept) {
    }

    @Override
    public boolean requestChildRectangleOnScreen(View child, android.graphics.Rect rectangle,
                                                 boolean immediate) {
        return false;
    }

    @Override
    public boolean requestSendAccessibilityEvent(View child,
                                                 android.view.accessibility.AccessibilityEvent event) {
        return false;
    }

    @Override
    public void requestTransparentRegion(View child) {
    }

    @Override
    public boolean showContextMenuForChild(View originalView) {
        return false;
    }

    @Override
    public boolean showContextMenuForChild(View originalView, float x, float y) {
        return false;
    }

    @Override
    public ActionMode startActionModeForChild(View child, ActionMode.Callback callback) {
        return null;
    }

    @Override
    public ActionMode startActionModeForChild(View child, ActionMode.Callback callback,
                                              int type) {
        return null;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        setMeasuredDimension(
                MeasureSpec.getSize(widthMeasureSpec),
                MeasureSpec.getSize(heightMeasureSpec));
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
    }

    /** AOSP 同形：子视图布局参数。 */
    public static class LayoutParams {
        public static final int MATCH_PARENT = -1;
        public static final int WRAP_CONTENT = -2;

        public int width;
        public int height;

        public LayoutParams(int width, int height) {
            this.width = width;
            this.height = height;
        }

        public LayoutParams(LayoutParams source) {
            if (source != null) {
                this.width = source.width;
                this.height = source.height;
            }
        }

        public LayoutParams(Context context, AttributeSet attrs) {
        }
    }

    // ---- AOSP 同形的 LayoutParams 工厂（FrameLayout 等子类会覆写）----

    protected LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
    }

    protected LayoutParams generateLayoutParams(LayoutParams source) {
        return new LayoutParams(source);
    }

    public LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    protected boolean checkLayoutParams(LayoutParams params) {
        return params != null;
    }

    /** AOSP 同形：带边距的布局参数。 */
    public static class MarginLayoutParams extends LayoutParams {
        public int leftMargin;
        public int topMargin;
        public int rightMargin;
        public int bottomMargin;

        public MarginLayoutParams(int width, int height) {
            super(width, height);
        }

        public MarginLayoutParams(MarginLayoutParams source) {
            super(source);
        }

        public MarginLayoutParams(LayoutParams source) {
            super(source);
        }

        public MarginLayoutParams(Context context, AttributeSet attrs) {
            super(context, attrs);
        }

        public void setMargins(int left, int top, int right, int bottom) {
            leftMargin = left;
            topMargin = top;
            rightMargin = right;
            bottomMargin = bottom;
        }
    }
}
