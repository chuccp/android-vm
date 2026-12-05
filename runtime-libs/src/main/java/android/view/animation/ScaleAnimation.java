package android.view.animation;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

public class ScaleAnimation extends Animation {
    private final float mFromX;
    private final float mToX;
    private final float mFromY;
    private final float mToY;
    private final float mPivotX;
    private final float mPivotY;

    public ScaleAnimation(Context context, AttributeSet attrs) {
        this(1f, 1f, 1f, 1f);
    }

    public ScaleAnimation(float fromX, float toX, float fromY, float toY) {
        this(fromX, toX, fromY, toY, 0.5f, 0.5f);
    }

    public ScaleAnimation(float fromX, float toX, float fromY, float toY,
                          float pivotX, float pivotY) {
        mFromX = fromX;
        mToX = toX;
        mFromY = fromY;
        mToY = toY;
        mPivotX = pivotX;
        mPivotY = pivotY;
    }

    @Override
    protected void applyToView(View view, float t) {
        view.setScaleX(mFromX + (mToX - mFromX) * t);
        view.setScaleY(mFromY + (mToY - mFromY) * t);
        view.setPivotX(mPivotX <= 1f ? mPivotX * mWidth : mPivotX);
        view.setPivotY(mPivotY <= 1f ? mPivotY * mHeight : mPivotY);
    }
}
