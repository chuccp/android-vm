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
    private final int mPivotXType;
    private final int mPivotYType;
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

    public ScaleAnimation(float fromXScale, float toXScale,
                          float fromYScale, float toYScale,
                          int pivotXType, float pivotXValue,
                          int pivotYType, float pivotYValue) {
        mFromXScale = fromXScale;
        mToXScale = toXScale;
        mFromYScale = fromYScale;
        mToYScale = toYScale;
        mPivotX = pivotXValue;
        mPivotY = pivotYValue;
        mPivotXType = pivotXType;
        mPivotYType = pivotYType;
        mHasPivot = true;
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
        mPivotXType = ABSOLUTE;
        mPivotYType = ABSOLUTE;
        mHasPivot = hasPivot;
    }

    private float resolvePivot(float value, int type, int size) {
        if (type == RELATIVE_TO_SELF) return value * size;
        if (type == RELATIVE_TO_PARENT) return value * size;
        return value;
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        if (mHasPivot) {
            view.setPivotX(resolvePivot(mPivotX, mPivotXType, view.getWidth()));
            view.setPivotY(resolvePivot(mPivotY, mPivotYType, view.getHeight()));
        }
        view.setScaleX(mFromXScale + (mToXScale - mFromXScale) * interpolatedTime);
        view.setScaleY(mFromYScale + (mToYScale - mFromYScale) * interpolatedTime);
    }
}
