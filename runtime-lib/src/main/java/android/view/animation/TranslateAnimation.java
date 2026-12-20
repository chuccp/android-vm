package android.view.animation;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.view.ViewParent;

/** Guest translation tween animation, with absolute pixel deltas. */
public class TranslateAnimation extends Animation {
    private float mFromXDelta;
    private float mToXDelta;
    private float mFromYDelta;
    private float mToYDelta;
    private int mFromXType = 0;
    private int mToXType = 0;
    private int mFromYType = 0;
    private int mToYType = 0;
    private float mFromXValue;
    private float mToXValue;
    private float mFromYValue;
    private float mToYValue;

    public TranslateAnimation(float fromXDelta, float toXDelta,
                              float fromYDelta, float toYDelta) {
        mFromXDelta = fromXDelta;
        mToXDelta = toXDelta;
        mFromYDelta = fromYDelta;
        mToYDelta = toYDelta;
    }

    public TranslateAnimation(int fromXType, float fromXValue, int toXType, float toXValue,
                              int fromYType, float fromYValue, int toYType, float toYValue) {
        mFromXType = fromXType;
        mFromXValue = fromXValue;
        mToXType = toXType;
        mToXValue = toXValue;
        mFromYType = fromYType;
        mFromYValue = fromYValue;
        mToYType = toYType;
        mToYValue = toYValue;
        mFromXDelta = fromXValue;
        mToXDelta = toXValue;
        mFromYDelta = fromYValue;
        mToYDelta = toYValue;
    }

    public TranslateAnimation(Context context, AttributeSet attrs) {
    }

    private static float resolve(int type, float value, int selfSize, int parentSize) {
        if (type == Animation.RELATIVE_TO_SELF) return value * selfSize;
        if (type == Animation.RELATIVE_TO_PARENT) return value * parentSize;
        return value;
    }

    @Override
    protected void applyToView(View view, float interpolatedTime) {
        if (view == null) return;
        float fromX = mFromXDelta;
        float toX = mToXDelta;
        float fromY = mFromYDelta;
        float toY = mToYDelta;
        if (mFromXType != 0 || mToXType != 0 || mFromYType != 0 || mToYType != 0) {
            int w = view.getWidth();
            int h = view.getHeight();
            ViewParent parent = view.getParent();
            int pw = w;
            int ph = h;
            if (parent instanceof View) {
                pw = ((View) parent).getWidth();
                ph = ((View) parent).getHeight();
            }
            fromX = resolve(mFromXType, mFromXValue, w, pw);
            toX = resolve(mToXType, mToXValue, w, pw);
            fromY = resolve(mFromYType, mFromYValue, h, ph);
            toY = resolve(mToYType, mToYValue, h, ph);
        }
        view.setTranslationX(fromX + (toX - fromX) * interpolatedTime);
        view.setTranslationY(fromY + (toY - fromY) * interpolatedTime);
    }
}
