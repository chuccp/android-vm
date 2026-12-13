package android.view.animation;

/**
 * Guest 侧 android.view.animation.OvershootInterpolator（lib owner）。
 *
 * <p>超出后回弹插值。
 */
public class OvershootInterpolator implements Interpolator {

    private final float mTension;

    public OvershootInterpolator() {
        mTension = 2.0f;
    }

    public OvershootInterpolator(float tension) {
        mTension = tension;
    }

    @Override
    public float getInterpolation(float t) {
        float t1 = t - 1.0f;
        return t1 * t1 * ((mTension + 1) * t1 + mTension) + 1.0f;
    }
}
