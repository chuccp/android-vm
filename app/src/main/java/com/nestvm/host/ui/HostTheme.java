package com.nestvm.host.ui;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;

final class HostTheme {
    static final int BG_TOP = 0xFFF9FCFF;
    static final int BG_BOTTOM = 0xFFE3ECF8;
    static final int CARD = 0xFFFFFFFF;
    static final int CARD_SOFT = 0xF2FFFFFF;
    static final int TEXT = 0xFF161B26;
    static final int TEXT_SECONDARY = 0xFF697587;
    static final int ACCENT = 0xFF315CAB;
    static final int DIAG_BG = 0xFF071C24;
    static final int DIAG_TEXT = 0xFFB7D8D0;

    private HostTheme() {}

    static int dp(Context context, float value) {
        return Math.round(value * context.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable card(Context context, int color, float radiusDp) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(dp(context, radiusDp));
        return drawable;
    }

    static GradientDrawable card(Context context, int color, float radiusDp,
                                 int strokeColor, float strokeDp) {
        GradientDrawable drawable = card(context, color, radiusDp);
        drawable.setStroke(Math.max(1, dp(context, strokeDp)), strokeColor);
        return drawable;
    }

    static GradientDrawable dashedCard(Context context, int fillColor, float radiusDp,
                                       int strokeColor, float strokeDp,
                                       float dashDp, float gapDp) {
        GradientDrawable drawable = card(context, fillColor, radiusDp);
        drawable.setStroke(Math.max(1, dp(context, strokeDp)), strokeColor,
                dp(context, dashDp), dp(context, gapDp));
        return drawable;
    }

    /** 带内发光描边的卡片：多层低透明度圆角描边叠出光晕，白色背景上也清晰可见。 */
    static Drawable glowCard(Context context, int fillColor, float radiusDp,
                             int strokeColor, int glowColor) {
        return new GlowCardDrawable(context, fillColor, radiusDp, strokeColor, glowColor);
    }

    private static final class GlowCardDrawable extends Drawable {
        private final float density;
        private final int fillColor;
        private final float radiusPx;
        private final int strokeColor;
        private final int glowColor;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF rect = new RectF();

        GlowCardDrawable(Context context, int fillColor, float radiusDp,
                         int strokeColor, int glowColor) {
            this.density = context.getResources().getDisplayMetrics().density;
            this.fillColor = fillColor;
            this.radiusPx = radiusDp * density;
            this.strokeColor = strokeColor;
            this.glowColor = glowColor;
        }

        private int dp(float v) {
            return Math.max(1, Math.round(v * density));
        }

        @Override
        public void draw(Canvas canvas) {
            Rect b = getBounds();
            if (b.isEmpty()) return;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(fillColor);
            rect.set(b);
            canvas.drawRoundRect(rect, radiusPx, radiusPx, paint);

            // 由外向内依次加深的光晕环。
            paint.setStyle(Paint.Style.STROKE);
            float[] insets = {0.6f, 1.8f, 3.0f};
            float[] widths = {2.6f, 1.8f, 1.2f};
            int[] alphas = {26, 44, 70};
            for (int i = 0; i < insets.length; i++) {
                float half = dp(widths[i]) / 2f;
                float inset = dp(insets[i]) + half;
                rect.set(b.left + inset, b.top + inset, b.right - inset, b.bottom - inset);
                if (rect.width() <= 0 || rect.height() <= 0) continue;
                paint.setStrokeWidth(dp(widths[i]));
                paint.setColor(withAlpha(glowColor, alphas[i]));
                float r = Math.max(0f, radiusPx - inset);
                canvas.drawRoundRect(rect, r, r, paint);
            }
            // 最外层实线描边。
            float edgeHalf = dp(1.1f) / 2f;
            rect.set(b.left + edgeHalf, b.top + edgeHalf, b.right - edgeHalf, b.bottom - edgeHalf);
            paint.setStrokeWidth(dp(1.1f));
            paint.setColor(strokeColor);
            canvas.drawRoundRect(rect, Math.max(0f, radiusPx - edgeHalf),
                    Math.max(0f, radiusPx - edgeHalf), paint);
        }

        private static int withAlpha(int color, int alpha) {
            return (color & 0x00FFFFFF) | (Math.min(255, alpha) << 24);
        }

        @Override
        public void setAlpha(int alpha) {}

        @Override
        public void setColorFilter(ColorFilter colorFilter) {}

        @Override
        public int getOpacity() {
            return PixelFormat.TRANSLUCENT;
        }
    }
}
