package android.animation;

/**
 * Guest 侧 android.animation.FloatEvaluator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class FloatEvaluator implements android.animation.TypeEvaluator<java.lang.Number> {

    public FloatEvaluator() {
    }

    public java.lang.Float evaluate(float a0, java.lang.Number a1, java.lang.Number a2) {
        return null;
    }
}
