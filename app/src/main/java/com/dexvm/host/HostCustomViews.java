package com.dexvm.host;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.os.SystemClock;
import android.view.View;

/** Host-side materializations for TVClaw's small custom Canvas widgets. */
final class HostCustomViews {
    private HostCustomViews() {
    }
}

final class HostFocusRingView extends View {
    private static final int FOCUS = 0xFFFFC142;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private boolean active;
    private float radiusCss = 14f;

    HostFocusRingView(Context context) {
        super(context);
        paint.setStyle(Paint.Style.STROKE);
    }

    void setActive(boolean value) {
        if (active == value) return;
        active = value;
        invalidate();
    }

    void setRadiusCss(float value) {
        radiusCss = value;
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (!active || getWidth() <= 0 || getHeight() <= 0) return;
        float scale = Math.max(getResources().getDisplayMetrics().widthPixels,
                getResources().getDisplayMetrics().heightPixels) / 1920f;
        if (scale <= 0f) scale = 1f;
        float glow = 11f * scale;
        float ring = 4f * scale;
        float inset = glow - ring;
        float radius = radiusCss * scale;
        int bands = 4;
        float band = inset / bands;
        rect.set(band, band, getWidth() - band, getHeight() - band);
        for (int i = 0; i < bands; i++) {
            paint.setColor((Math.max(0, 62 - i * 15) << 24) | (FOCUS & 0x00FFFFFF));
            paint.setStrokeWidth(band);
            float rr = radius - band * i;
            canvas.drawRoundRect(rect, Math.max(0f, rr), Math.max(0f, rr), paint);
        }
        rect.set(inset, inset, getWidth() - inset, getHeight() - inset);
        paint.setColor(FOCUS);
        paint.setStrokeWidth(ring);
        canvas.drawRoundRect(rect, radius, radius, paint);
    }
}

final class HostDotsView extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    HostDotsView(Context context) {
        super(context);
        paint.setColor(0xFF3D8BFF);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float scale = Math.max(getResources().getDisplayMetrics().widthPixels,
                getResources().getDisplayMetrics().heightPixels) / 1920f;
        float size = Math.max(3f, 8f * scale);
        float gap = Math.max(2f, 5f * scale);
        float phase = (SystemClock.uptimeMillis() % 1100L) / 1100f;
        float cy = getHeight() / 2f;
        for (int i = 0; i < 3; i++) {
            float t = (phase - i * 0.1636f + 1f) % 1f;
            float lift = t < 0.3f ? t / 0.3f : t < 0.6f ? 1f - (t - 0.3f) / 0.3f : 0f;
            paint.setAlpha(63 + Math.round(192 * lift));
            canvas.drawCircle(size / 2f + i * (size + gap), cy - lift * 3f * scale,
                    size / 2f, paint);
        }
        postInvalidateOnAnimation();
    }
}

final class HostMicDotView extends View {
    private final Paint glow = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint core = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint center = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int color = 0xFF3D8BFF;

    HostMicDotView(Context context) {
        super(context);
        center.setColor(0xFFFFFFFF);
        setColor(color);
    }

    void setColor(int value) {
        color = value;
        core.setColor(value);
        glow.setColor((value & 0x00FFFFFF) | 0x66000000);
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float cx = getWidth() / 2f;
        float cy = getHeight() / 2f;
        float radius = Math.min(getWidth(), getHeight()) / 2f;
        float phase = (SystemClock.uptimeMillis() % 2400L) / 2400f;
        float breath = 1f - Math.abs(phase * 2f - 1f);
        glow.setAlpha(Math.round(breath * 140));
        canvas.drawCircle(cx, cy, radius * (0.72f + 0.28f * breath), glow);
        canvas.drawCircle(cx, cy, radius * 0.62f, core);
        canvas.drawCircle(cx, cy, radius * 0.16f, center);
        postInvalidateOnAnimation();
    }
}
