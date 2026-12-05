package android.view.animation;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

public class AlphaAnimation extends Animation {
    private final float mFromAlpha;
    private final float mToAlpha;

    public AlphaAnimation(Context context, AttributeSet attrs) {
        this(1f, 0f);
    }

    public AlphaAnimation(float fromAlpha, float toAlpha) {
        mFromAlpha = fromAlpha;
        mToAlpha = toAlpha;
    }

    @Override
    protected void applyToView(View view, float t) {
        view.setAlpha(mFromAlpha + (mToAlpha - mFromAlpha) * t);
    }

    @Override
    public boolean willChangeBounds() {
        return false;
    }

    @Override
    public boolean willChangeTransformationMatrix() {
        return false;
    }
}
