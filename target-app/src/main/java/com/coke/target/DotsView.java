package com.coke.target;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/**
 * Three-dot loading animation, locally drawn and driven by ValueAnimator.
 */
final class DotsView extends View implements ValueAnimator.AnimatorUpdateListener {
    private static final float PHASE_OFFSET = 0.1636f;

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private ValueAnimator animator;
    private float phase;
    private int dotSizeDp = 12;
    private int dotGapDp = 7;

    DotsView(Context context) {
        super(context);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xFF697587);
    }

    void setStyle(int dotSizeDp, int dotGapDp, int color) {
        this.dotSizeDp = dotSizeDp;
        this.dotGapDp = dotGapDp;
        paint.setColor(color);
        requestLayout();
        invalidate();
    }

    void start() {
        if (animator == null) {
            animator = ValueAnimator.ofFloat(0f, 1f);
            animator.setDuration(1100L);
            animator.setRepeatCount(ValueAnimator.INFINITE);
            animator.setRepeatMode(ValueAnimator.RESTART);
            animator.addUpdateListener(this);
        }
        if (!animator.isRunning()) {
            animator.start();
        }
    }

    void stop() {
        if (animator != null && animator.isStarted()) {
            animator.cancel();
        }
    }

    @Override
    public void onAnimationUpdate(ValueAnimator animation) {
        Object value = animation.getAnimatedValue();
        if (value instanceof Number) {
            phase = ((Number) value).floatValue();
        }
        invalidate();
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        // LoadingIndicatorView starts hidden. A hidden parent must not start an
        // infinite animator merely because its child became attached.
        if (isShown()) {
            start();
        } else {
            stop();
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        stop();
        super.onDetachedFromWindow();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int dot = dp(dotSizeDp);
        int rise = dp(3);
        int width = dot * 3 + dp(dotGapDp) * 2;
        int height = dot + rise * 2;
        setMeasuredDimension(
                resolveSize(width, widthMeasureSpec),
                resolveSize(height, heightMeasureSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        int dot = dp(dotSizeDp);
        int gap = dp(dotGapDp);
        int rise = dp(3);
        float radius = dot * 0.5f;
        float left = (getWidth() - (dot * 3 + gap * 2)) * 0.5f;
        float baseY = getHeight() * 0.5f;

        for (int i = 0; i < 3; i++) {
            float t = (phase - i * PHASE_OFFSET + 1f) % 1f;
            float lift;
            if (t < 0.2f) {
                lift = t / 0.2f;
            } else if (t < 0.4f) {
                lift = 1f - (t - 0.2f) / 0.2f;
            } else {
                lift = 0f;
            }
            int alpha = 63 + (int) (192f * lift + 0.5f);
            paint.setAlpha(alpha);
            canvas.drawCircle(
                    left + radius + i * (dot + gap),
                    baseY - lift * rise,
                    radius,
                    paint);
        }
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }
}
