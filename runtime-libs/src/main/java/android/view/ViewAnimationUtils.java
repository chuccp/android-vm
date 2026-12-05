package android.view;

import android.animation.Animator;
import android.animation.TimeInterpolator;
import android.animation.ValueAnimator;

/** View animation helpers backed by the guest ValueAnimator frame pump. */
public final class ViewAnimationUtils {
    private ViewAnimationUtils() { }

    public static Animator createCircularReveal(View view, int centerX, int centerY,
                                                float startRadius, float endRadius) {
        if (view == null) throw new NullPointerException("view");
        final ValueAnimator animator = ValueAnimator.ofFloat(startRadius, endRadius);
        animator.addUpdateListener(animation -> {
            float radius = (Float) animation.getAnimatedValue();
            float progress = Math.max(0f, Math.min(1f,
                    Math.abs(radius - startRadius)
                            / Math.max(1f, Math.abs(endRadius - startRadius))));
            view.setAlpha(startRadius > endRadius ? 1f - progress : progress);
            float scale = 0.85f + 0.15f * progress;
            view.setScaleX(scale);
            view.setScaleY(scale);
            view.invalidate();
        });
        return animator;
    }
}
