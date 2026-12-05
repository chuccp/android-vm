package android.view;

import android.graphics.Point;
import android.graphics.Rect;

/** Active scroll-capture surface and geometry. */
public class ScrollCaptureSession {
    private final Surface surface;
    private final Rect scrollBounds;
    private final Point positionInWindow;

    public ScrollCaptureSession(Surface surface, Rect scrollBounds, Point positionInWindow) {
        this.surface = surface;
        this.scrollBounds = scrollBounds == null ? new Rect() : new Rect(scrollBounds);
        this.positionInWindow = positionInWindow == null
                ? new Point() : new Point(positionInWindow);
    }

    public Surface getSurface() { return surface; }
    public Rect getScrollBounds() { return new Rect(scrollBounds); }
    public Point getPositionInWindow() { return new Point(positionInWindow); }
}
