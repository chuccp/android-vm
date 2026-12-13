package android.view.animation;

/**
 * Guest 侧 android.view.animation.AccelerateInterpolator（lib owner）。
 *
 * <p>加速插值：先慢后快。
 */
public class AccelerateInterpolator implements Interpolator {

    private final float mFactor;

    public AccelerateInterpolator() {
        mFactor = 1.0f;
    }

    public AccelerateInterpolator(float factor) {
        mFactor = factor;
    }

    @Override
    public float getInterpolation(float input) {
        if (mFactor == 1.0f) {
            return input * input;
        }
        return (float) Math.pow(input, 2.0f * mFactor);
    }
}
