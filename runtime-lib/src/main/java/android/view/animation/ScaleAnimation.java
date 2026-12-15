package android.view.animation;

import android.view.View;

/** Guest scale tween animation. */
public class ScaleAnimation extends Animation {
    private final float mFromXScale;
    private final float mToXScale;
    private final float mFromYScale;
    private final float mToYScale;
    private final float mPivotX;
    private final float mPivotY;
    private final boolean mHasPivot;

    public ScaleAnimation(float fromXScale, float toXScale,
                          float fromYScale, float toYScale) {
        this(fromXScale, toXScale, fromYScale, toYScale, 0f, 0f, false);
    }

    public ScaleAnimation(float fromXScale, float toXScale,
                          float fromYScale, float toYScale,
                          float pivotX, float pivotY) {
        this(fromXScale, toXScale, fromYScale, toYScale, pivotX, pivotY, true);
    }

    private ScaleAnimation(float fromXScale, float toXScale,
                           float fromYScale, float toYScale,
                           float pivotX, float pivotY, boolean hasPivot) {
        mFromXScale = fromXScale;
        mToXScale = toXScale;
        mFromYScale = fromYScale;
        mToYScale = toYScale;
        mPivotX = pivotX;
        mPivotY = pivotY;
        mHasPivot = hasPivot;
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        if (mHasPivot) {
            view.setPivotX(mPivotX);
            view.setPivotY(mPivotY);
        }
        view.setScaleX(mFromXScale + (mToXScale - mFromXScale) * interpolatedTime);
        view.setScaleY(mFromYScale + (mToYScale - mFromYScale) * interpolatedTime);
    }
}
