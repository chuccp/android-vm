package android.graphics.drawable.shapes;

import android.graphics.Canvas;
import android.graphics.Paint;

public abstract class Shape implements Cloneable {
    private float mWidth;
    private float mHeight;
    protected float getWidth() { return mWidth; }
    protected float getHeight() { return mHeight; }
    public void resize(float width, float height) {
        mWidth = width;
        mHeight = height;
        onResize(width, height);
    }
    public abstract void draw(Canvas canvas, Paint paint);
    public boolean hasAlpha() { return false; }
    protected void onResize(float width, float height) {}
    @Override public Shape clone() {
        try { return (Shape) super.clone(); }
        catch (CloneNotSupportedException e) { throw new AssertionError(e); }
    }
}
