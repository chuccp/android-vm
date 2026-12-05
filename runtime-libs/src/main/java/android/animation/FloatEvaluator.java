package android.animation;

public class FloatEvaluator implements TypeEvaluator<Float> {
    @Override
    public Float evaluate(float fraction, Float startValue, Float endValue) {
        float start = startValue == null ? 0f : startValue;
        float end = endValue == null ? 0f : endValue;
        return start + (end - start) * fraction;
    }
}
