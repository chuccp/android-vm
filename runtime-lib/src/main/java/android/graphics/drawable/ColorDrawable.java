package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PorterDuff;

/**
 * 纯色可绘制（AOSP android.graphics.drawable.ColorDrawable 公开面；§31.7 C 档
 * lib——color/alpha 数据载体；像素由桥接渲染层落）。
 */
public class ColorDrawable extends Drawable {
    private int mColor = 0;
    private int mDrawAlpha = 255;

    public ColorDrawable() {
    }

    public ColorDrawable(int color) {
        this.mColor = color;
    }

    public int getColor() {
        return this.mColor;
    }

    public void setColor(int color) {
        this.mColor = color;
        invalidateSelf();
    }

    @Override
    public void draw(Canvas canvas) {
        if (canvas == null) return;
        android.graphics.Rect bounds = getBounds();
        if (bounds.isEmpty()) return;
        int color = mColor;
        int a = (int) (((color >>> 24) * mDrawAlpha) / 255f);
        android.graphics.Paint paint = new android.graphics.Paint();
        paint.setColor((a << 24) | (color & 0x00ffffff));
        canvas.drawRect(bounds, paint);
    }

    @Override
    public void setAlpha(int alpha) {
        mDrawAlpha = alpha;
        invalidateSelf();
    }

    @Override
    public int getAlpha() {
        return mDrawAlpha;
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
    }

    @Override
    public int getOpacity() {
        return 255;
    }

    @Override
    public ConstantState getConstantState() {
        return new ColorState(mColor);
    }

    private static final class ColorState extends ConstantState {
        private final int mColor;

        ColorState(int color) {
            mColor = color;
        }

        @Override
        public Drawable newDrawable() {
            return new ColorDrawable(mColor);
        }
    }
}
