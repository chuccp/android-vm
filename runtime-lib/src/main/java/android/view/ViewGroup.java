package android.view;

import android.content.Context;
import android.animation.LayoutTransition;
import android.graphics.Canvas;
import android.util.AttributeSet;
import android.view.animation.LayoutAnimationController;

import java.util.ArrayList;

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

    // AOSP ViewGroup public 常量（反射 / 兼容代码会读取）。
    public static final int FLAG_CLIP_CHILDREN = 0x1;
    public static final int FLAG_CLIP_TO_PADDING = 0x2;


    /** AOSP 同形：子视图容器（导出侧按名读取）。 */
    private View[] mChildren = new View[0];

    /** AOSP 同形：当前子视图数量（缓存，避免每次取 length）。 */
    private int mChildrenCount;
    private boolean mChildrenDrawingOrderEnabled;
    private LayoutAnimationController mLayoutAnimation;
    private LayoutTransition mLayoutTransition;

    public interface OnHierarchyChangeListener {
        void onChildViewAdded(View parent, View child);
        void onChildViewRemoved(View parent, View child);
    }

    private OnHierarchyChangeListener mOnHierarchyChangeListener;

    public void setOnHierarchyChangeListener(OnHierarchyChangeListener listener) {
        mOnHierarchyChangeListener = listener;
    }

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

    public void setClipChildren(boolean clipChildren) {
        if (clipChildren) {
            mGroupFlags |= FLAG_CLIP_CHILDREN;
        } else {
            mGroupFlags &= ~FLAG_CLIP_CHILDREN;
        }
    }

    public boolean getClipChildren() {
        return (mGroupFlags & FLAG_CLIP_CHILDREN) != 0;
    }

    public void setClipToPadding(boolean clipToPadding) {
        if (clipToPadding) {
            mGroupFlags |= FLAG_CLIP_TO_PADDING;
        } else {
            mGroupFlags &= ~FLAG_CLIP_TO_PADDING;
        }
    }

    public boolean getClipToPadding() {
        return (mGroupFlags & FLAG_CLIP_TO_PADDING) != 0;
    }

    public void setChildrenDrawingOrderEnabled(boolean enabled) {
        mChildrenDrawingOrderEnabled = enabled;
    }

    public boolean isChildrenDrawingOrderEnabled() {
        return mChildrenDrawingOrderEnabled;
    }

    protected int getChildDrawingOrder(int childCount, int drawingPosition) {
        return drawingPosition;
    }

    private int childCountInternal() {
        return mChildren == null ? 0 : mChildren.length;
    }

    public int getChildCount() {
        return childCountInternal();
    }

    @SuppressWarnings("unchecked")
    @Override
    public <T extends View> T findViewById(int id) {
        if (id == NO_ID) return null;
        if (getId() == id) return (T) this;
        final View[] children = mChildren;
        if (children == null) return null;
        for (int i = 0; i < children.length; i++) {
            View child = children[i];
            if (child == null) continue;
            View found = child.findViewById(id);
            if (found != null) return (T) found;
        }
        return null;
    }

    public void setLayoutAnimation(LayoutAnimationController controller) {
        mLayoutAnimation = controller;
    }

    public LayoutAnimationController getLayoutAnimation() {
        return mLayoutAnimation;
    }

    public void startLayoutAnimation() {
        if (mLayoutAnimation != null) {
            mLayoutAnimation.start(this);
        }
    }

    public void setLayoutTransition(LayoutTransition transition) {
        mLayoutTransition = transition;
    }

    public LayoutTransition getLayoutTransition() {
        return mLayoutTransition;
    }

    // AOSP ViewGroup.dispatchSetSelected：容器选中态变化向整棵子树传播
    // （每个子 View.setSelected 再沿自己的 dispatchSetSelected 递归）。
    // 底部导航 TabLayout 只对 customView（容器）调用 setSelected(true)，
    // 图标/标题 ImageView·TextView 的 selector（state_selected）依赖这层传播。
    @Override
    protected void dispatchSetSelected(boolean selected) {
        final View[] children = mChildren;
        if (children == null) return;
        for (int i = 0; i < children.length; i++) {
            final View child = children[i];
            if (child != null) child.setSelected(selected);
        }
    }

    // AOSP ViewGroup.dispatchSetActivated：同上，activated 状态整棵子树传播。
    @Override
    protected void dispatchSetActivated(boolean activated) {
        final View[] children = mChildren;
        if (children == null) return;
        for (int i = 0; i < children.length; i++) {
            final View child = children[i];
            if (child != null) child.setActivated(activated);
        }
    }

    // AOSP ViewGroup.dispatchSetPressed：可点击子视图自行表达按下态，
    // 其余子视图跟随父容器 pressed。
    @Override
    protected void dispatchSetPressed(boolean pressed) {
        final View[] children = mChildren;
        if (children == null) return;
        for (int i = 0; i < children.length; i++) {
            final View child = children[i];
            if (child == null) continue;
            if (!pressed || (!child.isClickable() && !child.isLongClickable())) {
                child.setPressed(pressed);
            }
        }
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            final View child = mChildren[i];
            if (child == null) continue;
            drawChild(canvas, child, getDrawingTime());
        }
    }

    /**
     * Draws one child at its laid-out origin. Subclasses such as DrawerLayout
     * override this to add decoration around the child; the VM canvas bridge
     * captures both the decoration and the child's custom onDraw stream.
     */
    protected boolean drawChild(Canvas canvas, View child, long drawingTime) {
        if (child == null || child.mVisibility != VISIBLE) return false;
        // AOSP View.draw(Canvas, ViewGroup, long) → updateDisplayListIfDirty()：
        // 子 View 只有在自身显示列表失效（invalidated / 首次进入可视树）时才会
        // 重新录制显示列表；显示列表仍然有效时只把已有的 RenderNode 合成进
        // 当前显示列表（canvas.drawRenderNode），不会再次进入 child.draw()。
        //
        // VM 中每个拥有自绘（onDraw / dispatchDraw 覆写）或前景 Drawable 的
        // View 都是独立的显示列表捕获站点（SelectiveGuestDraw），只有脏站点
        // 才重新调用 view.draw(Canvas) 录制；其余节点由宿主按 Snapshot 里的
        // 显示列表属性直接合成。因此这里不再递归调用 child.draw —— 否则父容器
        // 一次 invalidate 就会让整棵子树在解释器里重跑 View.draw 链路（滚动时
        // 单张卡片数百毫秒），且子节点自身的录制还会在站点循环里重复执行一次。
        return true;
    }

    private native void nativePushOverlaySuppress(Canvas canvas);
    private native void nativePopOverlaySuppress(Canvas canvas);

    public View getChildAt(int index) {
        if (mChildren == null || index < 0 || index >= mChildren.length) return null;
        return mChildren[index];
    }

    public int indexOfChild(View child) {
        if (mChildren == null) return -1;
        for (int i = 0; i < mChildren.length; i++) {
            if (mChildren[i] == child) return i;
        }
        return -1;
    }

    public void addView(View child) {
        addView(child, -1);
    }

    // AOSP ViewGroup.addViewInner 的最小等价面：只改 mChildren/mParent/LP，
    // 不再虚派发 addView(View, int)。TabLayout 等子类覆写了 2 参 addView
    // 用于“只收 TabItem”，其构造期内部 addView(tabStrip, 0, lp) 必须绕过
    // 该覆写，否则会把自己的内部容器当成 TabItem 拒绝。
    private void addViewInternal(View child, int index, LayoutParams params) {
        if (child == null) return;
        if (child == this) {
            
            return;
        }
        // AOSP addViewInner：child 已有父容器时不能静默再挂到新父（旧父仍保留引用
        // 会形成环/共享子树）。AOSP 对公开 addView 抛 IllegalStateException；VM 侧
        // 的窗口搬运/控件重挂路径依赖“先摘旧父再挂新父”，这里按 detach 语义处理。
        if (child.mParent != null && child.mParent != this) {
            
            if (child.mParent instanceof ViewGroup) {
                ((ViewGroup) child.mParent).removeView(child);
            } else {
                child.mParent = null;
            }
        }
        if (params != null) child.setLayoutParams(params);
        final int count = childCountInternal();
        if (index < 0 || index > count) index = count;
        View[] next = new View[count + 1];
        for (int i = 0; i < index; i++) next[i] = mChildren[i];
        next[index] = child;
        for (int i = index; i < count; i++) next[i + 1] = mChildren[i];
        mChildren = next;
        mChildrenCount = next.length;
        // AOSP 同形：登记父指针，View.isShown()/requestLayout() 都要沿它上溯。
        child.mParent = this;
        // AOSP ViewGroup.addViewInner：没有布局参数时取本容器的默认参数；
        // 已有 LP 但类型不被当前容器接受时，按 generateLayoutParams(LP) 转换
        // （ConstraintLayout 等强类型容器要求 ConstraintLayout$LayoutParams）。
        LayoutParams childParams = child.getLayoutParams();
        if (childParams == null) {
            LayoutParams dlp = generateDefaultLayoutParams();
            child.setLayoutParams(dlp);
        } else if (!checkLayoutParams(childParams)) {
            LayoutParams clp = generateLayoutParams(childParams);
            child.setLayoutParams(clp);
        }
        // AOSP addViewInner：新子项若加入已附着树，立即补发 attach/窗口可见性回调。
        // RecyclerView 等控件依赖 onAttachedToWindow 设置 mIsAttached，之后才会
        // 启动 ItemAnimator（否则 add 动画把 item alpha 置 0 后永远不会恢复）。
        if (isAttachedToWindow()) {
            child.dispatchAttachedToWindow();
        }
        onViewAdded(child);
        if (mOnHierarchyChangeListener != null) {
            mOnHierarchyChangeListener.onChildViewAdded(this, child);
        }
        // AOSP ViewGroup.addViewInner 尾部：结构变化标记整树布局/重绘脏，
        // 由下一帧 traversal 产出新场景。缺了它，运行期 addView（广告浮层、
        // 动态卡片等）永远不会在屏幕上出现。
        requestLayout();
        invalidate();
    }

    @Override
    protected void dispatchVisibilityAggregatedChildren(boolean visible) {
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            View child = mChildren[i];
            if (child != null) child.dispatchVisibilityAggregated(visible);
        }
    }

    @Override
    void dispatchAttachedToWindow() {
        boolean wasAttached = isAttachedToWindow();
        super.dispatchAttachedToWindow();
        if (wasAttached) return;
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            if (mChildren[i] != null) mChildren[i].dispatchAttachedToWindow();
        }
    }

    @Override
    void dispatchDetachedFromWindow() {
        boolean wasAttached = isAttachedToWindow();
        super.dispatchDetachedFromWindow();
        if (!wasAttached) return;
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            if (mChildren[i] != null) mChildren[i].dispatchDetachedFromWindow();
        }
    }

    public void addView(View child, int index) {
        addViewInternal(child, index, null);
    }

    public void addView(View child, LayoutParams params) {
        addView(child, -1, params);
    }

    public void addView(View child, int index, LayoutParams params) {
        addViewInternal(child, index, params);
    }

    /** AOSP ViewGroup.addViewInLayout：测量期加入子视图，不触发重新布局遍历。 */
    protected boolean addViewInLayout(View child, int index, LayoutParams params) {
        return addViewInLayout(child, index, params, false);
    }

    protected boolean addViewInLayout(View child, int index, LayoutParams params,
                                      boolean preventRequestLayout) {
        if (child == null) return false;
        if (child.mParent != null && child.mParent != this) {
            if (child.mParent instanceof ViewGroup) {
                ((ViewGroup) child.mParent).detachViewFromParent(child);
            } else {
                child.mParent = null;
            }
        }
        addViewInternal(child, index, params);
        if (preventRequestLayout) {
            // addViewInternal 已 requestLayout；AOSP 在 preventRequestLayout 时只保持
            // child 尺寸/布局状态，父容器仍允许下一帧正常 traversal。这里保留请求即可。
        }
        return true;
    }

    /** AOSP ViewGroup.cleanupLayoutState：清除子视图的 FORCE_LAYOUT 标志。 */
    public void cleanupLayoutState(View child) {
        if (child != null) {
            child.mLayoutRequested = false;
        }
    }

    public void addView(View child, int width, int height) {
        if (child == null) return;
        LayoutParams params = generateDefaultLayoutParams();
        params.width = width;
        params.height = height;
        addView(child, params);
    }

    /** AOSP ViewGroup.removeViewInLayout：ViewStub 原位替换时使用。 */
    public void removeViewInLayout(View view) {
        removeView(view);
    }

    public void removeView(View child) {
        int index = indexOfChild(child);
        if (index < 0) return;
        final int count = childCountInternal();
        View[] next = new View[count - 1];
        for (int i = 0; i < index; i++) next[i] = mChildren[i];
        for (int i = index + 1; i < count; i++) next[i - 1] = mChildren[i];
        mChildren = next;
        mChildrenCount = next.length;
        if (child.isAttachedToWindow()) {
            child.dispatchDetachedFromWindow();
        }
        child.mParent = null;
        onViewRemoved(child);
        if (mOnHierarchyChangeListener != null) {
            mOnHierarchyChangeListener.onChildViewRemoved(this, child);
        }
        requestLayout();
        invalidate();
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
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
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
        final int count = childCountInternal();
        if (index < 0 || index > count) index = count;
        int existing = indexOfChild(child);
        if (existing >= 0) {
            // 已在本容器：按 AOSP addInArray 语义调整到目标位置。
            if (existing == index) {
                if (params != null) child.setLayoutParams(params);
                child.mParent = this;
                return;
            }
            removeFromArray(existing);
            if (existing < index) index--;
        } else if (child.mParent != null && child.mParent != this) {
            // AOSP：attachViewToParent 要求 child 无父；防御性从旧父摘除，避免脏指针。
            if (child.mParent instanceof ViewGroup) {
                ((ViewGroup) child.mParent).removeView(child);
            }
        }
        if (params != null) child.setLayoutParams(params);
        View[] next = new View[count + 1];
        // 重新计算插入位置（可能在上面调整过）
        final int cur = childCountInternal();
        if (index < 0 || index > cur) index = cur;
        for (int i = 0; i < index; i++) next[i] = mChildren[i];
        next[index] = child;
        for (int i = index; i < cur; i++) next[i + 1] = mChildren[i];
        mChildren = next;
        mChildrenCount = next.length;
        child.mParent = this;
    }

    private void removeFromArray(int index) {
        final int count = childCountInternal();
        if (index < 0 || index >= count) return;
        View child = mChildren[index];
        View[] next = new View[count - 1];
        for (int i = 0; i < index; i++) next[i] = mChildren[i];
        for (int i = index + 1; i < count; i++) next[i - 1] = mChildren[i];
        mChildren = next;
        mChildrenCount = next.length;
        if (child != null) child.mParent = null;
    }

    /** AOSP 同形：仅从子视图数组摘除并清父指针，不触发 detachFromWindow/onViewRemoved。 */
    void detachViewFromParent(View child) {
        if (child == null) return;
        int index = indexOfChild(child);
        if (index >= 0) removeFromArray(index);
        else child.mParent = null;
    }

    void detachViewFromParent(int index) {
        if (index < 0 || index >= childCountInternal()) return;
        removeFromArray(index);
    }

    void detachAllViewsFromParent() {
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            if (mChildren[i] != null) mChildren[i].mParent = null;
        }
        mChildren = new View[0];
        mChildrenCount = 0;
    }

    public void onViewAdded(View child) {
    }

    public void onViewRemoved(View child) {
    }

    public void removeViewAt(int index) {
        View child = getChildAt(index);
        if (child != null) removeView(child);
    }

    public void removeAllViews() {
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            View child = mChildren[i];
            if (child == null) continue;
            if (child.isAttachedToWindow()) {
                child.dispatchDetachedFromWindow();
            }
            child.mParent = null;
            onViewRemoved(child);
            if (mOnHierarchyChangeListener != null) {
                mOnHierarchyChangeListener.onChildViewRemoved(this, child);
            }
        }
        mChildren = new View[0];
        mChildrenCount = 0;
        requestLayout();
        invalidate();
    }

    /** AOSP 同形：子视图可见性变化（View.setVisibility 回调入口）。 */
    void onChildVisibilityChanged(View child, int visibility) {
    }

    /** AOSP 同形：把子视图提到末尾（View.bringToFront 回调入口）。 */
    @Override
    public void bringChildToFront(View child) {
        int index = indexOfChild(child);
        final int count = childCountInternal();
        if (index < 0 || index == count - 1) return;
        View[] next = new View[count];
        int at = 0;
        for (int i = 0; i < count; i++) {
            if (i == index) continue;
            next[at++] = mChildren[i];
        }
        next[at] = child;
        mChildren = next;
        mChildrenCount = next.length;
        requestLayout();
        invalidate();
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
        View root = getRootView();
        return focusSearchInRoot(root, focused, direction);
    }

    @Override
    public View findFocus() {
        if (isFocused()) return this;
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            View child = mChildren[i];
            if (child == null) continue;
            View focused = child.findFocus();
            if (focused != null) return focused;
        }
        return null;
    }

    @Override
    public void addFocusables(ArrayList<View> views, int direction, int focusableMode) {
        if (views == null || getVisibility() != VISIBLE) return;
        final int count = childCountInternal();
        for (int i = 0; i < count; i++) {
            View child = mChildren[i];
            if (child != null) child.addFocusables(views, direction, focusableMode);
        }
        if (isFocusable()) {
            super.addFocusables(views, direction, focusableMode);
        }
    }

    private static void collectFocusables(View view, ArrayList<View> out) {
        if (view == null || view.getVisibility() != VISIBLE) return;
        if (view.isFocusable() && view.isEnabled()) out.add(view);
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                collectFocusables(group.getChildAt(i), out);
            }
        }
    }

    private static View findViewWithId(View view, int id) {
        if (view == null || id == View.NO_ID || id == 0) return null;
        if (view.getId() == id) return view;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                View found = findViewWithId(group.getChildAt(i), id);
                if (found != null) return found;
            }
        }
        return null;
    }

    private static boolean isAncestorOf(View ancestor, View view) {
        if (ancestor == null || view == null) return false;
        ViewParent parent = view.getParent();
        while (parent instanceof View) {
            if (parent == ancestor) return true;
            parent = ((View) parent).getParent();
        }
        return false;
    }

    private static void boundsInRoot(View view, int[] out) {
        int left = 0;
        int top = 0;
        View current = view;
        while (current != null) {
            left += current.getLeft();
            top += current.getTop();
            ViewParent parent = current.getParent();
            if (parent instanceof View) {
                View p = (View) parent;
                left -= p.getScrollX();
                top -= p.getScrollY();
                current = p;
            } else {
                current = null;
            }
        }
        out[0] = left;
        out[1] = top;
        out[2] = left + view.getWidth();
        out[3] = top + view.getHeight();
    }

    private static View focusSearchInRoot(View root, View focused, int direction) {
        ArrayList<View> focusables = new ArrayList<>();
        collectFocusables(root, focusables);
        if (focusables.isEmpty()) return null;

        if (focused != null) {
            int explicitId = 0;
            switch (direction) {
                case View.FOCUS_UP: explicitId = focused.getNextFocusUpId(); break;
                case View.FOCUS_DOWN: explicitId = focused.getNextFocusDownId(); break;
                case View.FOCUS_LEFT: explicitId = focused.getNextFocusLeftId(); break;
                case View.FOCUS_RIGHT: explicitId = focused.getNextFocusRightId(); break;
                case View.FOCUS_FORWARD: explicitId = focused.getNextFocusForwardId(); break;
                default: break;
            }
            if (explicitId != 0 && explicitId != View.NO_ID) {
                View explicit = findViewWithId(root, explicitId);
                if (explicit != null && explicit != focused
                        && !isAncestorOf(explicit, focused) && explicit.isShown()
                        && explicit.isFocusable() && explicit.isEnabled()) {
                    return explicit;
                }
            }
        }

        // 滚动容器本身获得焦点时，方向键应先把焦点交给可见的内容，
        // 而不是按容器中心跳到容器外的底栏或旁边的控件。滚动容器的
        // 中心通常落在内容上方，几何搜索会直接跳过海报/卡片。
        if (focused instanceof ViewGroup && isScrollContainer(focused)) {
            boolean scrollAxis = focused instanceof android.widget.HorizontalScrollView
                    ? (direction == View.FOCUS_LEFT || direction == View.FOCUS_RIGHT)
                    : (direction == View.FOCUS_UP || direction == View.FOCUS_DOWN);
            if (scrollAxis) {
                View first = enterScrollContainer((ViewGroup) focused, direction);
                return first;
            }
        }

        if (focused == null) return focusables.get(0);

        if (direction == View.FOCUS_FORWARD || direction == View.FOCUS_BACKWARD) {
            ArrayList<View> order = new ArrayList<>();
            for (View view : focusables) {
                if (!isAncestorOf(view, focused)) order.add(view);
            }
            if (order.isEmpty()) return null;
            int index = order.indexOf(focused);
            if (index < 0) return order.get(0);
            if (direction == View.FOCUS_FORWARD) {
                return index + 1 < order.size() ? order.get(index + 1) : null;
            }
            return index > 0 ? order.get(index - 1) : null;
        }

        int[] current = new int[4];
        boundsInRoot(focused, current);
        float currentX = (current[0] + current[2]) * 0.5f;
        float currentY = (current[1] + current[3]) * 0.5f;
        View best = null;
        float bestScore = Float.MAX_VALUE;
        for (View candidate : focusables) {
            if (candidate == focused || isAncestorOf(candidate, focused)
                    || !candidate.isShown()) {
                continue;
            }
            int[] rect = new int[4];
            boundsInRoot(candidate, rect);
            float x = (rect[0] + rect[2]) * 0.5f;
            float y = (rect[1] + rect[3]) * 0.5f;
            float dx = x - currentX;
            float dy = y - currentY;
            boolean inDirection = false;
            boolean overlap = false;
            float major = 0f;
            float minor = 0f;
            switch (direction) {
                case View.FOCUS_UP:
                    inDirection = dy < -1f;
                    major = -dy;
                    minor = Math.abs(dx);
                    overlap = Math.min(current[2], rect[2]) > Math.max(current[0], rect[0]);
                    break;
                case View.FOCUS_DOWN:
                    inDirection = dy > 1f;
                    major = dy;
                    minor = Math.abs(dx);
                    overlap = Math.min(current[2], rect[2]) > Math.max(current[0], rect[0]);
                    break;
                case View.FOCUS_LEFT:
                    inDirection = dx < -1f;
                    major = -dx;
                    minor = Math.abs(dy);
                    overlap = Math.min(current[3], rect[3]) > Math.max(current[1], rect[1]);
                    break;
                case View.FOCUS_RIGHT:
                    inDirection = dx > 1f;
                    major = dx;
                    minor = Math.abs(dy);
                    overlap = Math.min(current[3], rect[3]) > Math.max(current[1], rect[1]);
                    break;
                default:
                    break;
            }
            if (!inDirection) continue;
            float score = major + (overlap ? minor * 0.25f : minor * 2f);
            if (score < bestScore) {
                bestScore = score;
                best = candidate;
            }
        }
        return best;
    }

    private static boolean isScrollContainer(View view) {
        return view instanceof android.widget.ScrollView
                || view instanceof android.widget.HorizontalScrollView;
    }

    private static View enterScrollContainer(ViewGroup container, int direction) {
        boolean horizontal = container instanceof android.widget.HorizontalScrollView;
        boolean enter;
        if (horizontal) {
            enter = direction == View.FOCUS_LEFT || direction == View.FOCUS_RIGHT;
        } else {
            enter = direction == View.FOCUS_UP || direction == View.FOCUS_DOWN;
        }
        if (!enter) return null;

        int[] viewport = new int[4];
        boundsInRoot(container, viewport);
        ArrayList<View> children = new ArrayList<>();
        ArrayList<View> visible = new ArrayList<>();
        ArrayList<int[]> visibleRects = new ArrayList<>();
        for (int i = 0; i < container.getChildCount(); i++) {
            collectFocusables(container.getChildAt(i), children);
        }
        for (View candidate : children) {
            if (!candidate.isShown()) continue;
            int[] rect = new int[4];
            boundsInRoot(candidate, rect);
            boolean intersects =
                    Math.min(viewport[2], rect[2]) > Math.max(viewport[0], rect[0])
                            && Math.min(viewport[3], rect[3]) > Math.max(viewport[1], rect[1]);
            if (!intersects) continue;
            visible.add(candidate);
            visibleRects.add(rect);
        }
        if (visible.isEmpty()) return null;

        // The app asks focusSearch() on the scroll viewport even while one of its
        // children owns focus. In that case continue from that child; otherwise a
        // partly visible button at the top would keep pulling focus back to itself
        // and the viewport would never scroll to the next row of cards.
        View focusedChild = container.findFocus();
        if (focusedChild == container) focusedChild = null;
        if (focusedChild != null) {
            int[] current = new int[4];
            boundsInRoot(focusedChild, current);
            float currentX = (current[0] + current[2]) * 0.5f;
            float currentY = (current[1] + current[3]) * 0.5f;
            View best = null;
            float bestScore = Float.MAX_VALUE;
            for (int i = 0; i < visible.size(); i++) {
                View candidate = visible.get(i);
                if (candidate == focusedChild) continue;
                int[] rect = visibleRects.get(i);
                float x = (rect[0] + rect[2]) * 0.5f;
                float y = (rect[1] + rect[3]) * 0.5f;
                float dx = x - currentX;
                float dy = y - currentY;
                boolean inDirection = false;
                boolean overlap = false;
                float major = 0f;
                float minor = 0f;
                switch (direction) {
                    case View.FOCUS_UP:
                        inDirection = dy < -1f;
                        major = -dy;
                        minor = Math.abs(dx);
                        overlap = Math.min(current[2], rect[2]) > Math.max(current[0], rect[0]);
                        break;
                    case View.FOCUS_DOWN:
                        inDirection = dy > 1f;
                        major = dy;
                        minor = Math.abs(dx);
                        overlap = Math.min(current[2], rect[2]) > Math.max(current[0], rect[0]);
                        break;
                    case View.FOCUS_LEFT:
                        inDirection = dx < -1f;
                        major = -dx;
                        minor = Math.abs(dy);
                        overlap = Math.min(current[3], rect[3]) > Math.max(current[1], rect[1]);
                        break;
                    case View.FOCUS_RIGHT:
                        inDirection = dx > 1f;
                        major = dx;
                        minor = Math.abs(dy);
                        overlap = Math.min(current[3], rect[3]) > Math.max(current[1], rect[1]);
                        break;
                    default:
                        break;
                }
                if (!inDirection) continue;
                float score = major + (overlap ? minor * 0.25f : minor * 2f);
                if (score < bestScore) {
                    bestScore = score;
                    best = candidate;
                }
            }
            return best;
        }

        View best = null;
        int[] bestRect = null;
        for (int i = 0; i < visible.size(); i++) {
            View candidate = visible.get(i);
            int[] rect = visibleRects.get(i);
            if (best == null) {
                best = candidate;
                bestRect = rect;
                continue;
            }
            boolean better;
            if (horizontal) {
                if (direction == View.FOCUS_RIGHT) {
                    better = rect[0] < bestRect[0];
                } else {
                    better = rect[2] > bestRect[2];
                }
            } else if (direction == View.FOCUS_DOWN) {
                better = rect[1] < bestRect[1];
            } else {
                better = rect[3] > bestRect[3];
            }
            if (better) {
                best = candidate;
                bestRect = rect;
            }
        }
        return best;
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

    // ================= AOSP ViewGroup touch dispatch =================

    /** AOSP ViewGroup.FLAG_DISALLOW_INTERCEPT */
    private static final int FLAG_DISALLOW_INTERCEPT = 0x80000;

    private int mGroupFlags = FLAG_CLIP_CHILDREN | FLAG_CLIP_TO_PADDING;
    private TouchTarget mFirstTouchTarget;

    private static final class TouchTarget {
        View child;
        TouchTarget next;
        int pointerIdBits;

        static TouchTarget obtain(View child, int pointerIdBits) {
            TouchTarget t = new TouchTarget();
            t.child = child;
            t.pointerIdBits = pointerIdBits;
            return t;
        }
    }

    private static final int ALL_POINTER_ID_BITS = 0xffffffff;

    @Override
    public void requestDisallowInterceptTouchEvent(boolean disallowIntercept) {
        if (disallowIntercept == ((mGroupFlags & FLAG_DISALLOW_INTERCEPT) != 0)) {
            // We're already in this state, assume our ancestors are too
            return;
        }
        if (disallowIntercept) {
            mGroupFlags |= FLAG_DISALLOW_INTERCEPT;
        } else {
            mGroupFlags &= ~FLAG_DISALLOW_INTERCEPT;
        }
        // Pass it up to our parent
        if (mParent != null) {
            mParent.requestDisallowInterceptTouchEvent(disallowIntercept);
        }
    }

    public boolean onInterceptTouchEvent(MotionEvent ev) {
        return false;
    }

    /**
     * AOSP ViewGroup 语义：默认返回 true，可点击控件/滚动容器通过该方法决定是否延迟
     * 子视图的 pressed 态反馈。AndroidComposeView 在触摸分发路径中调用它；缺失会让
     * compose 触摸协程抛 NoSuchMethodError 并取消 Recomposer。
     */
    protected boolean shouldDelayChildPressedState() {
        return true;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        return super.onTouchEvent(event);
    }

    private void clearTouchTargets() {
        TouchTarget target = mFirstTouchTarget;
        while (target != null) {
            TouchTarget next = target.next;
            target.child = null;
            target.next = null;
            target = next;
        }
        mFirstTouchTarget = null;
    }

    private void cancelAndClearTouchTargets(MotionEvent event) {
        if (mFirstTouchTarget != null) {
            boolean syntheticAction = false;
            if (event == null) {
                syntheticAction = true;
                long now = android.os.SystemClock.uptimeMillis();
                event = MotionEvent.obtain(now, now, MotionEvent.ACTION_CANCEL, 0.0f, 0.0f, 0);
            }
            for (TouchTarget target = mFirstTouchTarget; target != null; target = target.next) {
                resetCancelNextUpFlag(target.child);
                dispatchTransformedTouchEvent(event, true, target.child);
            }
            if (syntheticAction) {
                event.recycle();
            }
            clearTouchTargets();
        }
    }

    private void resetTouchState() {
        clearTouchTargets();
        resetCancelNextUpFlag(this);
        mGroupFlags &= ~FLAG_DISALLOW_INTERCEPT;
    }

    private static boolean resetCancelNextUpFlag(View view) {
        if (view != null && view.mCancelNextUpEvent) {
            view.mCancelNextUpEvent = false;
            return true;
        }
        return false;
    }

    /**
     * 把父坐标系事件变换到 child 本地坐标并派发。
     * child==null 时按 AOSP 语义交给 super.dispatchTouchEvent（即本容器自身）。
     */
    private boolean dispatchTransformedTouchEvent(MotionEvent event, boolean cancel, View child) {
        final int oldAction = event.getAction();
        boolean handled;
        if (cancel || oldAction == MotionEvent.ACTION_CANCEL) {
            event.setAction(MotionEvent.ACTION_CANCEL);
            if (child == null) {
                handled = super.dispatchTouchEvent(event);
            } else {
                handled = child.dispatchTouchEvent(event);
            }
            event.setAction(oldAction);
            return handled;
        }
        if (child == null) {
            return super.dispatchTouchEvent(event);
        }
        final float offsetX = mScrollX - child.mLeft - child.mTranslationX;
        final float offsetY = mScrollY - child.mTop - child.mTranslationY;
        if (offsetX != 0.0f || offsetY != 0.0f) {
            event.offsetLocation(offsetX, offsetY);
        }
        handled = child.dispatchTouchEvent(event);
        if (offsetX != 0.0f || offsetY != 0.0f) {
            event.offsetLocation(-offsetX, -offsetY);
        }
        return handled;
    }

    private boolean isTransformedTouchPointInView(float x, float y, View child) {
        final float localX = x + mScrollX - child.mLeft - child.mTranslationX;
        final float localY = y + mScrollY - child.mTop - child.mTranslationY;
        return child.pointInView(localX, localY);
    }

    private TouchTarget getTouchTarget(View child) {
        for (TouchTarget target = mFirstTouchTarget; target != null; target = target.next) {
            if (target.child == child) return target;
        }
        return null;
    }

    private void addTouchTarget(View child, int pointerIdBits) {
        TouchTarget target = TouchTarget.obtain(child, pointerIdBits);
        target.next = mFirstTouchTarget;
        mFirstTouchTarget = target;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        final int action = ev.getAction();
        final int actionMasked = action & MotionEvent.ACTION_MASK;

        // Handle initial down.
        if (actionMasked == MotionEvent.ACTION_DOWN) {
            cancelAndClearTouchTargets(ev);
            resetTouchState();
        }

        // Check for interception.
        final boolean intercepted;
        boolean alreadyDispatchedToNewTouchTarget = false;
        if (actionMasked == MotionEvent.ACTION_DOWN || mFirstTouchTarget != null) {
            final boolean disallowIntercept = (mGroupFlags & FLAG_DISALLOW_INTERCEPT) != 0;
            if (!disallowIntercept) {
                intercepted = onInterceptTouchEvent(ev);
                if (getClass().getName().contains("RootView")) {
                    String extra = "";
                    try {
                        java.lang.reflect.Method im = getClass().getMethod("onInterceptTouchEvent", MotionEvent.class);
                        extra += " decl=" + im.getDeclaringClass().getName();
                    } catch (Throwable t) { extra += " mErr=" + t; }
                    for (String fn : new String[]{"mIsAttachedToInstance", "mJSTouchDispatcher", "mReactInstanceManager", "mCommonDispatchTouchListener"}) {
                        try {
                            java.lang.reflect.Field f = null;
                            for (Class<?> c = getClass(); c != null && f == null; c = c.getSuperclass()) {
                                try { f = c.getDeclaredField(fn); } catch (NoSuchFieldException e) {}
                            }
                            if (f != null) {
                                f.setAccessible(true);
                                Object v = f.get(this);
                                extra += " " + fn + "=" + (v == null ? "null" : (v instanceof Boolean ? v : v.getClass().getName()));
                            } else extra += " " + fn + "=NOFIELD";
                        } catch (Throwable t) { extra += " " + fn + "=ERR:" + t; }
                    }
                    try {
                        Object rim = null;
                        java.lang.reflect.Field frim = null;
                        for (Class<?> c = getClass(); c != null && frim == null; c = c.getSuperclass()) {
                            try { frim = c.getDeclaredField("mReactInstanceManager"); } catch (NoSuchFieldException e) {}
                        }
                        if (frim != null) { frim.setAccessible(true); rim = frim.get(this); }
                        Object ctx = null;
                        if (rim != null) {
                            java.lang.reflect.Method gm = rim.getClass().getMethod("getCurrentReactContext");
                            ctx = gm.invoke(rim);
                        }
                        extra += " curCtx=" + (ctx == null ? "null" : ctx.getClass().getName());
                        Object uiType = null;
                        try {
                            java.lang.reflect.Method gumt = null;
                            for (java.lang.reflect.Method mm : getClass().getMethods()) {
                                if (mm.getName().equals("getUIManagerType")) { gumt = mm; break; }
                            }
                            if (gumt != null) uiType = gumt.invoke(this);
                        } catch (Throwable tt) { extra += " uiTypeErr=" + tt; }
                        extra += " uiType=" + uiType;
                        if (ctx != null) {
                            Class<?> uh = Class.forName("com.facebook.react.uimanager.UIManagerHelper");
                            for (java.lang.reflect.Method mm : uh.getMethods()) {
                                if (mm.getName().equals("getUIManager") && mm.getParameterCount() == 2) {
                                    Object um = mm.invoke(null, ctx, uiType);
                                    extra += " uiMgr=" + (um == null ? "null" : um.getClass().getName());
                                    if (um != null) {
                                        Object ed = null;
                                        try { ed = um.getClass().getMethod("getEventDispatcher").invoke(um); } catch (Throwable tt) { extra += " edErr=" + tt; }
                                        extra += " ed=" + (ed == null ? "null" : ed.getClass().getName());
                                        if (ed != null) {
                                            for (String fn : new String[]{"mHasDispatchScheduled", "mEventsToDispatchSize", "mIsPosted"}) {
                                                try {
                                                    java.lang.reflect.Field ff = ed.getClass().getDeclaredField(fn);
                                                    ff.setAccessible(true);
                                                    extra += " " + fn + "=" + ff.get(ed);
                                                } catch (Throwable tt) { extra += " " + fn + "=NA"; }
                                            }
                                            try {
                                                java.lang.reflect.Field fc = ed.getClass().getDeclaredField("mCurrentFrameCallback");
                                                fc.setAccessible(true);
                                                Object cb = fc.get(ed);
                                                java.lang.reflect.Field fp = cb.getClass().getDeclaredField("mIsPosted");
                                                fp.setAccessible(true);
                                                extra += " cbPosted=" + fp.get(cb);
                                            } catch (Throwable tt) { extra += " cbPosted=NA"; }
                                            try {
                                                java.lang.reflect.Field fs = ed.getClass().getDeclaredField("mEventStaging");
                                                fs.setAccessible(true);
                                                Object st = fs.get(ed);
                                                extra += " staging=" + (((java.util.List<?>) st).size());
                                            } catch (Throwable tt) { extra += " staging=NA"; }
                                        }
                                    }
                                    break;
                                }
                            }
                        }
                    } catch (Throwable tt) { extra += " ctxErr=" + tt; }
                    android.util.Log.i("NestTouchTrace", "RootView.intercept " + getClass().getName() + " -> " + intercepted + extra);
                }
                ev.setAction(action); // restore action in case it was changed
            } else {
                intercepted = false;
            }
        } else {
            // There are no touch targets and this action is not an initial down
            // so this view group continues to intercept touches.
            intercepted = true;
        }

        // Check for cancelation.
        final boolean canceled = resetCancelNextUpFlag(this)
                || actionMasked == MotionEvent.ACTION_CANCEL;

        boolean handled = false;
        boolean interceptedFinal = intercepted || canceled;

        if (!interceptedFinal && actionMasked == MotionEvent.ACTION_DOWN) {
            // Walk children from front (topmost) to back.
            final View[] children = mChildren;
            final int count = mChildrenCount;
            for (int i = count - 1; i >= 0; i--) {
                final View child = children[i];
                if (child == null || child.mVisibility != VISIBLE) continue;
                if (!isTransformedTouchPointInView(ev.getX(), ev.getY(), child)) continue;
                TouchTarget newTouchTarget = getTouchTarget(child);
                if (newTouchTarget != null) {
                    continue; // 已有目标的 child 不重复抢
                }
                if (dispatchTransformedTouchEvent(ev, false, child)) {
                    android.util.Log.i("NestTouchTrace", "Group.hit " + getClass().getName()
                            + " -> " + child.getClass().getName());
                    addTouchTarget(child, ALL_POINTER_ID_BITS);
                    alreadyDispatchedToNewTouchTarget = true;
                    handled = true;
                    break;
                }
            }
        }

        if (mFirstTouchTarget == null) {
            // No touch targets so treat this as an ordinary view.
            handled = dispatchTransformedTouchEvent(ev, canceled, null) || handled;
        } else {
            TouchTarget predecessor = null;
            TouchTarget target = mFirstTouchTarget;
            while (target != null) {
                final TouchTarget next = target.next;
                if (alreadyDispatchedToNewTouchTarget && target == mFirstTouchTarget) {
                    handled = true;
                } else {
                    final boolean cancelChild = resetCancelNextUpFlag(target.child) || interceptedFinal;
                    if (dispatchTransformedTouchEvent(ev, cancelChild, target.child)) {
                        handled = true;
                    }
                    if (cancelChild) {
                        if (predecessor == null) {
                            mFirstTouchTarget = next;
                        } else {
                            predecessor.next = next;
                        }
                        target.child = null;
                        target.next = null;
                        target = null;
                        continue;
                    }
                }
                predecessor = target;
                target = next;
            }
        }

        // Clean up after the event.
        if (canceled || actionMasked == MotionEvent.ACTION_UP) {
            resetTouchState();
        }
        return handled;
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

        /** AOSP 同形：无参构造（默认 WRAP_CONTENT）。androidx 子类的 super() 会落到这里。 */
        public LayoutParams() {
            this.width = WRAP_CONTENT;
            this.height = WRAP_CONTENT;
        }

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

        /** 与 AOSP R.styleable.ViewGroup_Layout 同序：0=layout_width，1=layout_height。 */
        private static final int[] LAYOUT_ATTRIBUTES = new int[] {
            android.R.attr.layout_width, android.R.attr.layout_height };

        /**
         * AOSP 同形：从 XML 读 layout_width / layout_height。
         *
         * <p>此前这里是空构造，两个字段保持 int 默认值 0 —— 凡经 XML inflate 的
         * 子项都拿到 0x0 的布局参数，getChildMeasureSpec 直接下发 EXACTLY 0，
         * 测量结果恒为 0（实测 SearchView/NumberPicker/CalendarView 三个节点
         * bounds 一直 0,0,0,0，"高级控件"段整块空白）。
         */
        public LayoutParams(Context context, AttributeSet attrs) {
            this.width = WRAP_CONTENT;
            this.height = WRAP_CONTENT;
            if (context == null || attrs == null) return;
            android.content.res.TypedArray a =
                    context.obtainStyledAttributes(attrs, LAYOUT_ATTRIBUTES);
            this.width = a.getLayoutDimension(0, WRAP_CONTENT);
            this.height = a.getLayoutDimension(1, WRAP_CONTENT);
            a.recycle();
        }

        /** AOSP ViewGroup.LayoutParams：由 View.resolveLayoutParams 回调解析布局方向。 */
        public void resolveLayoutDirection(int layoutDirection) {
        }

        public void setLayoutDirection(int layoutDirection) {
        }

        public int getLayoutDirection() {
            return 0; // LAYOUT_DIRECTION_LTR
        }
    }

    // ---- AOSP 同形的 LayoutParams 工厂（FrameLayout 等子类会覆写）----

    /** AOSP ViewGroup.onSetLayoutParams：子 View setLayoutParams 后父容器回调。 */
    protected void onSetLayoutParams(View child, LayoutParams layoutParams) {
    }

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
        private int mLayoutDirection = -1;

        /** AOSP 同形：无参构造。 */
        public MarginLayoutParams() {
            super();
        }

        public MarginLayoutParams(int width, int height) {
            super(width, height);
        }

        public MarginLayoutParams(MarginLayoutParams source) {
            super(source);
        }

        public MarginLayoutParams(LayoutParams source) {
            super(source);
        }

        private static final int[] MARGIN_ATTRIBUTES = new int[] {
            android.R.attr.layout_margin,
            android.R.attr.layout_marginLeft,
            android.R.attr.layout_marginTop,
            android.R.attr.layout_marginRight,
            android.R.attr.layout_marginBottom,
            android.R.attr.layout_marginStart,
            android.R.attr.layout_marginEnd,
            android.R.attr.layout_marginHorizontal,
            android.R.attr.layout_marginVertical
        };

        public MarginLayoutParams(Context context, AttributeSet attrs) {
            super(context, attrs);
            if (context == null || attrs == null) return;
            android.content.res.TypedArray a =
                    context.obtainStyledAttributes(attrs, MARGIN_ATTRIBUTES);
            int base = a.getDimensionPixelSize(0, 0);
            leftMargin = base;
            rightMargin = base;
            topMargin = base;
            bottomMargin = base;
            topMargin = a.getDimensionPixelSize(2, topMargin);
            rightMargin = a.getDimensionPixelSize(3, rightMargin);
            bottomMargin = a.getDimensionPixelSize(4, bottomMargin);
            leftMargin = a.getDimensionPixelSize(1, leftMargin);
            if (a.hasValue(7)) {
                int h = a.getDimensionPixelSize(7, 0);
                leftMargin = h;
                rightMargin = h;
            }
            if (a.hasValue(8)) {
                int v = a.getDimensionPixelSize(8, 0);
                topMargin = v;
                bottomMargin = v;
            }
            if (a.hasValue(5)) leftMargin = a.getDimensionPixelSize(5, leftMargin);
            if (a.hasValue(6)) rightMargin = a.getDimensionPixelSize(6, rightMargin);
            a.recycle();
        }

        public void setMargins(int left, int top, int right, int bottom) {
            leftMargin = left;
            topMargin = top;
            rightMargin = right;
            bottomMargin = bottom;
        }

        @Override
        public void resolveLayoutDirection(int layoutDirection) {
            final boolean isRtl = layoutDirection == 1; // View.LAYOUT_DIRECTION_RTL
            final boolean wasRtl = mLayoutDirection == 1;
            if (isRtl != wasRtl) {
                int left = leftMargin;
                leftMargin = rightMargin;
                rightMargin = left;
            }
            mLayoutDirection = layoutDirection;
        }

        @Override
        public void setLayoutDirection(int layoutDirection) {
            mLayoutDirection = layoutDirection;
        }

        @Override
        public int getLayoutDirection() {
            return mLayoutDirection;
        }
    }
}
