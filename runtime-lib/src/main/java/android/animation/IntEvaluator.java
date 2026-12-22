package android.animation;

/** AOSP 同形 android.animation.IntEvaluator。 */
public class IntEvaluator implements android.animation.TypeEvaluator<java.lang.Integer> {

    public IntEvaluator() {
    }

    public java.lang.Integer evaluate(float fraction, java.lang.Integer startValue,
                                      java.lang.Integer endValue) {
        int start = startValue == null ? 0 : startValue.intValue();
        int end = endValue == null ? 0 : endValue.intValue();
        return Integer.valueOf(start + (int) (fraction * (end - start)));
    }
}
