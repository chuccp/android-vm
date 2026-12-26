package android.graphics;

/**
 * Guest 侧 android.graphics.BlurMaskFilter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class BlurMaskFilter extends android.graphics.MaskFilter {

    float mRadius;
    Blur mBlur = Blur.NORMAL;

    public BlurMaskFilter(float radius, Blur blur) {
        this.mRadius = radius;
        this.mBlur = blur != null ? blur : Blur.NORMAL;
    }

    public enum Blur {

        NORMAL, SOLID, OUTER, INNER;
    }
}
