package android.view.animation;

import android.view.View;

/** Guest translation tween animation, with absolute pixel deltas. */
public class TranslateAnimation extends Animation {
    private final float mFromXDelta;
    private final float mToXDelta;
    private final float mFromYDelta;
    private final float mToYDelta;

    public TranslateAnimation(float fromXDelta, float toXDelta,
                              float fromYDelta, float toYDelta) {
        mFromXDelta = fromXDelta;
        mToXDelta = toXDelta;
        mFromYDelta = fromYDelta;
        mToYDelta = toYDelta;
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        view.setTranslationX(mFromXDelta
                + (mToXDelta - mFromXDelta) * interpolatedTime);
        view.setTranslationY(mFromYDelta
                + (mToYDelta - mFromYDelta) * interpolatedTime);
    }
}
