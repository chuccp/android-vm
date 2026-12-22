package android.animation;

/**
 * AOSP 同形 android.animation.ArgbEvaluator：按 ARGB 通道线性插值颜色。
 */
public class ArgbEvaluator implements android.animation.TypeEvaluator {

    public ArgbEvaluator() {
    }

    public Object evaluate(float fraction, Object startValue, Object endValue) {
        int startInt = ((Number) startValue).intValue();
        float startA = ((startInt >> 24) & 0xff) / 255.0f;
        float startR = ((startInt >> 16) & 0xff) / 255.0f;
        float startG = ((startInt >> 8) & 0xff) / 255.0f;
        float startB = (startInt & 0xff) / 255.0f;

        int endInt = ((Number) endValue).intValue();
        float endA = ((endInt >> 24) & 0xff) / 255.0f;
        float endR = ((endInt >> 16) & 0xff) / 255.0f;
        float endG = ((endInt >> 8) & 0xff) / 255.0f;
        float endB = (endInt & 0xff) / 255.0f;

        float a = startA + fraction * (endA - startA);
        float r = startR + fraction * (endR - startR);
        float g = startG + fraction * (endG - startG);
        float b = startB + fraction * (endB - startB);

        int ai = (int) (a * 255.0f + 0.5f);
        int ri = (int) (r * 255.0f + 0.5f);
        int gi = (int) (g * 255.0f + 0.5f);
        int bi = (int) (b * 255.0f + 0.5f);
        return Integer.valueOf((ai << 24) | (ri << 16) | (gi << 8) | bi);
    }
}
