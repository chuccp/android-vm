package android.view.animation;

/**
 * Guest 侧 android.view.animation.BounceInterpolator（lib owner）。
 *
 * <p>弹跳插值。
 */
public class BounceInterpolator implements Interpolator {

    public BounceInterpolator() {
    }

    @Override
    public float getInterpolation(float t) {
        t *= 1.1226f;
        if (t < 0.3535f) return bounce(t);
        if (t < 0.7408f) return bounce(t - 0.54719f) + 0.7f;
        if (t < 0.9644f) return bounce(t - 0.8526f) + 0.9f;
        return bounce(t - 1.0435f) + 0.95f;
    }

    private static float bounce(float t) {
        return t * t * 8.0f;
    }
}
