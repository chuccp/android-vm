package android.view.animation;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

public class RotateAnimation extends Animation {
    private final float mFromDegrees;
    private final float mToDegrees;
    private final float mPivotX;
    private final float mPivotY;

    public RotateAnimation(Context context, AttributeSet attrs) {
        this(0f, 360f);
    }

    public RotateAnimation(float fromDegrees, float toDegrees) {
        this(fromDegrees, toDegrees, 0.5f, 0.5f);
    }

    public RotateAnimation(float fromDegrees, float toDegrees,
                           float pivotX, float pivotY) {
        mFromDegrees = fromDegrees;
        mToDegrees = toDegrees;
        mPivotX = pivotX;
        mPivotY = pivotY;
    }

    @Override
    protected void applyToView(View view, float t) {
        view.setRotation(mFromDegrees + (mToDegrees - mFromDegrees) * t);
        view.setPivotX(mPivotX <= 1f ? mPivotX * mWidth : mPivotX);
        view.setPivotY(mPivotY <= 1f ? mPivotY * mHeight : mPivotY);
    }
}
