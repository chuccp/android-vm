package android.animation;

/** AOSP 同形 android.animation.FloatEvaluator。 */
public class FloatEvaluator implements android.animation.TypeEvaluator<java.lang.Number> {

    public FloatEvaluator() {
    }

    public java.lang.Float evaluate(float fraction, java.lang.Number startValue,
                                    java.lang.Number endValue) {
        float start = startValue == null ? 0f : startValue.floatValue();
        float end = endValue == null ? 0f : endValue.floatValue();
        return Float.valueOf(start + fraction * (end - start));
    }
}
