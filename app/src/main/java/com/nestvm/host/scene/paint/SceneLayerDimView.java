package com.nestvm.host.scene.paint;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

/**
 * WindowManager dim layer: drawn above all windows below the owning dialog/popup
 * layer and below that layer's own content, matching AOSP window composition.
 */
final class SceneLayerDimView extends View {
    private final Paint paint = new Paint();
    private int argb = 0;

    SceneLayerDimView(Context context) {
        super(context);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        setClickable(false);
        setFocusable(false);
    }

    void setDim(int color, float alpha) {
        int a = Math.max(0, Math.min(255, Math.round(alpha * 255f)));
        int next = (a << 24) | (color & 0xFFFFFF);
        if (next != argb) {
            argb = next;
            invalidate();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (Color.alpha(argb) == 0) return;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(argb);
        canvas.drawRect(0, 0, getWidth(), getHeight(), paint);
    }
}