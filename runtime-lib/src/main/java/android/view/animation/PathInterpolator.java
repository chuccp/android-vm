package android.view.animation;

/** Guest cubic-bezier path interpolator used by XML animation resources. */
public class PathInterpolator implements Interpolator {
    private final float mX1;
    private final float mY1;
    private final float mX2;
    private final float mY2;

    public PathInterpolator(float x1, float y1, float x2, float y2) {
        mX1 = x1;
        mY1 = y1;
        mX2 = x2;
        mY2 = y2;
    }

    @Override
    public float getInterpolation(float input) {
        if (input <= 0f) return 0f;
        if (input >= 1f) return 1f;
        // Solve x(t) = input by bisection; x(t) is monotonic for valid curves.
        float low = 0f;
        float high = 1f;
        for (int i = 0; i < 24; i++) {
            float mid = (low + high) * 0.5f;
            if (cubic(mid, mX1, mX2) < input) {
                low = mid;
            } else {
                high = mid;
            }
        }
        return cubic((low + high) * 0.5f, mY1, mY2);
    }

    private static float cubic(float t, float p1, float p2) {
        float u = 1f - t;
        return 3f * u * u * t * p1 + 3f * u * t * t * p2 + t * t * t;
    }
}
