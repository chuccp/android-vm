package com.dexvm.host.legacy;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;

/** Android Drawable-level clipping for guest images with per-corner radii. */
final class HostRoundedDrawable extends Drawable {
    private final Drawable base;
    private final float[] radii;
    private final Path path = new Path();
    private final RectF bounds = new RectF();

    HostRoundedDrawable(Drawable base, float[] radii) {
        this.base = base;
        this.radii = radii.clone();
    }

    static Drawable unwrap(Drawable drawable) {
        return drawable instanceof HostRoundedDrawable
                ? ((HostRoundedDrawable) drawable).base
                : drawable;
    }

    @Override
    public void draw(Canvas canvas) {
        Rect drawBounds = getBounds();
        if (drawBounds.isEmpty()) return;
        int save = canvas.save();
        bounds.set(drawBounds);
        path.reset();
        path.addRoundRect(bounds, radii, Path.Direction.CW);
        canvas.clipPath(path);
        base.setBounds(drawBounds);
        base.draw(canvas);
        canvas.restoreToCount(save);
    }

    @Override
    protected void onBoundsChange(Rect newBounds) {
        base.setBounds(newBounds);
    }

    @Override
    public void setAlpha(int alpha) {
        base.setAlpha(alpha);
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        base.setColorFilter(colorFilter);
    }

    @Override
    public int getOpacity() {
        return base.getOpacity();
    }
}
