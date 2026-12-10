package android.view;

import android.graphics.Canvas;
import android.graphics.drawable.Drawable;

import java.util.ArrayList;

/** Per-view drawable overlay. */
public class ViewOverlay {
    protected ArrayList<Drawable> overlayDrawables = new ArrayList<>();

    public ViewOverlay() { }

    public void add(Drawable drawable) {
        ensureDrawables();
        if (drawable != null && !overlayDrawables.contains(drawable)) {
            overlayDrawables.add(drawable);
            drawable.setBounds(0, 0, drawable.getIntrinsicWidth(),
                    drawable.getIntrinsicHeight());
        }
    }

    public void remove(Drawable drawable) {
        ensureDrawables();
        overlayDrawables.remove(drawable);
    }

    public void clear() {
        ensureDrawables();
        overlayDrawables.clear();
    }

    public void draw(Canvas canvas) {
        ensureDrawables();
        for (Drawable drawable : overlayDrawables) drawable.draw(canvas);
    }

    protected void ensureDrawables() {
        if (overlayDrawables == null) overlayDrawables = new ArrayList<>();
    }
}
