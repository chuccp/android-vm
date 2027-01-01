package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;

/**
 * AOSP API 31 引入的 ColorStateListDrawable：根据当前状态集从 ColorStateList
 * 取色并填充边界矩形，可选叠加一个子 Drawable。
 */
public class ColorStateListDrawable extends Drawable implements Drawable.Callback {
    private ColorStateList mColorStateList;
    private Drawable mDrawable;
    private final Paint mPaint = new Paint();
    private int mAlpha = 255;

    public ColorStateListDrawable() {
        this(null);
    }

    public ColorStateListDrawable(ColorStateList colorStateList) {
        mColorStateList = colorStateList;
        mPaint.setStyle(Paint.Style.FILL);
        updateColor();
    }

    public void setColorStateList(ColorStateList colorStateList) {
        mColorStateList = colorStateList;
        updateColor();
        invalidateSelf();
    }

    public ColorStateList getColorStateList() {
        return mColorStateList;
    }

    public void setColor(int color) {
        setColorStateList(ColorStateList.valueOf(color));
    }

    public int getColor() {
        return mPaint.getColor();
    }

    public void addDrawable(Drawable drawable) {
        if (mDrawable == drawable) return;
        if (mDrawable != null) {
            mDrawable.setCallback(null);
        }
        mDrawable = drawable;
        if (drawable != null) {
            drawable.setCallback(this);
            drawable.setBounds(getBounds());
        }
        invalidateSelf();
    }

    public Drawable getDrawable() {
        return mDrawable;
    }

    private void updateColor() {
        if (mColorStateList != null) {
            mPaint.setColor(mColorStateList.getColorForState(getState(),
                    mColorStateList.getDefaultColor()));
        }
    }

    protected boolean onStateChange(int[] stateSet) {
        boolean changed = false;
        if (mColorStateList != null) {
            int color = mColorStateList.getColorForState(stateSet,
                    mColorStateList.getDefaultColor());
            if (color != mPaint.getColor()) {
                mPaint.setColor(color);
                changed = true;
            }
        }
        if (mDrawable != null && mDrawable.setState(stateSet)) changed = true;
        if (changed) invalidateSelf();
        return changed;
    }

    @Override
    public void draw(Canvas canvas) {
        updateColor();
        canvas.drawRect(getBounds(), mPaint);
        if (mDrawable != null) {
            mDrawable.setBounds(getBounds());
            mDrawable.draw(canvas);
        }
    }

    @Override
    public void setAlpha(int alpha) {
        mAlpha = alpha;
        mPaint.setAlpha(alpha);
        if (mDrawable != null) mDrawable.setAlpha(alpha);
        invalidateSelf();
    }

    @Override
    public int getAlpha() {
        return mAlpha;
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        mPaint.setColorFilter(colorFilter);
        if (mDrawable != null) mDrawable.setColorFilter(colorFilter);
        invalidateSelf();
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }

    @Override
    public boolean isStateful() {
        return (mColorStateList != null && mColorStateList.isStateful())
                || (mDrawable != null && mDrawable.isStateful());
    }

    @Override
    public void invalidateDrawable(Drawable who) {
        invalidateSelf();
    }

    @Override
    public void scheduleDrawable(Drawable who, Runnable what, long when) {
        scheduleSelf(what, when);
    }

    @Override
    public void unscheduleDrawable(Drawable who, Runnable what) {
        unscheduleSelf(what);
    }
}
