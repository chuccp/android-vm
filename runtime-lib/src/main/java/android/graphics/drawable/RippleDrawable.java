package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;

/** Framework RippleDrawable surface; ripple visual state is host-rendered. */
public class RippleDrawable extends Drawable {
    private ColorStateList mColor;
    private Drawable mContent;
    private int mRadius;
    private final ConstantState mState = new ConstantState() {
        @Override public Drawable newDrawable() { return new RippleDrawable(mColor, mContent, null); }
    };

    public RippleDrawable(ColorStateList color, Drawable content, Drawable mask) {
        mColor = color;
        mContent = content;
    }
    public void setColor(ColorStateList color) { mColor = color; invalidateSelf(); }
    public ColorStateList getColor() { return mColor; }
    public void setRadius(int radius) { mRadius = radius; invalidateSelf(); }
    public int getRadius() { return mRadius; }
    public void setHotspot(float x, float y) {}
    public void setHotspotBounds(int left, int top, int right, int bottom) {}
    public Drawable getContent() { return mContent; }
    @Override public void draw(Canvas canvas) {
        if (mContent != null) mContent.draw(canvas);
    }
    @Override public void setAlpha(int alpha) { if (mContent != null) mContent.setAlpha(alpha); }
    @Override public int getAlpha() { return mContent != null ? mContent.getAlpha() : 255; }
    @Override public void setColorFilter(ColorFilter colorFilter) {
        if (mContent != null) mContent.setColorFilter(colorFilter);
    }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    @Override public ConstantState getConstantState() { return mState; }
}
