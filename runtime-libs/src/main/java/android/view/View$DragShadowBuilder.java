package android.view;

import android.graphics.Canvas;
import android.graphics.Point;

/** Drag preview builder associated with a source view. */
public class View$DragShadowBuilder {
    private final View view;

    public View$DragShadowBuilder() {
        this(null);
    }

    public View$DragShadowBuilder(View view) {
        this.view = view;
    }

    public final View getView() { return view; }

    public void onProvideShadowMetrics(Point shadowSize, Point shadowTouchPoint) {
        if (view == null) return;
        int width = Math.max(1, view.getWidth());
        int height = Math.max(1, view.getHeight());
        if (shadowSize != null) shadowSize.set(width, height);
        if (shadowTouchPoint != null) shadowTouchPoint.set(width / 2, height / 2);
    }

    public void onDrawShadow(Canvas canvas) {
        if (view != null) view.draw(canvas);
    }
}
