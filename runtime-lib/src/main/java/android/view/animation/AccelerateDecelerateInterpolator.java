package android.view.animation;

/**
 * Guest 侧 android.view.animation.AccelerateDecelerateInterpolator（lib owner）。
 *
 * <p>两端慢中间快的余弦插值。
 */
public class AccelerateDecelerateInterpolator implements Interpolator {

    public AccelerateDecelerateInterpolator() {
    }

    @Override
    public float getInterpolation(float input) {
        return (float) (Math.cos((input + 1) * Math.PI) / 2.0f) + 0.5f;
    }
}
