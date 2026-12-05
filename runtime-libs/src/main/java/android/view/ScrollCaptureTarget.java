package android.view;

import android.graphics.Point;
import android.graphics.Rect;

/** Scroll capture candidate discovered in a view hierarchy. */
public final class ScrollCaptureTarget {
    private final View containingView;
    private final Rect localVisibleRect;
    private final Point positionInWindow;
    private final ScrollCaptureCallback callback;
    private final Rect scrollBounds;
    private int hint;

    public ScrollCaptureTarget(View containingView, Rect localVisibleRect,
                               Point positionInWindow, ScrollCaptureCallback callback) {
        this.containingView = containingView;
        this.localVisibleRect = localVisibleRect == null ? new Rect() : new Rect(localVisibleRect);
        this.positionInWindow = positionInWindow == null ? new Point() : new Point(positionInWindow);
        this.callback = callback;
        this.scrollBounds = new Rect(this.localVisibleRect);
        this.hint = View.SCROLL_CAPTURE_HINT_AUTO;
    }

    public View getContainingView() { return containingView; }
    public Rect getLocalVisibleRect() { return new Rect(localVisibleRect); }
    public Point getPositionInWindow() { return new Point(positionInWindow); }
    public ScrollCaptureCallback getCallback() { return callback; }
    public void setScrollBounds(Rect bounds) {
        scrollBounds.set(bounds == null ? localVisibleRect : bounds);
    }
    public Rect getScrollBounds() { return new Rect(scrollBounds); }
    public int getHint() { return hint; }
    public void updatePositionInWindow() {
        if (containingView != null) {
            int[] location = new int[2];
            containingView.getLocationInWindow(location);
            positionInWindow.set(location[0], location[1]);
        }
    }
    @Override public String toString() {
        return "ScrollCaptureTarget{view=" + containingView + ", localVisibleRect="
                + localVisibleRect + ", positionInWindow=" + positionInWindow
                + ", scrollBounds=" + scrollBounds + ", hint=" + hint + '}';
    }
}
