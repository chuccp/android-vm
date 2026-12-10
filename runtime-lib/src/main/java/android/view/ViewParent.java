package android.view;

import android.graphics.Rect;
import android.os.Bundle;
import android.view.accessibility.AccessibilityEvent;

/** Guest-owned parent interface used by View and the input/layout pipeline. */
public interface ViewParent {
    void bringChildToFront(View child);
    boolean canResolveLayoutDirection();
    boolean canResolveTextAlignment();
    boolean canResolveTextDirection();
    void childDrawableStateChanged(View child);
    void childHasTransientStateChanged(View child, boolean childHasTransientState);
    void clearChildFocus(View child);
    void createContextMenu(ContextMenu menu);
    View focusSearch(View focused, int direction);
    void focusableViewAvailable(View v);
    boolean getChildVisibleRect(View child, Rect r, android.graphics.Point offset);
    int getLayoutDirection();
    ViewParent getParent();
    ViewParent getParentForAccessibility();
    int getTextAlignment();
    int getTextDirection();
    void invalidateChild(View child, Rect r);
    ViewParent invalidateChildInParent(int[] location, Rect r);
    boolean isLayoutDirectionResolved();
    boolean isLayoutRequested();
    boolean isTextAlignmentResolved();
    boolean isTextDirectionResolved();
    View keyboardNavigationClusterSearch(View currentCluster, int direction);
    void notifySubtreeAccessibilityStateChanged(View child, View source, int changeType);
    default void onDescendantInvalidated(View child, View target) {
    }
    default android.window.OnBackInvokedDispatcher findOnBackInvokedDispatcherForChild(
            View child, View requester) {
        return null;
    }
    boolean onNestedFling(View target, float velocityX, float velocityY, boolean consumed);
    boolean onNestedPreFling(View target, float velocityX, float velocityY);
    boolean onNestedPrePerformAccessibilityAction(View target, int action, Bundle args);
    void onNestedPreScroll(View target, int dx, int dy, int[] consumed);
    void onNestedScroll(View target, int dxConsumed, int dyConsumed,
                        int dxUnconsumed, int dyUnconsumed);
    void onNestedScrollAccepted(View child, View target, int axes);
    boolean onStartNestedScroll(View child, View target, int nestedScrollAxes);
    void onStopNestedScroll(View target);
    void recomputeViewAttributes(View child);
    void requestChildFocus(View child, View focused);
    boolean requestChildRectangleOnScreen(View child, Rect rectangle, boolean immediate);
    default boolean requestChildRectangleOnScreen(View child, Rect rectangle,
                                                 boolean immediate, int persistent) {
        return requestChildRectangleOnScreen(child, rectangle, immediate);
    }
    void requestDisallowInterceptTouchEvent(boolean disallowIntercept);
    void requestFitSystemWindows();
    void requestLayout();
    boolean requestSendAccessibilityEvent(View child, AccessibilityEvent event);
    void requestTransparentRegion(View child);
    boolean showContextMenuForChild(View originalView);
    boolean showContextMenuForChild(View originalView, float x, float y);
    ActionMode startActionModeForChild(View child, ActionMode.Callback callback);
    ActionMode startActionModeForChild(View child, ActionMode.Callback callback, int type);
}
