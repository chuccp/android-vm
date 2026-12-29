package android.animation;

import android.util.Property;

/**
 * Guest property-value animation description. Values are resolved against a
 * target at start time and applied by ObjectAnimator through its fraction pump.
 */
public final class PropertyValuesHolder {
    private static final int MODE_FLOAT = 0;
    private static final int MODE_OBJECT = 1;
    private static final int MODE_KEYFRAMES = 2;
    private static final int MODE_INT = 3;

    private final String mPropertyName;
    private final Property mProperty;
    private int mMode;
    private float[] mFloatValues;
    private int[] mIntValues;
    private Object[] mObjectValues;
    private final Keyframe[] mKeyframes;
    private final TypeEvaluator mEvaluator;
    private Property mResolved;
    private Object mLastValue;

    private PropertyValuesHolder(String propertyName, Property property, int mode,
                                 float[] floatValues, Object[] objectValues,
                                 Keyframe[] keyframes, TypeEvaluator evaluator) {
        this(propertyName, property, mode, floatValues, null, objectValues,
                keyframes, evaluator);
    }

    private PropertyValuesHolder(String propertyName, Property property, int mode,
                                 float[] floatValues, int[] intValues,
                                 Object[] objectValues, Keyframe[] keyframes,
                                 TypeEvaluator evaluator) {
        mPropertyName = propertyName;
        mProperty = property;
        mMode = mode;
        mFloatValues = floatValues;
        mIntValues = intValues;
        mObjectValues = objectValues;
        mKeyframes = keyframes;
        mEvaluator = evaluator;
    }

    public static PropertyValuesHolder ofFloat(String propertyName, float... values) {
        return new PropertyValuesHolder(propertyName, null, MODE_FLOAT, values,
                null, null, null);
    }

    public static PropertyValuesHolder ofFloat(Property property, float... values) {
        return new PropertyValuesHolder(null, property, MODE_FLOAT, values,
                null, null, null);
    }

    public static PropertyValuesHolder ofInt(Property property, int... values) {
        return new PropertyValuesHolder(null, property, MODE_INT, null, values,
                null, null, null);
    }

    public static PropertyValuesHolder ofObject(Property property,
                                                TypeEvaluator evaluator,
                                                Object... values) {
        return new PropertyValuesHolder(null, property, MODE_OBJECT, null,
                values, null, evaluator);
    }

    public static PropertyValuesHolder ofKeyframe(Property property,
                                                  Keyframe... values) {
        return new PropertyValuesHolder(null, property, MODE_KEYFRAMES, null,
                null, values, null);
    }

    public static PropertyValuesHolder ofInt(String propertyName, int... values) {
        return new PropertyValuesHolder(propertyName, null, MODE_INT, null, values,
                null, null, null);
    }

    static PropertyValuesHolder ofPropertyInt(Property property, int... values) {
        return new PropertyValuesHolder(null, property, MODE_INT, null, values,
                null, null, null);
    }

    public static PropertyValuesHolder ofKeyframe(String propertyName,
                                                  Keyframe... values) {
        return new PropertyValuesHolder(propertyName, null, MODE_KEYFRAMES, null,
                null, values, null);
    }

    public static PropertyValuesHolder ofObject(String propertyName,
                                                TypeEvaluator evaluator,
                                                Object... values) {
        return new PropertyValuesHolder(propertyName, null, MODE_OBJECT, null,
                values, null, evaluator);
    }

    static PropertyValuesHolder ofProperty(Property property, float... values) {
        return new PropertyValuesHolder(null, property, MODE_FLOAT, values,
                null, null, null);
    }

    static PropertyValuesHolder ofPropertyObject(Property property,
                                                 TypeEvaluator evaluator,
                                                 Object... values) {
        return new PropertyValuesHolder(null, property, MODE_OBJECT, null,
                values, null, evaluator);
    }

    public String getPropertyName() {
        return mPropertyName;
    }

    /** AOSP 公开签名：动态替换值序列。 */
    public void setFloatValues(float... values) {
        mMode = MODE_FLOAT;
        mFloatValues = values;
        mIntValues = null;
        mObjectValues = null;
    }

    /** AOSP 公开签名：动态替换值序列。 */
    public void setIntValues(int... values) {
        mMode = MODE_INT;
        mIntValues = values;
        mFloatValues = null;
        mObjectValues = null;
    }

    /** AOSP 公开签名：动态替换值序列。 */
    public void setObjectValues(Object... values) {
        mMode = MODE_OBJECT;
        mObjectValues = values;
        mFloatValues = null;
        mIntValues = null;
    }

    public void setEvaluator(TypeEvaluator evaluator) {
    }

    void setup(Object target) {
        if (mResolved != null) return;
        mResolved = mProperty != null
                ? mProperty
                : Property.of(target.getClass(), Object.class, mPropertyName);
    }

    void apply(Object target, float fraction) {
        if (target == null) return;
        setup(target);
        Object value = valueAt(fraction);
        mLastValue = value;
        if (value == null) return;
        mResolved.set(target, value);
    }

    Object getLastValue() {
        return mLastValue;
    }

    /** ValueAnimator 使用：不依赖 target/Property，直接求当前插值。 */
    Object valueAtFraction(float fraction) {
        return valueAt(fraction);
    }

    private Object valueAt(float fraction) {
        if (mMode == MODE_INT) {
            if (mIntValues == null || mIntValues.length == 0) return Integer.valueOf(0);
            if (mIntValues.length == 1) return Integer.valueOf(mIntValues[0]);
            float scaled = clamp(fraction) * (mIntValues.length - 1);
            int index = (int) scaled;
            if (index >= mIntValues.length - 1) {
                return Integer.valueOf(mIntValues[mIntValues.length - 1]);
            }
            float local = scaled - index;
            return Integer.valueOf((int) (mIntValues[index]
                    + (mIntValues[index + 1] - mIntValues[index]) * local));
        }
        if (mMode == MODE_FLOAT) {
            if (mFloatValues == null || mFloatValues.length == 0) return null;
            if (mFloatValues.length == 1) return Float.valueOf(mFloatValues[0]);
            float scaled = clamp(fraction) * (mFloatValues.length - 1);
            int index = (int) scaled;
            if (index >= mFloatValues.length - 1) {
                return Float.valueOf(mFloatValues[mFloatValues.length - 1]);
            }
            float local = scaled - index;
            return Float.valueOf(mFloatValues[index]
                    + (mFloatValues[index + 1] - mFloatValues[index]) * local);
        }
        if (mMode == MODE_KEYFRAMES) {
            if (mKeyframes == null || mKeyframes.length == 0) return null;
            if (mKeyframes.length == 1) return mKeyframes[0].getValue();
            float f = clamp(fraction);
            for (int i = 0; i < mKeyframes.length - 1; i++) {
                Keyframe start = mKeyframes[i];
                Keyframe end = mKeyframes[i + 1];
                if (f <= end.getFraction()) {
                    float span = Math.max(0.000001f,
                            end.getFraction() - start.getFraction());
                    float local = (f - start.getFraction()) / span;
                    local = Math.max(0f, Math.min(1f, local));
                    TimeInterpolator interpolator = start.getInterpolator();
                    if (interpolator != null) local = interpolator.getInterpolation(local);
                    return Float.valueOf(start.getFloatValue()
                            + (end.getFloatValue() - start.getFloatValue()) * local);
                }
            }
            return mKeyframes[mKeyframes.length - 1].getValue();
        }
        if (mObjectValues == null || mObjectValues.length == 0) return null;
        if (mObjectValues.length == 1) return mObjectValues[0];
        float scaled = clamp(fraction) * (mObjectValues.length - 1);
        int index = (int) scaled;
        if (index >= mObjectValues.length - 1) {
            return mObjectValues[mObjectValues.length - 1];
        }
        if (mEvaluator == null) return mObjectValues[index];
        return mEvaluator.evaluate(scaled - index, mObjectValues[index],
                mObjectValues[index + 1]);
    }

    private static float clamp(float fraction) {
        return fraction < 0f ? 0f : (fraction > 1f ? 1f : fraction);
    }
}
