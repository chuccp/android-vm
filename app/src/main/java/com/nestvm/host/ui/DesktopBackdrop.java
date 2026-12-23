package com.nestvm.host.ui;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;

/** 桌面底色：浅色斜向渐变 + 两处柔和光晕，给图标网格提供干净但有层次的背景。 */
final class DesktopBackdrop extends Drawable {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int topColor;
    private final int bottomColor;
    private Shader baseShader;
    private Shader topGlow;
    private Shader bottomGlow;
    private float lastW;
    private float lastH;

    DesktopBackdrop(int topColor, int bottomColor) {
        this.topColor = topColor;
        this.bottomColor = bottomColor;
    }

    private void ensureShaders(float w, float h) {
        if (w == lastW && h == lastH) return;
        lastW = w;
        lastH = h;
        baseShader = new LinearGradient(0f, 0f, w, h,
                topColor, bottomColor, Shader.TileMode.CLAMP);
        topGlow = new RadialGradient(w * 0.88f, h * 0.05f, Math.max(w, h) * 0.42f,
                new int[] {0x385B9BE6, 0x005B9BE6}, null, Shader.TileMode.CLAMP);
        bottomGlow = new RadialGradient(w * 0.06f, h * 0.92f, Math.max(w, h) * 0.40f,
                new int[] {0x2E7FC8BC, 0x007FC8BC}, null, Shader.TileMode.CLAMP);
    }

    @Override
    public void draw(Canvas canvas) {
        float w = getBounds().width();
        float h = getBounds().height();
        if (w <= 0f || h <= 0f) return;
        ensureShaders(w, h);
        paint.setShader(baseShader);
        canvas.drawRect(0f, 0f, w, h, paint);
        paint.setShader(topGlow);
        canvas.drawCircle(w * 0.88f, h * 0.05f, Math.max(w, h) * 0.42f, paint);
        paint.setShader(bottomGlow);
        canvas.drawCircle(w * 0.06f, h * 0.92f, Math.max(w, h) * 0.40f, paint);
        paint.setShader(null);
    }

    @Override
    public void setAlpha(int alpha) {
        paint.setAlpha(alpha);
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        paint.setColorFilter(colorFilter);
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }
}
