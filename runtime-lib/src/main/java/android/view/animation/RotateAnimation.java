package android.view.animation;

import android.view.View;

/** Guest rotation tween animation (AOSP RotateAnimation 构造面与枢轴语义). */
public class RotateAnimation extends Animation {
    private final float mFromDegrees;
    private final float mToDegrees;
    private final float mPivotX;
    private final float mPivotY;
    private final int mPivotXType;
    private final float mPivotXValue;
    private final int mPivotYType;
    private final float mPivotYValue;
    private final boolean mHasPivot;

    public RotateAnimation(float fromDegrees, float toDegrees) {
        this(fromDegrees, toDegrees, ABSOLUTE, 0f, ABSOLUTE, 0f);
    }

    public RotateAnimation(float fromDegrees, float toDegrees,
                           float pivotX, float pivotY) {
        this(fromDegrees, toDegrees, ABSOLUTE, pivotX, ABSOLUTE, pivotY);
    }

    public RotateAnimation(float fromDegrees, float toDegrees,
                           int pivotXType, float pivotXValue,
                           int pivotYType, float pivotYValue) {
        mFromDegrees = fromDegrees;
        mToDegrees = toDegrees;
        mPivotXType = pivotXType;
        mPivotXValue = pivotXValue;
        mPivotYType = pivotYType;
        mPivotYValue = pivotYValue;
        mPivotX = 0f;
        mPivotY = 0f;
        mHasPivot = true;
    }

    private float resolvePivot(int type, float value, int size, int parentSize) {
        switch (type) {
            case RELATIVE_TO_SELF:
                return value * (size > 0 ? size : 0);
            case RELATIVE_TO_PARENT:
                return value * (parentSize > 0 ? parentSize : 0);
            case ABSOLUTE:
            default:
                return value;
        }
    }

    @Override
    public void initialize(int width, int height, int parentWidth, int parentHeight) {
        super.initialize(width, height, parentWidth, parentHeight);
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        if (mHasPivot) {
            int w = mWidth > 0 ? mWidth : view.getWidth();
            int h = mHeight > 0 ? mHeight : view.getHeight();
            view.setPivotX(resolvePivot(mPivotXType, mPivotXValue, w, mParentWidth));
            view.setPivotY(resolvePivot(mPivotYType, mPivotYValue, h, mParentHeight));
        }
        view.setRotation(mFromDegrees
                + (mToDegrees - mFromDegrees) * interpolatedTime);
    }
}
