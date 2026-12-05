package android.widget;

import android.graphics.Point;
import android.graphics.drawable.Drawable;
import android.view.View;

/** View-anchored magnifier state; drawing is supplied through the overlay drawable. */
public final class Magnifier {
    public static final int SOURCE_BOUND_MAX_IN_SURFACE = 0;
    public static final int SOURCE_BOUND_MAX_VISIBLE = 1;

    private final View mView;
    private final Point mPosition = new Point();
    private final Point mSourcePosition = new Point();
    private Drawable mOverlay;
    private float mZoom = 1.5f;
    private float mCornerRadius;
    private float mElevation;
    private int mWidth = 160;
    private int mHeight = 160;
    private int mSourceWidth = 80;
    private int mSourceHeight = 80;
    private boolean mClipping = true;
    private boolean mVisible;
    private int mHorizontalOffset;
    private int mVerticalOffset;

    public Magnifier(View view) { mView = view; }
    public void show(float x, float y) { show(x, y, x, y); }
    public void show(float sourceCenterX, float sourceCenterY, float magnifierCenterX,
                     float magnifierCenterY) {
        mSourcePosition.set((int) sourceCenterX, (int) sourceCenterY);
        mPosition.set((int) magnifierCenterX, (int) magnifierCenterY);
        mVisible = true;
        mView.invalidate();
    }
    public void dismiss() { mVisible = false; mView.invalidate(); }
    public void update() { if (mVisible) mView.invalidate(); }
    public void setZoom(float zoom) { mZoom = Math.max(0.1f, zoom); }
    public float getZoom() { return mZoom; }
    public float getCornerRadius() { return mCornerRadius; }
    public float getElevation() { return mElevation; }
    public int getWidth() { return mWidth; }
    public int getHeight() { return mHeight; }
    public int getSourceWidth() { return mSourceWidth; }
    public int getSourceHeight() { return mSourceHeight; }
    public Point getPosition() { return new Point(mPosition); }
    public Point getSourcePosition() { return new Point(mSourcePosition); }
    public Drawable getOverlay() { return mOverlay; }
    public boolean isClippingEnabled() { return mClipping; }
    public int getDefaultHorizontalSourceToMagnifierOffset() { return mHorizontalOffset; }
    public int getDefaultVerticalSourceToMagnifierOffset() { return mVerticalOffset; }

    void configure(Drawable overlay, float zoom, float cornerRadius, float elevation,
                   int width, int height, int sourceWidth, int sourceHeight,
                   boolean clipping, int horizontalOffset, int verticalOffset) {
        mOverlay = overlay;
        mZoom = Math.max(0.1f, zoom);
        mCornerRadius = Math.max(0f, cornerRadius);
        mElevation = elevation;
        mWidth = Math.max(1, width);
        mHeight = Math.max(1, height);
        mSourceWidth = Math.max(1, sourceWidth);
        mSourceHeight = Math.max(1, sourceHeight);
        mClipping = clipping;
        mHorizontalOffset = horizontalOffset;
        mVerticalOffset = verticalOffset;
    }
}
