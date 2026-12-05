package android.widget;

import android.graphics.drawable.Drawable;
import android.view.View;

public final class Magnifier$Builder {
    private final View view;
    private Drawable overlay;
    private float zoom = 1.5f;
    private float cornerRadius;
    private float elevation;
    private int width = 160;
    private int height = 160;
    private int sourceWidth = 80;
    private int sourceHeight = 80;
    private boolean clipping = true;
    private int horizontalOffset;
    private int verticalOffset;

    public Magnifier$Builder(View view) {
        if (view == null) throw new NullPointerException("view");
        this.view = view;
    }
    public Magnifier$Builder setOverlay(Drawable value) { overlay = value; return this; }
    public Magnifier$Builder setInitialZoom(float value) { zoom = value; return this; }
    public Magnifier$Builder setCornerRadius(float value) { cornerRadius = value; return this; }
    public Magnifier$Builder setElevation(float value) { elevation = value; return this; }
    public Magnifier$Builder setSize(int width, int height) {
        this.width = width;
        this.height = height;
        return this;
    }
    public Magnifier$Builder setSourceBounds(int left, int top, int right, int bottom) {
        sourceWidth = right - left;
        sourceHeight = bottom - top;
        return this;
    }
    public Magnifier$Builder setClippingEnabled(boolean value) {
        clipping = value;
        return this;
    }
    public Magnifier$Builder setDefaultSourceToMagnifierOffset(int horizontal, int vertical) {
        horizontalOffset = horizontal;
        verticalOffset = vertical;
        return this;
    }
    public Magnifier build() {
        Magnifier magnifier = new Magnifier(view);
        magnifier.configure(overlay, zoom, cornerRadius, elevation, width, height,
                sourceWidth, sourceHeight, clipping, horizontalOffset, verticalOffset);
        return magnifier;
    }
}
