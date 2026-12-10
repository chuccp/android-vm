package android.view;

import android.animation.LayoutTransition;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.Bundle;
import android.util.AttributeSet;
import android.view.accessibility.AccessibilityEvent;
import android.view.animation.LayoutAnimationController;
import android.view.animation.Transformation;

import java.util.ArrayList;

/**
 * Guest-owned Android ViewGroup compiled by the runtime-lib module.
 *
 * <p>The child array and parent links retain the names consumed by the VM
 * snapshot and touch walkers. Child callbacks, layout-parameter coercion,
 * measurement helpers and traversal happen in guest Java.
 */
public abstract class ViewGroup extends View implements ViewParent, ViewManager {
    public static final int FOCUS_BEFORE_DESCENDANTS = 0x00020000;
    public static final int FOCUS_AFTER_DESCENDANTS = 0x00040000;
    public static final int FOCUS_BLOCK_DESCENDANTS = 0x00060000;

    public static final int LAYOUT_MODE_UNDEFINED = 0;
    public static final int LAYOUT_MODE_CLIP_BOUNDS = 1;
    public static final int LAYOUT_MODE_OPTICAL_BOUNDS = 2;

    public static final int PERSISTENT_NO_CACHE = 0x00000000;
    public static final int PERSISTENT_ANIMATION_CACHE = 0x00000001;
    public static final int PERSISTENT_SCROLLING_CACHE = 0x00000002;
    public static final int PERSISTENT_ALL_CACHES = 0x00000003;

    public static final int CLIP_TO_PADDING_MASK = 0;

    protected View[] mChildren = new View[0];

    private int mGroupFlags;
    private boolean mClipChildren = true;
    private boolean mClipToPadding = true;
    private boolean mAddStatesFromChildren;
    private boolean mChildrenDrawingOrderEnabled;
    private ViewGroupOverlay mViewGroupOverlay;
    private boolean mAlwaysDrawnWithCacheEnabled = true;
    private boolean mAnimationCacheEnabled = true;
    private boolean mTransitionGroup;
    private boolean mTouchscreenBlocksFocus;
    private boolean mStaticTransformationsEnabled;
    private boolean mTransitioning;
    private boolean mSplitMotionEvents;
    private boolean mSuppressLayout;
    private boolean mLayoutCalled;
    private boolean mChildrenDrawnWithCache;
    private int mNestedScrollAxes;
    private int mPersistentDrawingCache = PERSISTENT_SCROLLING_CACHE;
    private int mLayoutMode = LAYOUT_MODE_UNDEFINED;
    private int mDescendantFocusability = FOCUS_BEFORE_DESCENDANTS;
    private int mGroupFlagsTextDirection = TEXT_DIRECTION_INHERIT;
    private OnHierarchyChangeListener mOnHierarchyChangeListener;
    private LayoutAnimationController mLayoutAnimationController;
    private LayoutTransition mLayoutTransition;
    private android.view.animation.Animation.AnimationListener mLayoutAnimationListener;
    private View mFocusedChild;
    private final ArrayList<View> mDisappearingChildren = new ArrayList<>();

    public ViewGroup(Context context) {
        super(context);
        mClipChildren = true;
        mClipToPadding = true;
    }

    public ViewGroup(Context context, AttributeSet attrs) {
        this(context);
    }

    public ViewGroup(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public ViewGroup(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        this(context);
    }

    public void addView(View child) {
        addView(child, -1);
    }

    public void addView(View child, int index) {
        if (child == null) throw new IllegalArgumentException("Cannot add a null child view");
        LayoutParams params = child.getLayoutParams();
        if (params == null) {
            params = generateDefaultLayoutParams();
            if (params == null) {
                throw new IllegalArgumentException(
                        "generateDefaultLayoutParams() cannot return null");
            }
        }
        addView(child, index, params);
    }

    public void addView(View child, int width, int height) {
        LayoutParams params = new LayoutParams(width, height);
        addView(child, -1, params);
    }

    @Override
    public void addView(View child, LayoutParams params) {
        addView(child, -1, params);
    }

    public void addView(View child, int index, LayoutParams params) {
        if (child == null) throw new IllegalArgumentException("Cannot add a null child view");
        if (params == null) {
            params = child.getLayoutParams() != null
                    ? child.getLayoutParams() : generateDefaultLayoutParams();
        }
        addViewInner(child, index, params);
    }

    private void addViewInner(View child, int index, LayoutParams params) {
        if (mChildren == null) {
            mChildren = new View[0];
        }
        if (child.getParent() != null) {
            if (child.getParent() == this) {
                throw new IllegalStateException("The specified child already has a parent. "
                        + "You must call removeView() on the child's parent first.");
            }
            throw new IllegalStateException("The specified child already has a parent.");
        }
        if (!checkLayoutParams(params)) params = generateLayoutParams(params);
        if (mChildren == null) {
            mChildren = new View[0];
        }
        child.mLayoutParams = params;
        child.mParent = this;
        int count = mChildren.length;
        if (index < 0 || index > count) index = count;
        attachLayoutAnimationParameters(child, params, index, count + 1);
        View[] children = new View[count + 1];
        System.arraycopy(mChildren, 0, children, 0, index);
        children[index] = child;
        System.arraycopy(mChildren, index, children, index + 1, count - index);
        mChildren = children;
        onViewAdded(child);
        if (mOnHierarchyChangeListener != null) {
            mOnHierarchyChangeListener.onChildViewAdded(this, child);
        }
        if (isAttachedToWindow()) child.dispatchAttachedToWindow();
        requestLayout();
        invalidate();
    }

    public void addViewInLayout(View child, int index, LayoutParams params,
                                boolean preventRequestLayout) {
        if (child == null || child.getParent() != null) return;
        if (params == null) params = generateDefaultLayoutParams();
        if (!checkLayoutParams(params)) params = generateLayoutParams(params);
        child.mLayoutParams = params;
        child.mParent = this;
        if (index < 0 || index > getChildCount()) index = getChildCount();
        View[] children = new View[mChildren.length + 1];
        System.arraycopy(mChildren, 0, children, 0, index);
        children[index] = child;
        System.arraycopy(mChildren, index, children, index + 1,
                mChildren.length - index);
        mChildren = children;
        onViewAdded(child);
        if (mOnHierarchyChangeListener != null) {
            mOnHierarchyChangeListener.onChildViewAdded(this, child);
        }
        if (isAttachedToWindow()) child.dispatchAttachedToWindow();
        if (!preventRequestLayout) requestLayout();
        invalidate();
    }

    @Override
    public void updateViewLayout(View view, LayoutParams params) {
        if (view == null || params == null) {
            throw new IllegalArgumentException("view and params must not be null");
        }
        if (view.getParent() != this) {
            throw new IllegalArgumentException("Given view is not a child of this ViewGroup");
        }
        if (!checkLayoutParams(params)) params = generateLayoutParams(params);
        view.mLayoutParams = params;
        requestLayout();
        invalidate();
    }

    @Override
    public void removeView(View view) {
        int index = indexOfChild(view);
        if (index >= 0) removeViewAt(index);
    }

    public void removeViewInLayout(View view) {
        removeView(view);
    }

    public void removeViewsInLayout(int start, int count) {
        removeViews(start, count);
    }

    public void removeViewAt(int index) {
        if (index < 0 || index >= mChildren.length) return;
        View child = mChildren[index];
        removeFromArray(index, 1);
        child.mParent = null;
        child.dispatchDetachedFromWindow();
        if (mFocusedChild == child) mFocusedChild = null;
        onViewRemoved(child);
        if (mOnHierarchyChangeListener != null) {
            mOnHierarchyChangeListener.onChildViewRemoved(this, child);
        }
        requestLayout();
        invalidate();
    }

    public void removeViews(int start, int count) {
        if (start < 0 || count <= 0) return;
        for (int i = start + count - 1; i >= start; i--) removeViewAt(i);
    }

    public void attachViewToParent(View child, int index, LayoutParams params) {
        if (child == null || child.getParent() != null) return;
        if (mChildren == null) mChildren = new View[0];
        if (params == null) params = generateDefaultLayoutParams();
        if (!checkLayoutParams(params)) params = generateLayoutParams(params);
        child.mLayoutParams = params;
        child.mParent = this;
        if (index < 0 || index > mChildren.length) index = mChildren.length;
        View[] children = new View[mChildren.length + 1];
        System.arraycopy(mChildren, 0, children, 0, index);
        children[index] = child;
        System.arraycopy(mChildren, index, children, index + 1,
                mChildren.length - index);
        mChildren = children;
        if (mOnHierarchyChangeListener != null) {
            mOnHierarchyChangeListener.onChildViewAdded(this, child);
        }
        if (isAttachedToWindow()) child.dispatchAttachedToWindow();
    }

    public void detachViewFromParent(View child) {
        int index = indexOfChild(child);
        if (index < 0) return;
        child.mParent = null;
        removeFromArray(index, 1);
    }

    public void detachViewFromParent(int index) {
        if (index < 0 || index >= mChildren.length) return;
        mChildren[index].mParent = null;
        removeFromArray(index, 1);
    }

    public void detachViewsFromParent(int start, int count) {
        if (start < 0 || count <= 0) return;
        int end = Math.min(mChildren.length, start + count);
        for (int i = end - 1; i >= start; i--) detachViewFromParent(i);
    }

    public void detachAllViewsFromParent() {
        for (View child : mChildren) {
            if (child != null) child.mParent = null;
        }
        mChildren = new View[0];
    }

    public void removeDetachedView(View child, boolean animate) {
        detachViewFromParent(child);
        if (animate && mDisappearingChildren != null) mDisappearingChildren.add(child);
    }

    public void cleanupLayoutState(View child) {
        child.forceLayout();
    }

    public void clearDisappearingChildren() {
        mDisappearingChildren.clear();
        invalidate();
    }

    public void startViewTransition(View view) {
        if (view != null && view.getParent() == this
                && !mDisappearingChildren.contains(view)) {
            mDisappearingChildren.add(view);
        }
    }

    public void endViewTransition(View view) {
        mDisappearingChildren.remove(view);
        invalidate();
    }

    protected void debug(int depth) {
        android.util.Log.d("ViewGroup",
                "depth=" + depth + " class=" + getClass().getName()
                        + " children=" + getChildCount());
        for (View child : mChildren) {
            if (child instanceof ViewGroup) ((ViewGroup) child).debug(depth + 1);
        }
    }

    public void removeAllViews() {
        removeAllViewsInLayout();
    }

    public void removeAllViewsInLayout() {
        for (int i = mChildren.length - 1; i >= 0; i--) removeViewAt(i);
        mChildren = new View[0];
        mFocusedChild = null;
    }

    private void removeFromArray(int start, int count) {
        View[] children = new View[mChildren.length - count];
        System.arraycopy(mChildren, 0, children, 0, start);
        System.arraycopy(mChildren, start + count, children, start,
                mChildren.length - start - count);
        mChildren = children;
    }

    public void bringChildToFront(View child) {
        int index = indexOfChild(child);
        if (index < 0 || index == mChildren.length - 1) return;
        removeFromArray(index, 1);
        View[] children = new View[mChildren.length + 1];
        System.arraycopy(mChildren, 0, children, 0, mChildren.length);
        children[children.length - 1] = child;
        mChildren = children;
        invalidate();
    }

    public int getChildCount() {
        return mChildren == null ? 0 : mChildren.length;
    }

    public final int getGuestChildCount() {
        return mChildren == null ? 0 : mChildren.length;
    }

    public View getChildAt(int index) {
        return mChildren != null && index >= 0 && index < mChildren.length
                ? mChildren[index] : null;
    }

    public final View getGuestChildAt(int index) {
        return mChildren != null && index >= 0 && index < mChildren.length
                ? mChildren[index] : null;
    }

    public int indexOfChild(View child) {
        if (mChildren == null) return -1;
        for (int i = 0; i < mChildren.length; i++) {
            if (mChildren[i] == child) return i;
        }
        return -1;
    }

    public void onViewAdded(View child) {
    }

    public void onViewRemoved(View child) {
    }

    @Override
    public View findViewById(int id) {
        if (id == NO_ID) return null;
        if (getId() == id) return this;
        for (View child : mChildren) {
            View found = child.findViewById(id);
            if (found != null) return found;
        }
        return null;
    }

    @Override
    public <T extends View> T findViewWithTag(Object tag) {
        if (getTag() == tag) return (T) this;
        for (View child : mChildren) {
            T found = child.findViewWithTag(tag);
            if (found != null) return found;
        }
        return null;
    }

    @Override
    public void findViewsWithText(ArrayList<View> outViews, CharSequence searched,
                                  int flags) {
        super.findViewsWithText(outViews, searched, flags);
        for (View child : mChildren) {
            if (child != null) child.findViewsWithText(outViews, searched, flags);
        }
    }

    @Override
    public void addChildrenForAccessibility(ArrayList<View> outChildren) {
        for (View child : mChildren) {
            if (child != null && child.getVisibility() == VISIBLE) {
                if (child.getAccessibilityDelegate() != null) {
                    outChildren.add(child);
                } else {
                    child.addChildrenForAccessibility(outChildren);
                    if (child.isImportantForAccessibility()) outChildren.add(child);
                }
            }
        }
    }

    @Override
    public void saveHierarchyState(android.util.SparseArray<android.os.Parcelable> container) {
        super.saveHierarchyState(container);
        for (View child : mChildren) {
            if (child != null) child.saveHierarchyState(container);
        }
    }

    @Override
    public void restoreHierarchyState(android.util.SparseArray<android.os.Parcelable> container) {
        super.restoreHierarchyState(container);
        for (View child : mChildren) {
            if (child != null) child.restoreHierarchyState(container);
        }
    }

    protected void dispatchFreezeSelfOnly(
            android.util.SparseArray<android.os.Parcelable> container) {
        super.dispatchSaveInstanceState(container);
    }

    protected void dispatchThawSelfOnly(
            android.util.SparseArray<android.os.Parcelable> container) {
        super.dispatchRestoreInstanceState(container);
    }

    public void setOnHierarchyChangeListener(OnHierarchyChangeListener listener) {
        mOnHierarchyChangeListener = listener;
    }

    public boolean getClipChildren() { return mClipChildren; }
    public void setClipChildren(boolean clipChildren) { mClipChildren = clipChildren; invalidate(); }
    public boolean getClipToPadding() { return mClipToPadding; }
    public void setClipToPadding(boolean clipToPadding) { mClipToPadding = clipToPadding; invalidate(); }
    public boolean addStatesFromChildren() { return mAddStatesFromChildren; }
    public void setAddStatesFromChildren(boolean addsStates) { mAddStatesFromChildren = addsStates; }
    public boolean isChildrenDrawingOrderEnabled() { return mChildrenDrawingOrderEnabled; }
    public void setChildrenDrawingOrderEnabled(boolean enabled) { mChildrenDrawingOrderEnabled = enabled; }
    public boolean isAlwaysDrawnWithCacheEnabled() { return mAlwaysDrawnWithCacheEnabled; }
    public void setAlwaysDrawnWithCacheEnabled(boolean always) { mAlwaysDrawnWithCacheEnabled = always; }
    public boolean isAnimationCacheEnabled() { return mAnimationCacheEnabled; }
    public void setAnimationCacheEnabled(boolean enabled) { mAnimationCacheEnabled = enabled; }
    public int getPersistentDrawingCache() { return mPersistentDrawingCache; }
    public void setPersistentDrawingCache(int drawingCacheToKeep) { mPersistentDrawingCache = drawingCacheToKeep; }
    public int getLayoutMode() { return mLayoutMode; }
    public void setLayoutMode(int layoutMode) { mLayoutMode = layoutMode; requestLayout(); }
    public boolean isTransitionGroup() { return mTransitionGroup; }
    public void setTransitionGroup(boolean isTransitionGroup) { mTransitionGroup = isTransitionGroup; }
    public boolean getTouchscreenBlocksFocus() { return mTouchscreenBlocksFocus; }
    public void setTouchscreenBlocksFocus(boolean touchscreenBlocksFocus) { mTouchscreenBlocksFocus = touchscreenBlocksFocus; }
    public boolean isMotionEventSplittingEnabled() { return mSplitMotionEvents; }
    @Override
    public void setMotionEventSplittingEnabled(boolean split) { mSplitMotionEvents = split; }
    public boolean isStaticTransformationsEnabled() { return mStaticTransformationsEnabled; }
    public void setStaticTransformationsEnabled(boolean enabled) { mStaticTransformationsEnabled = enabled; }
    public boolean isTransitioning() { return mTransitioning; }
    public void setTransitioning(boolean transitioning) { mTransitioning = transitioning; }
    public boolean isLayoutSuppressed() { return mSuppressLayout; }
    public void suppressLayout(boolean suppress) {
        if (mSuppressLayout == suppress) return;
        mSuppressLayout = suppress;
        if (!suppress) requestLayout();
    }
    public boolean isChildrenDrawnWithCacheEnabled() { return mChildrenDrawnWithCache; }
    public void setChildrenDrawnWithCacheEnabled(boolean enabled) {
        mChildrenDrawnWithCache = enabled;
        invalidate();
    }
    public int getNestedScrollAxes() { return mNestedScrollAxes; }

    public void setLayoutAnimationListener(
            android.view.animation.Animation.AnimationListener listener) {
        mLayoutAnimationListener = listener;
    }

    public android.view.animation.Animation.AnimationListener getLayoutAnimationListener() {
        return mLayoutAnimationListener;
    }

    public void setLayoutAnimation(LayoutAnimationController controller) {
        mLayoutAnimationController = controller;
    }

    public LayoutAnimationController getLayoutAnimation() {
        return mLayoutAnimationController;
    }

    public void startLayoutAnimation() {
        if (mLayoutAnimationController != null) {
            mLayoutAnimationController.start(this);
        }
    }

    public void scheduleLayoutAnimation() {
        startLayoutAnimation();
    }

    protected void attachLayoutAnimationParameters(View child, LayoutParams params,
                                                  int index, int childrenCount) {
        android.view.animation.LayoutAnimationController.AnimationParameters animationParams =
                params.layoutAnimationParameters;
        if (animationParams == null) {
            animationParams =
                    new android.view.animation.LayoutAnimationController.AnimationParameters();
            params.layoutAnimationParameters = animationParams;
        }
        animationParams.count = childrenCount;
        animationParams.index = index;
    }

    public void setLayoutTransition(LayoutTransition transition) {
        mLayoutTransition = transition;
    }

    public LayoutTransition getLayoutTransition() {
        return mLayoutTransition;
    }

    public boolean shouldDelayChildPressedState() {
        return true;
    }

    public boolean onInterceptTouchEvent(MotionEvent ev) {
        return false;
    }

    public boolean onInterceptHoverEvent(MotionEvent event) {
        return false;
    }

    @Override
    public void propagateRequestedFrameRate(float frameRate, boolean propagate) {
        super.propagateRequestedFrameRate(frameRate, propagate);
        if (propagate) {
            for (View child : mChildren) {
                if (child != null) child.propagateRequestedFrameRate(frameRate, true);
            }
        }
    }

    @Override
    public android.window.OnBackInvokedDispatcher findOnBackInvokedDispatcherForChild(
            View child, View requester) {
        return null;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (!isEnabled()) return false;
        boolean intercepted = onInterceptTouchEvent(ev);
        if (!intercepted) {
            int action = ev.getActionMasked();
            int index = ev.getActionIndex();
            float x = ev.getX(index);
            float y = ev.getY(index);
            for (int i = mChildren.length - 1; i >= 0; i--) {
                View child = mChildren[i];
                if (child == null || child.getVisibility() != VISIBLE) continue;
                if (x >= child.getLeft() && x < child.getRight()
                        && y >= child.getTop() && y < child.getBottom()) {
                    if (child.dispatchTouchEvent(ev)) return true;
                }
            }
        }
        return super.dispatchTouchEvent(ev);
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        for (int i = 0; i < mChildren.length; i++) {
            View child = mChildren[i];
            if (child == null || child.getVisibility() != VISIBLE) continue;
            int save = canvas.save();
            canvas.translate(child.getLeft(), child.getTop());
            drawChild(canvas, child, getDrawingTime());
            canvas.restoreToCount(save);
        }
    }

    protected boolean drawChild(Canvas canvas, View child, long drawingTime) {
        child.draw(canvas);
        return true;
    }

    protected boolean canAnimate() {
        return mLayoutAnimationController != null && mChildren.length > 0;
    }

    protected void measureChildren(int widthMeasureSpec, int heightMeasureSpec) {
        for (View child : mChildren) {
            if (child != null && child.getVisibility() != GONE) {
                measureChild(child, widthMeasureSpec, heightMeasureSpec);
            }
        }
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (mChildren == null) mChildren = new View[0];
        for (View child : mChildren) {
            if (child != null) child.dispatchAttachedToWindow();
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        if (mChildren == null) mChildren = new View[0];
        for (View child : mChildren) {
            if (child != null) child.dispatchDetachedFromWindow();
        }
        super.onDetachedFromWindow();
        mDisappearingChildren.clear();
    }

    @Override
    public void dispatchWindowVisibilityChanged(int visibility) {
        super.dispatchWindowVisibilityChanged(visibility);
        for (View child : mChildren) {
            if (child != null) child.dispatchWindowVisibilityChanged(visibility);
        }
    }

    @Override
    public void dispatchConfigurationChanged(android.content.res.Configuration config) {
        super.dispatchConfigurationChanged(config);
        for (View child : mChildren) {
            if (child != null) child.dispatchConfigurationChanged(config);
        }
    }

    @Override
    protected void dispatchVisibilityChanged(View changedView, int visibility) {
        super.dispatchVisibilityChanged(changedView, visibility);
        for (View child : mChildren) {
            if (child != null) child.dispatchVisibilityChanged(changedView, visibility);
        }
    }

    @Override
    public void dispatchWindowInsetsAnimationPrepare(WindowInsetsAnimation animation) {
        super.dispatchWindowInsetsAnimationPrepare(animation);
        for (View child : mChildren) {
            if (child != null) child.dispatchWindowInsetsAnimationPrepare(animation);
        }
    }

    @Override
    public WindowInsetsAnimation.Bounds dispatchWindowInsetsAnimationStart(
            WindowInsetsAnimation animation, WindowInsetsAnimation.Bounds bounds) {
        WindowInsetsAnimation.Bounds result =
                super.dispatchWindowInsetsAnimationStart(animation, bounds);
        for (View child : mChildren) {
            if (child != null) {
                result = child.dispatchWindowInsetsAnimationStart(animation, result);
            }
        }
        return result;
    }

    @Override
    public WindowInsets dispatchWindowInsetsAnimationProgress(
            WindowInsets insets, java.util.List<WindowInsetsAnimation> runningAnimations) {
        WindowInsets result = super.dispatchWindowInsetsAnimationProgress(insets, runningAnimations);
        for (View child : mChildren) {
            if (child != null) {
                result = child.dispatchWindowInsetsAnimationProgress(result, runningAnimations);
            }
        }
        return result;
    }

    @Override
    public void dispatchWindowInsetsAnimationEnd(WindowInsetsAnimation animation) {
        super.dispatchWindowInsetsAnimationEnd(animation);
        for (View child : mChildren) {
            if (child != null) child.dispatchWindowInsetsAnimationEnd(animation);
        }
    }

    public long getDrawingTime() {
        return mDrawingTime;
    }

    protected int getChildDrawingOrder(int childCount, int drawingPosition) {
        return drawingPosition;
    }

    public final int getChildDrawingOrder(int drawingPosition) {
        return getChildDrawingOrder(getChildCount(), drawingPosition);
    }

    public void setChildrenDrawingCacheEnabled(boolean enabled) {
    }

    protected void dispatchSetPressed(boolean pressed) {
        for (View child : mChildren) {
            if (child != null) child.setPressed(pressed);
        }
    }

    @Override
    protected void dispatchSetSelected(boolean selected) {
        for (View child : mChildren) {
            if (child != null) child.setSelected(selected);
        }
    }

    @Override
    protected void dispatchSetActivated(boolean activated) {
        for (View child : mChildren) {
            if (child != null) child.setActivated(activated);
        }
    }

    public void requestDisallowInterceptTouchEvent(boolean disallowIntercept) {
        if (mParent != null) mParent.requestDisallowInterceptTouchEvent(disallowIntercept);
    }

    public void requestChildFocus(View child, View focused) {
        mFocusedChild = focused;
        if (mParent != null) mParent.requestChildFocus(child, focused);
    }

    @Override
    public void clearFocus() {
        View focused = getFocusedChild();
        if (focused != null) focused.clearFocus();
        super.clearFocus();
    }

    @Override
    public boolean requestFocus(int direction, Rect previouslyFocusedRect) {
        if (getDescendantFocusability() != FOCUS_BLOCK_DESCENDANTS) {
            if (onRequestFocusInDescendants(direction, previouslyFocusedRect)) return true;
        }
        return super.requestFocus(direction, previouslyFocusedRect);
    }

    protected boolean onRequestFocusInDescendants(int direction, Rect previouslyFocusedRect) {
        int count = getChildCount();
        int increment = (direction & FOCUS_FORWARD) != 0 ? 1 : -1;
        int index = increment == 1 ? 0 : count - 1;
        for (int processed = 0; processed < count; processed++, index += increment) {
            View child = getChildAt(index);
            if (child != null && child.getVisibility() == VISIBLE
                    && child.requestFocus(direction, previouslyFocusedRect)) {
                return true;
            }
        }
        return false;
    }

    public void clearChildFocus(View child) {
        if (mFocusedChild == child) mFocusedChild = null;
        if (mParent != null) mParent.clearChildFocus(this);
    }

    public View getFocusedChild() {
        return mFocusedChild;
    }

    @Override
    public void getFocusedRect(Rect r) {
        View focused = getFocusedChild();
        if (focused == null) {
            super.getFocusedRect(r);
        } else {
            focused.getDrawingRect(r);
            offsetDescendantRectToMyCoords(focused, r);
        }
    }

    @Override
    public void dispatchDrawableHotspotChanged(float x, float y) {
        super.dispatchDrawableHotspotChanged(x, y);
        for (View child : mChildren) {
            if (child == null) continue;
            child.dispatchDrawableHotspotChanged(
                    x - child.getLeft() + child.getScrollX(),
                    y - child.getTop() + child.getScrollY());
        }
    }

    @Override
    protected void drawableStateChanged() {
        super.drawableStateChanged();
        for (View child : mChildren) {
            if (child != null) child.refreshDrawableState();
        }
    }

    @Override
    protected int[] onCreateDrawableState(int extraSpace) {
        if (!mAddStatesFromChildren) return super.onCreateDrawableState(extraSpace);
        int[] base = super.onCreateDrawableState(extraSpace);
        for (View child : mChildren) {
            if (child != null) mergeDrawableStates(base, child.getDrawableState());
        }
        return base;
    }

    @Override
    public View findFocus() {
        if (isFocused()) return this;
        View focused = getFocusedChild();
        return focused != null ? focused.findFocus() : null;
    }

    @Override
    public void addFocusables(ArrayList<View> views, int direction, int focusableMode) {
        if (views == null) return;
        int focusability = getDescendantFocusability();
        if (focusability != FOCUS_BLOCK_DESCENDANTS) {
            for (View child : mChildren) {
                if (child != null) child.addFocusables(views, direction, focusableMode);
            }
        }
        if (focusability != FOCUS_AFTER_DESCENDANTS || views.isEmpty()) {
            super.addFocusables(views, direction, focusableMode);
        }
    }

    @Override
    public void addTouchables(ArrayList<View> views) {
        super.addTouchables(views);
        for (View child : mChildren) {
            if (child != null) child.addTouchables(views);
        }
    }

    @Override
    public void addKeyboardNavigationClusters(java.util.Collection<View> views, int direction) {
        super.addKeyboardNavigationClusters(views, direction);
        for (View child : mChildren) {
            if (child != null) child.addKeyboardNavigationClusters(views, direction);
        }
    }

    @Override
    public boolean restoreDefaultFocus() {
        if (mFocusedChild != null) return mFocusedChild.restoreDefaultFocus();
        return super.restoreDefaultFocus();
    }

    @Override
    public boolean hasFocus() {
        return mFocusedChild != null || super.hasFocus();
    }

    public boolean hasFocusable() {
        if (getVisibility() != VISIBLE || !isEnabled()) return false;
        if (isFocusable()) return true;
        int count = getChildCount();
        for (int i = 0; i < count; i++) {
            if (getChildAt(i).hasFocusable()) return true;
        }
        return false;
    }

    public void setDescendantFocusability(int focusability) {
        if (focusability != FOCUS_BEFORE_DESCENDANTS
                && focusability != FOCUS_AFTER_DESCENDANTS
                && focusability != FOCUS_BLOCK_DESCENDANTS) {
            throw new IllegalArgumentException("Invalid descendant focusability");
        }
        mDescendantFocusability = focusability;
    }

    public int getDescendantFocusability() {
        return mDescendantFocusability;
    }

    public void focusableViewAvailable(View v) {
        if (mParent != null) mParent.focusableViewAvailable(v);
    }

    @Override
    public void requestTransparentRegion(View child) {
        if (mParent != null) mParent.requestTransparentRegion(child);
    }

    @Override
    public void invalidateChild(View child, Rect dirty) {
        invalidate();
        if (mParent != null) mParent.invalidateChild(child, dirty);
    }

    @Override
    public ViewParent invalidateChildInParent(int[] location, Rect dirty) {
        invalidate();
        return mParent;
    }

    @Override
    public void requestLayout() {
        if (mSuppressLayout) {
            forceLayout();
            return;
        }
        super.requestLayout();
        if (mParent != null) mParent.requestLayout();
    }

    @Override
    public void recomputeViewAttributes(View child) {
        if (mParent != null) mParent.recomputeViewAttributes(this);
    }

    @Override
    public boolean showContextMenuForChild(View originalView) {
        return mParent != null && mParent.showContextMenuForChild(originalView);
    }

    @Override
    public void createContextMenu(ContextMenu menu) {
    }

    @Override
    public void childDrawableStateChanged(View child) {
        if (mParent != null) mParent.childDrawableStateChanged(child);
    }

    public boolean onRequestSendAccessibilityEvent(View child, AccessibilityEvent event) {
        if (getAccessibilityDelegate() != null) {
            return getAccessibilityDelegate().onRequestSendAccessibilityEvent(this, child, event);
        }
        return true;
    }

    public int getDescendantFocusabilityCompat() {
        return mDescendantFocusability;
    }

    public static int getChildMeasureSpec(int spec, int padding, int childDimension) {
        int specMode = MeasureSpec.getMode(spec);
        int specSize = MeasureSpec.getSize(spec);
        int size = Math.max(0, specSize - padding);
        int resultSize = 0;
        int resultMode;
        if (childDimension >= 0) {
            resultSize = childDimension;
            resultMode = MeasureSpec.EXACTLY;
        } else if (childDimension == LayoutParams.MATCH_PARENT) {
            if (specMode == MeasureSpec.EXACTLY || specMode == MeasureSpec.AT_MOST) {
                resultSize = size;
                resultMode = MeasureSpec.EXACTLY;
            } else {
                resultSize = 0;
                resultMode = MeasureSpec.UNSPECIFIED;
            }
        } else if (childDimension == LayoutParams.WRAP_CONTENT) {
            if (specMode == MeasureSpec.AT_MOST) {
                resultSize = size;
                resultMode = MeasureSpec.AT_MOST;
            } else if (specMode == MeasureSpec.EXACTLY) {
                resultSize = size;
                resultMode = MeasureSpec.AT_MOST;
            } else {
                resultSize = 0;
                resultMode = MeasureSpec.UNSPECIFIED;
            }
        } else {
            resultSize = 0;
            resultMode = MeasureSpec.UNSPECIFIED;
        }
        return MeasureSpec.makeMeasureSpec(resultSize, resultMode);
    }

    public void measureChild(View child, int parentWidthMeasureSpec,
                             int parentHeightMeasureSpec) {
        LayoutParams lp = child.getGuestLayoutParams();
        int childWidthMeasureSpec = getChildMeasureSpec(parentWidthMeasureSpec,
                getPaddingLeft() + getPaddingRight(), lp.width);
        int childHeightMeasureSpec = getChildMeasureSpec(parentHeightMeasureSpec,
                getPaddingTop() + getPaddingBottom(), lp.height);
        child.measure(childWidthMeasureSpec, childHeightMeasureSpec);
    }

    public void measureChildWithMargins(View child, int parentWidthMeasureSpec, int widthUsed,
                                        int parentHeightMeasureSpec, int heightUsed) {
        MarginLayoutParams lp = (MarginLayoutParams) child.getGuestLayoutParams();
        int childWidthMeasureSpec = getChildMeasureSpec(parentWidthMeasureSpec,
                getPaddingLeft() + getPaddingRight() + lp.leftMargin + lp.rightMargin + widthUsed,
                lp.width);
        int childHeightMeasureSpec = getChildMeasureSpec(parentHeightMeasureSpec,
                getPaddingTop() + getPaddingBottom() + lp.topMargin + lp.bottomMargin + heightUsed,
                lp.height);
        child.measure(childWidthMeasureSpec, childHeightMeasureSpec);
    }

    public LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new LayoutParams(getContext(), attrs);
    }

    protected LayoutParams generateLayoutParams(LayoutParams p) {
        return p;
    }

    protected LayoutParams generateDefaultLayoutParams() {
        return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
    }

    protected boolean checkLayoutParams(LayoutParams p) {
        return p != null;
    }

    public boolean getChildVisibleRect(View child, Rect r, android.graphics.Point offset) {
        if (r == null) return false;
        r.offset(child.getLeft() - getScrollX(), child.getTop() - getScrollY());
        return r.intersect(0, 0, getWidth(), getHeight());
    }

    public void setStaticTransformationsEnabledForChild(View child, boolean enabled) {
    }

    protected boolean getChildStaticTransformation(View child, Transformation t) {
        return false;
    }

    void onChildVisibilityChanged(View child, int visibility) {
        requestLayout();
        invalidate();
    }

    public void offsetDescendantRectToMyCoords(View descendant, Rect rect) {
        if (descendant == null || rect == null) return;
        offsetRectBetweenParentAndChild(descendant, rect, true, false);
    }

    public void offsetRectIntoDescendantCoords(View descendant, Rect rect) {
        if (descendant == null || rect == null) return;
        offsetRectBetweenParentAndChild(descendant, rect, false, false);
    }

    private void offsetRectBetweenParentAndChild(View descendant, Rect rect,
                                                 boolean offsetFromChildToParent,
                                                 boolean clipToBounds) {
        View current = descendant;
        while (current != null && current != this) {
            if (offsetFromChildToParent) {
                rect.offset(current.getLeft() - current.getScrollX(),
                        current.getTop() - current.getScrollY());
            } else {
                rect.offset(current.getScrollX() - current.getLeft(),
                        current.getScrollY() - current.getTop());
            }
            current = current.getParent() instanceof View ? (View) current.getParent() : null;
        }
    }

    @Override
    public boolean showContextMenuForChild(View originalView, float x, float y) {
        return mParent != null && mParent.showContextMenuForChild(originalView, x, y);
    }

    @Override
    public ActionMode startActionModeForChild(View child, ActionMode.Callback callback) {
        return mParent == null ? null : mParent.startActionModeForChild(child, callback);
    }

    @Override
    public ActionMode startActionModeForChild(View child, ActionMode.Callback callback,
                                              int type) {
        return mParent == null ? null
                : mParent.startActionModeForChild(child, callback, type);
    }

    @Override
    public View focusSearch(View focused, int direction) {
        return mParent == null ? null : mParent.focusSearch(focused, direction);
    }

    @Override
    public View keyboardNavigationClusterSearch(View currentCluster, int direction) {
        return mParent == null ? null
                : mParent.keyboardNavigationClusterSearch(currentCluster, direction);
    }

    @Override
    public void childHasTransientStateChanged(View child, boolean childHasTransientState) {
        if (mParent != null) {
            mParent.childHasTransientStateChanged(child, childHasTransientState);
        }
    }

    @Override
    public void notifySubtreeAccessibilityStateChanged(View child, View source, int changeType) {
        if (mParent != null) {
            mParent.notifySubtreeAccessibilityStateChanged(child, source, changeType);
        }
    }

    @Override
    public boolean requestSendAccessibilityEvent(View child, AccessibilityEvent event) {
        return mParent != null && mParent.requestSendAccessibilityEvent(child, event);
    }

    @Override
    public boolean requestChildRectangleOnScreen(View child, Rect rectangle,
                                                 boolean immediate) {
        return mParent != null
                && mParent.requestChildRectangleOnScreen(child, rectangle, immediate);
    }

    @Override
    public boolean requestChildRectangleOnScreen(View child, Rect rectangle,
                                                 boolean immediate, int persistent) {
        return mParent != null
                && mParent.requestChildRectangleOnScreen(child, rectangle, immediate, persistent);
    }

    @Override
    public void requestFitSystemWindows() {
        if (mParent != null) mParent.requestFitSystemWindows();
    }

    @Override
    public boolean onStartNestedScroll(View child, View target, int nestedScrollAxes) {
        return mParent != null
                && mParent.onStartNestedScroll(child, target, nestedScrollAxes);
    }

    @Override
    public void onNestedScrollAccepted(View child, View target, int nestedScrollAxes) {
        mNestedScrollAxes = nestedScrollAxes;
        if (mParent != null) mParent.onNestedScrollAccepted(child, target, nestedScrollAxes);
    }

    @Override
    public void onStopNestedScroll(View target) {
        mNestedScrollAxes = 0;
        if (mParent != null) mParent.onStopNestedScroll(target);
    }

    @Override
    public void onNestedScroll(View target, int dxConsumed, int dyConsumed,
                               int dxUnconsumed, int dyUnconsumed) {
        if (mParent != null) {
            mParent.onNestedScroll(target, dxConsumed, dyConsumed,
                    dxUnconsumed, dyUnconsumed);
        }
    }

    @Override
    public void onNestedPreScroll(View target, int dx, int dy, int[] consumed) {
        if (mParent != null) mParent.onNestedPreScroll(target, dx, dy, consumed);
    }

    @Override
    public boolean onNestedFling(View target, float velocityX, float velocityY,
                                 boolean consumed) {
        return mParent != null
                && mParent.onNestedFling(target, velocityX, velocityY, consumed);
    }

    @Override
    public boolean onNestedPreFling(View target, float velocityX, float velocityY) {
        return mParent != null && mParent.onNestedPreFling(target, velocityX, velocityY);
    }

    @Override
    public boolean onNestedPrePerformAccessibilityAction(View target, int action, Bundle args) {
        return mParent != null
                && mParent.onNestedPrePerformAccessibilityAction(target, action, args);
    }

    @Override
    public void onDescendantInvalidated(View child, View target) {
        invalidate();
        if (mParent != null) mParent.onDescendantInvalidated(child, target);
    }

    @Override
    public CharSequence getAccessibilityClassName() {
        return ViewGroup.class.getName();
    }

    private View findChildUnder(MotionEvent event, int pointerIndex) {
        if (event == null) return null;
        float x = event.getX(pointerIndex) - getScrollX();
        float y = event.getY(pointerIndex) - getScrollY();
        for (int i = mChildren.length - 1; i >= 0; i--) {
            View child = mChildren[i];
            if (child == null || child.getVisibility() != VISIBLE) continue;
            if (x >= child.getLeft() && x < child.getRight()
                    && y >= child.getTop() && y < child.getBottom()) {
                return child;
            }
        }
        return null;
    }

    private MotionEvent eventForChild(MotionEvent event, View child) {
        MotionEvent local = MotionEvent.obtain(event);
        local.offsetLocation(child.getScrollX() - child.getLeft(),
                child.getScrollY() - child.getTop());
        return local;
    }

    private boolean dispatchPointerToChild(View child, MotionEvent event,
                                           int dispatchKind) {
        if (child == null) return false;
        MotionEvent local = eventForChild(event, child);
        try {
            switch (dispatchKind) {
                case 0:
                    return child.dispatchHoverEvent(local);
                case 1:
                    return child.dispatchGenericPointerEvent(local);
                default:
                    return child.dispatchGenericMotionEvent(local);
            }
        } finally {
            local.recycle();
        }
    }

    @Override
    public boolean dispatchUnhandledMove(View focused, int direction) {
        View child = getFocusedChild();
        return (child != null && child.dispatchUnhandledMove(focused, direction))
                || super.dispatchUnhandledMove(focused, direction);
    }

    @Override
    public void dispatchWindowFocusChanged(boolean hasFocus) {
        super.dispatchWindowFocusChanged(hasFocus);
        for (View child : mChildren) {
            if (child != null) child.dispatchWindowFocusChanged(hasFocus);
        }
    }

    @Override
    public void dispatchDisplayHint(int hint) {
        super.dispatchDisplayHint(hint);
        for (View child : mChildren) {
            if (child != null) child.dispatchDisplayHint(hint);
        }
    }

    @Override
    public boolean dispatchDragEvent(DragEvent event) {
        View target = event != null ? findChildUnder(event.getX(), event.getY()) : null;
        if (target != null && target.dispatchDragEvent(event)) return true;
        return super.dispatchDragEvent(event);
    }

    private View findChildUnder(float x, float y) {
        float localX = x - getScrollX();
        float localY = y - getScrollY();
        for (int i = mChildren.length - 1; i >= 0; i--) {
            View child = mChildren[i];
            if (child == null || child.getVisibility() != VISIBLE) continue;
            if (localX >= child.getLeft() && localX < child.getRight()
                    && localY >= child.getTop() && localY < child.getBottom()) {
                return child;
            }
        }
        return null;
    }

    @Override
    public void dispatchWindowSystemUiVisiblityChanged(int visibility) {
        super.dispatchWindowSystemUiVisiblityChanged(visibility);
        for (View child : mChildren) {
            if (child != null) child.dispatchWindowSystemUiVisiblityChanged(visibility);
        }
    }

    @Override
    public void dispatchSystemUiVisibilityChanged(int visibility) {
        super.dispatchSystemUiVisibilityChanged(visibility);
        for (View child : mChildren) {
            if (child != null) child.dispatchSystemUiVisibilityChanged(visibility);
        }
    }

    @Override
    public boolean dispatchKeyEventPreIme(KeyEvent event) {
        View focused = getFocusedChild();
        return (focused != null && focused.dispatchKeyEventPreIme(event))
                || super.dispatchKeyEventPreIme(event);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        View focused = getFocusedChild();
        return (focused != null && focused.dispatchKeyEvent(event))
                || super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchKeyShortcutEvent(KeyEvent event) {
        View focused = getFocusedChild();
        return (focused != null && focused.dispatchKeyShortcutEvent(event))
                || super.dispatchKeyShortcutEvent(event);
    }

    @Override
    public boolean dispatchTrackballEvent(MotionEvent event) {
        View focused = getFocusedChild();
        return (focused != null && focused.dispatchTrackballEvent(event))
                || super.dispatchTrackballEvent(event);
    }

    @Override
    public boolean dispatchCapturedPointerEvent(MotionEvent event) {
        View focused = getFocusedChild();
        return (focused != null && focused.dispatchCapturedPointerEvent(event))
                || super.dispatchCapturedPointerEvent(event);
    }

    @Override
    public void dispatchPointerCaptureChanged(boolean hasCapture) {
        super.dispatchPointerCaptureChanged(hasCapture);
        for (View child : mChildren) {
            if (child != null) child.dispatchPointerCaptureChanged(hasCapture);
        }
    }

    @Override
    public PointerIcon onResolvePointerIcon(MotionEvent event, int pointerIndex) {
        View child = findChildUnder(event, pointerIndex);
        if (child != null) {
            MotionEvent local = eventForChild(event, child);
            try {
                PointerIcon icon = child.onResolvePointerIcon(local, pointerIndex);
                if (icon != null) return icon;
            } finally {
                local.recycle();
            }
        }
        return super.onResolvePointerIcon(event, pointerIndex);
    }

    @Override
    protected boolean dispatchHoverEvent(MotionEvent event) {
        View child = findChildUnder(event, event.getActionIndex());
        return dispatchPointerToChild(child, event, 0) || super.dispatchHoverEvent(event);
    }

    @Override
    protected boolean dispatchGenericPointerEvent(MotionEvent event) {
        View child = findChildUnder(event, event.getActionIndex());
        return dispatchPointerToChild(child, event, 1)
                || super.dispatchGenericPointerEvent(event);
    }

    @Override
    protected boolean dispatchGenericFocusedEvent(MotionEvent event) {
        View focused = getFocusedChild();
        return (focused != null && focused.dispatchGenericFocusedEvent(event))
                || super.dispatchGenericFocusedEvent(event);
    }

    @Override
    public void dispatchStartTemporaryDetach() {
        super.dispatchStartTemporaryDetach();
        for (View child : mChildren) {
            if (child != null) child.dispatchStartTemporaryDetach();
        }
    }

    @Override
    public void dispatchFinishTemporaryDetach() {
        super.dispatchFinishTemporaryDetach();
        for (View child : mChildren) {
            if (child != null) child.dispatchFinishTemporaryDetach();
        }
    }

    @Override
    public void dispatchProvideStructure(ViewStructure structure) {
        super.dispatchProvideStructure(structure);
        for (View child : mChildren) {
            if (child != null) child.dispatchProvideStructure(structure);
        }
    }

    @Override
    public void dispatchProvideAutofillStructure(ViewStructure structure, int flags) {
        super.dispatchProvideAutofillStructure(structure, flags);
        for (View child : mChildren) {
            if (child != null) child.dispatchProvideAutofillStructure(structure, flags);
        }
    }

    @Override
    public void addExtraDataToAccessibilityNodeInfo(
            android.view.accessibility.AccessibilityNodeInfo info,
            String extraDataKey, Bundle arguments) {
        super.addExtraDataToAccessibilityNodeInfo(info, extraDataKey, arguments);
        for (View child : mChildren) {
            if (child != null) {
                child.addExtraDataToAccessibilityNodeInfo(info, extraDataKey, arguments);
            }
        }
    }

    @Override
    protected void dispatchSaveInstanceState(
            android.util.SparseArray<android.os.Parcelable> container) {
        super.dispatchSaveInstanceState(container);
        for (View child : mChildren) {
            if (child != null) child.dispatchSaveInstanceState(container);
        }
    }

    @Override
    protected void dispatchRestoreInstanceState(
            android.util.SparseArray<android.os.Parcelable> container) {
        super.dispatchRestoreInstanceState(container);
        for (View child : mChildren) {
            if (child != null) child.dispatchRestoreInstanceState(container);
        }
    }

    @Override
    public boolean hasTransientState() {
        if (super.hasTransientState()) return true;
        for (View child : mChildren) {
            if (child != null && child.hasTransientState()) return true;
        }
        return false;
    }

    @Override
    public void jumpDrawablesToCurrentState() {
        super.jumpDrawablesToCurrentState();
        for (View child : mChildren) {
            if (child != null) child.jumpDrawablesToCurrentState();
        }
    }

    @Override
    public boolean gatherTransparentRegion(android.graphics.Region region) {
        boolean opaque = super.gatherTransparentRegion(region);
        for (View child : mChildren) {
            if (child != null && child.getVisibility() == VISIBLE) {
                opaque &= child.gatherTransparentRegion(region);
            }
        }
        return opaque;
    }

    @Override
    public WindowInsets dispatchApplyWindowInsets(WindowInsets insets) {
        WindowInsets result = super.dispatchApplyWindowInsets(insets);
        for (View child : mChildren) {
            if (child != null && child.getVisibility() != GONE) {
                child.dispatchApplyWindowInsets(result);
            }
        }
        return result;
    }

    @Override
    public void setWindowInsetsAnimationCallback(WindowInsetsAnimation.Callback callback) {
        super.setWindowInsetsAnimationCallback(callback);
    }

    @Override
    public ViewGroupOverlay getOverlay() {
        if (mViewGroupOverlay == null) mViewGroupOverlay = new ViewGroupOverlay();
        return mViewGroupOverlay;
    }

    @Override
    public void dispatchScrollCaptureSearch(
            Rect localVisibleRect, android.graphics.Point windowOffset,
            java.util.function.Consumer<ScrollCaptureTarget> targets) {
        super.dispatchScrollCaptureSearch(localVisibleRect, windowOffset, targets);
        for (View child : mChildren) {
            if (child != null && child.isShown()) {
                child.dispatchScrollCaptureSearch(localVisibleRect, windowOffset, targets);
            }
        }
    }

    @Override
    public final void layout(int l, int t, int r, int b) {
        super.layout(l, t, r, b);
    }

    public static class LayoutParams {
        @Deprecated public static final int FILL_PARENT = -1;
        public static final int MATCH_PARENT = -1;
        public static final int WRAP_CONTENT = -2;

        public int width;
        public int height;
        public LayoutAnimationController.AnimationParameters layoutAnimationParameters;

        public LayoutParams(Context c, AttributeSet attrs) {
            width = WRAP_CONTENT;
            height = WRAP_CONTENT;
        }

        public LayoutParams(int width, int height) {
            this.width = width;
            this.height = height;
        }

        public LayoutParams(LayoutParams source) {
            if (source != null) {
                width = source.width;
                height = source.height;
            }
        }

        public void setBaseAttributes(android.content.res.TypedArray a,
                                      int widthAttr, int heightAttr) {
            width = a.getLayoutDimension(widthAttr, "layout_width");
            height = a.getLayoutDimension(heightAttr, "layout_height");
        }

        public void resolveLayoutDirection(int layoutDirection) {
        }
    }

    public static class MarginLayoutParams extends LayoutParams {
        public static final int DEFAULT_MARGIN_RELATIVE = Integer.MIN_VALUE;
        public int leftMargin;
        public int topMargin;
        public int rightMargin;
        public int bottomMargin;
        public int startMargin = DEFAULT_MARGIN_RELATIVE;
        public int endMargin = DEFAULT_MARGIN_RELATIVE;
        private int mMarginFlags;

        public MarginLayoutParams(Context c, AttributeSet attrs) {
            super(c, attrs);
        }

        public MarginLayoutParams(int width, int height) {
            super(width, height);
        }

        public MarginLayoutParams(MarginLayoutParams source) {
            super(source);
            copyMarginsFrom(source);
        }

        public MarginLayoutParams(LayoutParams source) {
            super(source);
        }

        public void setMargins(int left, int top, int right, int bottom) {
            leftMargin = left;
            topMargin = top;
            rightMargin = right;
            bottomMargin = bottom;
            startMargin = DEFAULT_MARGIN_RELATIVE;
            endMargin = DEFAULT_MARGIN_RELATIVE;
        }

        public void setMarginStart(int start) {
            startMargin = start;
            leftMargin = start;
        }

        public void setMarginEnd(int end) {
            endMargin = end;
            rightMargin = end;
        }

        public int getMarginStart() {
            return startMargin != DEFAULT_MARGIN_RELATIVE ? startMargin : leftMargin;
        }

        public int getMarginEnd() {
            return endMargin != DEFAULT_MARGIN_RELATIVE ? endMargin : rightMargin;
        }

        public boolean isMarginRelative() {
            return startMargin != DEFAULT_MARGIN_RELATIVE
                    || endMargin != DEFAULT_MARGIN_RELATIVE;
        }

        public void resolveLayoutDirection(int layoutDirection) {
            if (!isMarginRelative()) return;
            if (layoutDirection == LAYOUT_DIRECTION_RTL) {
                leftMargin = getMarginEnd();
                rightMargin = getMarginStart();
            } else {
                leftMargin = getMarginStart();
                rightMargin = getMarginEnd();
            }
        }

        public void copyMarginsFrom(MarginLayoutParams source) {
            if (source == null) return;
            leftMargin = source.leftMargin;
            topMargin = source.topMargin;
            rightMargin = source.rightMargin;
            bottomMargin = source.bottomMargin;
            startMargin = source.startMargin;
            endMargin = source.endMargin;
            mMarginFlags = source.mMarginFlags;
        }
    }

    public interface OnHierarchyChangeListener {
        void onChildViewAdded(View parent, View child);
        void onChildViewRemoved(View parent, View child);
    }
}
