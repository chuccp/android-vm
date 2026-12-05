package android.view.animation;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

public class TranslateAnimation extends Animation {
    private final int mFromXType;
    private final float mFromXValue;
    private final int mToXType;
    private final float mToXValue;
    private final int mFromYType;
    private final float mFromYValue;
    private final int mToYType;
    private final float mToYValue;

    public TranslateAnimation(Context context, AttributeSet attrs) {
        this(ABSOLUTE, 0f, ABSOLUTE, 0f, ABSOLUTE, 0f, ABSOLUTE, 0f);
    }

    public TranslateAnimation(float fromXDelta, float toXDelta,
                              float fromYDelta, float toYDelta) {
        this(ABSOLUTE, fromXDelta, ABSOLUTE, toXDelta,
                ABSOLUTE, fromYDelta, ABSOLUTE, toYDelta);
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
    }

    @Override
    protected void applyToView(View view, float t) {
        float fromX = resolve(mFromXType, mFromXValue, mWidth);
        float toX = resolve(mToXType, mToXValue, mWidth);
        float fromY = resolve(mFromYType, mFromYValue, mHeight);
        float toY = resolve(mToYType, mToYValue, mHeight);
        view.setTranslationX(fromX + (toX - fromX) * t);
        view.setTranslationY(fromY + (toY - fromY) * t);
    }

    private static float resolve(int type, float value, int size) {
        return type == RELATIVE_TO_SELF ? value * size : value;
    }
}
