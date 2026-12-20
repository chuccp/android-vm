package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;
import android.graphics.Picture;
import android.graphics.Rect;

/**
 * AOSP android.graphics.drawable.PictureDrawable 公开面（API 23+）。
 * 承载 Picture 引用；实际像素光栅化归宿主渲染桥。
 */
public class PictureDrawable extends Drawable {
    private Picture mPicture;
    private boolean mSetBounds;

    public PictureDrawable(Picture picture) {
        mPicture = picture;
    }

    public Picture getPicture() {
        return mPicture;
    }

    public void setPicture(Picture picture) {
        mPicture = picture;
        invalidateSelf();
    }

    @Override
    public void draw(Canvas canvas) {
        if (mPicture != null && canvas != null) {
            mPicture.draw(canvas);
        }
    }

    @Override
    public int getIntrinsicWidth() {
        return mPicture != null ? mPicture.getWidth() : -1;
    }

    @Override
    public int getIntrinsicHeight() {
        return mPicture != null ? mPicture.getHeight() : -1;
    }

    @Override
    public void setAlpha(int alpha) {
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        super.onBoundsChange(bounds);
        mSetBounds = bounds != null;
    }

    @Override
    public ConstantState getConstantState() {
        return new ConstantState() {
            @Override
            public Drawable newDrawable() {
                return new PictureDrawable(mPicture);
            }
        };
    }
}