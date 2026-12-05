package android.widget;

import android.graphics.Outline;
import android.view.View;
import android.view.ViewOutlineProvider;

public final class RemoteViews$RemoteViewOutlineProvider extends ViewOutlineProvider {
    private final float radius;
    public RemoteViews$RemoteViewOutlineProvider(float radius) {
        if (radius < 0f) throw new IllegalArgumentException("radius");
        this.radius = radius;
    }
    public float getRadius() { return radius; }
    @Override public void getOutline(View view, Outline outline) {
        if (view != null && outline != null) {
            outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(), radius);
        }
    }
}
