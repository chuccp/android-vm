package android.view.animation;

/**
 * Guest 侧 android.view.animation.AnticipateInterpolator（lib owner）。
 *
 * <p>先反向蓄力再前进插值。
 */
public class AnticipateInterpolator implements Interpolator {

    private final float mTension;

    public AnticipateInterpolator() {
        mTension = 2.0f;
    }

    public AnticipateInterpolator(float tension) {
        mTension = tension;
    }

    @Override
    public float getInterpolation(float t) {
        return t * t * ((mTension + 1) * t - mTension);
    }
}
