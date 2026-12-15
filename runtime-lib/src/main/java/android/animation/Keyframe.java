package android.animation;

/** A single keyframe used by keyframe property animations. */
public final class Keyframe {
    private final float mFraction;
    private final Object mValue;
    private TimeInterpolator mInterpolator;

    private Keyframe(float fraction, Object value) {
        mFraction = fraction;
        mValue = value;
    }

    public static Keyframe ofFloat(float fraction, float value) {
        return new Keyframe(fraction, Float.valueOf(value));
    }

    public static Keyframe ofInt(float fraction, int value) {
        return new Keyframe(fraction, Integer.valueOf(value));
    }

    public float getFraction() {
        return mFraction;
    }

    public Object getValue() {
        return mValue;
    }

    public float getFloatValue() {
        return mValue instanceof Number ? ((Number) mValue).floatValue() : 0f;
    }

    public void setInterpolator(TimeInterpolator interpolator) {
        mInterpolator = interpolator;
    }

    public TimeInterpolator getInterpolator() {
        return mInterpolator;
    }
}
