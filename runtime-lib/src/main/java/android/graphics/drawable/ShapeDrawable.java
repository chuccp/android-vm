package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.drawable.shapes.Shape;

/** Framework ShapeDrawable surface (drawing delegated to paint/shape state). */
public class ShapeDrawable extends Drawable {
    private Paint mPaint;
    private Shape mShape;
    private int mAlpha = 255;
    private int mIntrinsicWidth = -1;
    private int mIntrinsicHeight = -1;
    private final ConstantState mState = new ConstantState() {
        @Override public Drawable newDrawable() { return new ShapeDrawable(); }
    };

    public ShapeDrawable() { this(null); }
    public ShapeDrawable(Shape s) {
        mPaint = new Paint();
        mShape = s;
    }

    @Override
    protected void onBoundsChange(android.graphics.Rect bounds) {
        super.onBoundsChange(bounds);
        if (mShape != null && bounds != null) {
            int width = bounds.right - bounds.left;
            int height = bounds.bottom - bounds.top;
            if (width > 0 && height > 0) {
                mShape.resize(width, height);
            }
        }
    }

    public Paint getPaint() { return mPaint; }
    public void setPaint(Paint paint) { mPaint = paint; }
    public Shape getShape() { return mShape; }
    public void setShape(Shape shape) { mShape = shape; }
    public void setIntrinsicWidth(int width) { mIntrinsicWidth = width; }
    public void setIntrinsicHeight(int height) { mIntrinsicHeight = height; }
    @Override public int getIntrinsicWidth() { return mIntrinsicWidth; }
    @Override public int getIntrinsicHeight() { return mIntrinsicHeight; }
    @Override public void draw(Canvas canvas) {
        if (mShape != null && mPaint != null) mShape.draw(canvas, mPaint);
    }
    @Override public void setAlpha(int alpha) {
        mAlpha = alpha;
        if (mPaint != null) mPaint.setAlpha(alpha);
        invalidateSelf();
    }
    public int getAlpha() { return mAlpha; }
    @Override public void setColorFilter(ColorFilter colorFilter) {
        if (mPaint != null) mPaint.setColorFilter(colorFilter);
        invalidateSelf();
    }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    @Override public ConstantState getConstantState() { return mState; }
    public void setPadding(int left, int top, int right, int bottom) {}
    public void setPadding(Rect padding) {}
    public static class Rect {
        public int left, top, right, bottom;
    }

    public class ShaderFactory {


        public ShaderFactory() {
        }

        public android.graphics.Shader resize(int a0, int a1) {
            return null;
        }
    }
}
