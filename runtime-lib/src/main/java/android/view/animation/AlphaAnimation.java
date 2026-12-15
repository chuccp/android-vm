package android.view.animation;

import android.view.View;

/** Guest alpha tween animation. */
public class AlphaAnimation extends Animation {
    private final float mFromAlpha;
    private final float mToAlpha;

    public AlphaAnimation(float fromAlpha, float toAlpha) {
        mFromAlpha = fromAlpha;
        mToAlpha = toAlpha;
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        view.setAlpha(mFromAlpha + (mToAlpha - mFromAlpha) * interpolatedTime);
    }
}
