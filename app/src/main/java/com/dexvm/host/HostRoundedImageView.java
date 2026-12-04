package com.dexvm.host;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Path;
import android.graphics.RectF;
import android.widget.ImageView;

/** ImageView with optional per-corner, view-space clipping for guest RoundedImageView. */
final class HostRoundedImageView extends ImageView {
    private final Path clipPath = new Path();
    private final RectF bounds = new RectF();
    private float[] radii;

    HostRoundedImageView(Context context) {
        super(context);
        setScaleType(ScaleType.FIT_CENTER);
    }

    void setCornerRadii(float[] values) {
        radii = values != null && values.length == 8 ? values.clone() : null;
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (radii == null || getWidth() <= 0 || getHeight() <= 0) {
            super.onDraw(canvas);
            return;
        }
        int save = canvas.save();
        bounds.set(0f, 0f, getWidth(), getHeight());
        clipPath.reset();
        clipPath.addRoundRect(bounds, radii, Path.Direction.CW);
        canvas.clipPath(clipPath);
        super.onDraw(canvas);
        canvas.restoreToCount(save);
    }
}
