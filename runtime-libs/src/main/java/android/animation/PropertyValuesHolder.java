package android.animation;

/**
 * Float property values evaluated over one animation timeline.
 */
public class PropertyValuesHolder {
    private String mPropertyName;
    private float[] mValues;
    private Keyframe[] mKeyframes;

    private PropertyValuesHolder(String propertyName, float... values) {
        mPropertyName = propertyName;
        mValues = values;
    }

    public static PropertyValuesHolder ofFloat(String propertyName, float... values) {
        return new PropertyValuesHolder(propertyName, values);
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

    public void setFloatValues(float... values) {
        mValues = values;
    }

    public float calculateValue(float fraction) {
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
