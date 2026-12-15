package android.view.animation;

import android.view.View;

/** Guest rotation tween animation. */
public class RotateAnimation extends Animation {
    private final float mFromDegrees;
    private final float mToDegrees;
    private final float mPivotX;
    private final float mPivotY;
    private final boolean mHasPivot;

    public RotateAnimation(float fromDegrees, float toDegrees) {
        this(fromDegrees, toDegrees, 0f, 0f, false);
    }

    public RotateAnimation(float fromDegrees, float toDegrees,
                           float pivotX, float pivotY) {
        this(fromDegrees, toDegrees, pivotX, pivotY, true);
    }

    private RotateAnimation(float fromDegrees, float toDegrees,
                            float pivotX, float pivotY, boolean hasPivot) {
        mFromDegrees = fromDegrees;
        mToDegrees = toDegrees;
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
        view.setRotation(mFromDegrees
                + (mToDegrees - mFromDegrees) * interpolatedTime);
    }
}
