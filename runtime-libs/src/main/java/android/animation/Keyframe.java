package android.animation;

/**
 * One value at a fraction of a property animation timeline.
 */
public final class Keyframe {
    private float mFraction;
    private Object mValue;
    private TimeInterpolator mInterpolator;
    private final int mType;

    private Keyframe(float fraction, Object value, int type) {
        mFraction = fraction;
        mValue = value;
        mType = type;
    }

    public static Keyframe ofFloat(float fraction, float value) {
        return new Keyframe(fraction, value, 0);
    }

    public static Keyframe ofInt(float fraction, int value) {
        return new Keyframe(fraction, value, 1);
    }

    public static Keyframe ofObject(float fraction, Object value) {
        return new Keyframe(fraction, value, 2);
    }

    public float getFraction() {
        return mFraction;
    }

    public void setFraction(float fraction) {
        mFraction = fraction;
    }

    public Object getValue() {
        return mValue;
    }

    public void setValue(Object value) {
        mValue = value;
    }

    public TimeInterpolator getInterpolator() {
        return mInterpolator;
    }

    public void setInterpolator(TimeInterpolator interpolator) {
        mInterpolator = interpolator;
    }

    public Class getType() {
        return mType == 0 ? Float.class : (mType == 1 ? Integer.class : Object.class);
    }
}
