package android.animation;

public class ArgbEvaluator implements TypeEvaluator<Object> {
    @Override
    public Object evaluate(float fraction, Object startValue, Object endValue) {
        int start = startValue instanceof Number ? ((Number) startValue).intValue() : 0;
        int end = endValue instanceof Number ? ((Number) endValue).intValue() : 0;
        int a = channel(start >>> 24, end >>> 24, fraction);
        int r = channel(start >>> 16, end >>> 16, fraction);
        int g = channel(start >>> 8, end >>> 8, fraction);
        int b = channel(start, end, fraction);
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    private static int channel(int start, int end, float fraction) {
        int s = start & 0xFF;
        int e = end & 0xFF;
        return s + Math.round((e - s) * fraction);
    }
}
