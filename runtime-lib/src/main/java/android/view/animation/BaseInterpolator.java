package android.view.animation;

/**
 * Guest 侧 android.view.animation.BaseInterpolator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class BaseInterpolator implements android.view.animation.Interpolator {

    public BaseInterpolator() {
    }

    public float getInterpolation(float a0) {
        return 0.0f;
    }
}
