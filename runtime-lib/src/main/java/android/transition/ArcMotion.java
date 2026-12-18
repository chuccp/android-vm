package android.transition;

/**
 * Guest 侧 android.transition.ArcMotion（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ArcMotion extends android.transition.PathMotion {

    public ArcMotion() {
    }

    public ArcMotion(android.content.Context a0, android.util.AttributeSet a1) {
    }

    public void setMinimumHorizontalAngle(float a0) {
    }

    public float getMinimumHorizontalAngle() {
        return 0.0f;
    }

    public void setMinimumVerticalAngle(float a0) {
    }

    public float getMinimumVerticalAngle() {
        return 0.0f;
    }

    public void setMaximumAngle(float a0) {
    }

    public float getMaximumAngle() {
        return 0.0f;
    }

    public android.graphics.Path getPath(float a0, float a1, float a2, float a3) {
        return null;
    }
}
