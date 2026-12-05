package android.animation;

import android.util.Property;

/**
 * Float property values evaluated over one animation timeline.
 */
public class PropertyValuesHolder {
    private String mPropertyName;
    private Property mProperty;
    private TypeEvaluator mEvaluator;
    private float[] mValues;
    private int[] mIntValues;
    private Object[] mObjectValues;
    private Keyframe[] mKeyframes;

    private PropertyValuesHolder(String propertyName, float... values) {
        mPropertyName = propertyName;
        mValues = values;
    }

    public static PropertyValuesHolder ofFloat(String propertyName, float... values) {
        return new PropertyValuesHolder(propertyName, values);
    }

    public static PropertyValuesHolder ofFloat(Property property, float... values) {
        PropertyValuesHolder holder = new PropertyValuesHolder(null, values);
        holder.mProperty = property;
        if (property != null) holder.mPropertyName = property.getName();
        return holder;
    }

    public static PropertyValuesHolder ofInt(String propertyName, int... values) {
        PropertyValuesHolder holder = new PropertyValuesHolder(propertyName);
        holder.mIntValues = values;
        return holder;
    }

    public static PropertyValuesHolder ofInt(Property property, int... values) {
        PropertyValuesHolder holder = new PropertyValuesHolder(null);
        holder.mProperty = property;
        holder.mIntValues = values;
        if (property != null) holder.mPropertyName = property.getName();
        return holder;
    }

    public static PropertyValuesHolder ofObject(Property property, TypeEvaluator evaluator,
                                                Object... values) {
        PropertyValuesHolder holder = new PropertyValuesHolder(null);
        holder.mProperty = property;
        holder.mEvaluator = evaluator;
        holder.mObjectValues = values;
        if (property != null) holder.mPropertyName = property.getName();
        return holder;
    }

    public static PropertyValuesHolder ofKeyframe(String propertyName, Keyframe... values) {
        PropertyValuesHolder holder = new PropertyValuesHolder(propertyName);
        holder.mKeyframes = values;
        return holder;
    }

    public String getPropertyName() {
        return mPropertyName;
    }

    public void setPropertyName(String propertyName) {
        mPropertyName = propertyName;
    }

    public Property getProperty() {
        return mProperty;
    }

    public void setFloatValues(float... values) {
        mValues = values;
    }

    public float calculateValue(float fraction) {
        Object value = calculateObjectValue(fraction);
        return value instanceof Number ? ((Number) value).floatValue() : 0f;
    }

    public Object calculateObjectValue(float fraction) {
        if (mObjectValues != null && mObjectValues.length > 0 && mEvaluator != null) {
            if (mObjectValues.length == 1) return mObjectValues[0];
            float scaled = Math.max(0f, Math.min(1f, fraction))
                    * (mObjectValues.length - 1);
            int index = (int) scaled;
            if (index >= mObjectValues.length - 1) {
                return mObjectValues[mObjectValues.length - 1];
            }
            return mEvaluator.evaluate(scaled - index,
                    mObjectValues[index], mObjectValues[index + 1]);
        }
        if (mIntValues != null && mIntValues.length > 0) {
            if (mIntValues.length == 1) return mIntValues[0];
            float scaled = Math.max(0f, Math.min(1f, fraction)) * (mIntValues.length - 1);
            int index = (int) scaled;
            if (index >= mIntValues.length - 1) return mIntValues[mIntValues.length - 1];
            return mIntValues[index] + Math.round(
                    (mIntValues[index + 1] - mIntValues[index]) * (scaled - index));
        }
        if (mKeyframes != null && mKeyframes.length > 0) {
            return calculateKeyframeValue(fraction);
        }
        if (mValues == null || mValues.length == 0) {
            return 0f;
        }
        if (mValues.length == 1) {
            return mValues[0];
        }
        float scaled = Math.max(0f, Math.min(1f, fraction)) * (mValues.length - 1);
        int index = (int) scaled;
        if (index >= mValues.length - 1) {
            return mValues[mValues.length - 1];
        }
        float local = scaled - index;
        return mValues[index] + (mValues[index + 1] - mValues[index]) * local;
    }

    private float calculateKeyframeValue(float fraction) {
        float f = Math.max(0f, Math.min(1f, fraction));
        if (f <= mKeyframes[0].getFraction()) {
            return toFloat(mKeyframes[0].getValue());
        }
        for (int i = 1; i < mKeyframes.length; i++) {
            Keyframe next = mKeyframes[i];
            if (f > next.getFraction()) continue;
            Keyframe previous = mKeyframes[i - 1];
            float span = next.getFraction() - previous.getFraction();
            float local = span <= 0f ? 1f : (f - previous.getFraction()) / span;
            if (previous.getInterpolator() != null) {
                local = previous.getInterpolator().getInterpolation(local);
            }
            float start = toFloat(previous.getValue());
            float end = toFloat(next.getValue());
            return start + (end - start) * local;
        }
        return toFloat(mKeyframes[mKeyframes.length - 1].getValue());
    }

    private static float toFloat(Object value) {
        return value instanceof Number ? ((Number) value).floatValue() : 0f;
    }
}
