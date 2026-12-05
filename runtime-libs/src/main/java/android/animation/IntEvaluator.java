package android.animation;

public class IntEvaluator implements TypeEvaluator<Integer> {
    @Override
    public Integer evaluate(float fraction, Integer startValue, Integer endValue) {
        int start = startValue == null ? 0 : startValue;
        int end = endValue == null ? 0 : endValue;
        return start + (int) ((end - start) * fraction + 0.5f);
    }
}
