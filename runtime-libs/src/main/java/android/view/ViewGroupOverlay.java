package android.view;

import android.graphics.Canvas;

import java.util.ArrayList;

/** Per-ViewGroup overlay containing additional child views. */
public class ViewGroupOverlay extends ViewOverlay {
    private ArrayList<View> overlayViews = new ArrayList<>();

    public ViewGroupOverlay() { }

    public void add(View view) {
        ensureViews();
        if (view != null && !overlayViews.contains(view)) overlayViews.add(view);
    }

    public void remove(View view) {
        ensureViews();
        overlayViews.remove(view);
    }

    @Override
    public void clear() {
        super.clear();
        ensureViews();
        overlayViews.clear();
    }

    @Override
    public void draw(Canvas canvas) {
        super.draw(canvas);
        ensureViews();
        for (View view : overlayViews) view.draw(canvas);
    }

    private void ensureViews() {
        if (overlayViews == null) overlayViews = new ArrayList<>();
    }
}
