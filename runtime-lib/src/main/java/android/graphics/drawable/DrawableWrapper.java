package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Rect;

/**
 * AOSP DrawableWrapper：包住单个子 Drawable，bounds/alpha/colorFilter/state
 * 全部委派给子对象。InsetDrawable / ScaleDrawable 等包装类都依赖它。
 */
public class DrawableWrapper extends android.graphics.drawable.Drawable
        implements android.graphics.drawable.Drawable.Callback {

    protected android.graphics.drawable.Drawable mDrawable;

    public DrawableWrapper(android.graphics.drawable.Drawable a0) {
        setDrawable(a0);
    }

    public void setDrawable(android.graphics.drawable.Drawable a0) {
        if (mDrawable == a0) return;
        if (mDrawable != null) mDrawable.setCallback(null);
        mDrawable = a0;
        if (mDrawable != null) {
            mDrawable.setCallback(this);
            mDrawable.setBounds(getBounds());
            mDrawable.setVisible(isVisible(), true);
            mDrawable.setState(getState());
            mDrawable.setAlpha(getAlpha());
            if (getColorFilter() != null) mDrawable.setColorFilter(getColorFilter());
        }
        invalidateSelf();
    }

    public android.graphics.drawable.Drawable getDrawable() {
        return mDrawable;
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public boolean canApplyTheme() {
        return false;
    }

    public void invalidateDrawable(android.graphics.drawable.Drawable a0) {
        invalidateSelf();
    }

    public void scheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1, long a2) {
        scheduleSelf(a1, a2);
    }

    public void unscheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1) {
        unscheduleSelf(a1);
    }

    @Override
    public void draw(android.graphics.Canvas a0) {
        if (mDrawable != null) mDrawable.draw(a0);
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        if (mDrawable != null) mDrawable.setBounds(bounds);
    }

    @Override
    public void setAlpha(int alpha) {
        super.setAlpha(alpha);
        if (mDrawable != null) mDrawable.setAlpha(alpha);
    }

    @Override
    public int getAlpha() {
        return mDrawable != null ? mDrawable.getAlpha() : super.getAlpha();
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        super.setColorFilter(colorFilter);
        if (mDrawable != null) mDrawable.setColorFilter(colorFilter);
    }

    @Override
    public ColorFilter getColorFilter() {
        return mDrawable != null ? mDrawable.getColorFilter() : super.getColorFilter();
    }

    @Override
    public boolean setState(int[] stateSet) {
        boolean changed = super.setState(stateSet);
        if (mDrawable != null && mDrawable.setState(stateSet)) changed = true;
        return changed;
    }

    @Override
    public int[] getState() {
        return mDrawable != null ? mDrawable.getState() : super.getState();
    }

    @Override
    public boolean isStateful() {
        return super.isStateful() || (mDrawable != null && mDrawable.isStateful());
    }

    @Override
    public boolean setVisible(boolean visible, boolean restart) {
        boolean changed = super.setVisible(visible, restart);
        if (mDrawable != null) mDrawable.setVisible(visible, restart);
        return changed;
    }

    @Override
    public boolean getPadding(Rect padding) {
        return mDrawable != null ? mDrawable.getPadding(padding) : super.getPadding(padding);
    }

    @Override
    public int getIntrinsicWidth() {
        return mDrawable != null ? mDrawable.getIntrinsicWidth() : -1;
    }

    @Override
    public int getIntrinsicHeight() {
        return mDrawable != null ? mDrawable.getIntrinsicHeight() : -1;
    }

    @Override
    public int getMinimumWidth() {
        return mDrawable != null ? mDrawable.getMinimumWidth() : 0;
    }

    @Override
    public int getMinimumHeight() {
        return mDrawable != null ? mDrawable.getMinimumHeight() : 0;
    }

    @Override
    public int getOpacity() {
        return mDrawable != null ? mDrawable.getOpacity() : android.graphics.PixelFormat.TRANSLUCENT;
    }

    @Override
    public Drawable mutate() {
        if (mDrawable != null) mDrawable.mutate();
        return this;
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }
}
