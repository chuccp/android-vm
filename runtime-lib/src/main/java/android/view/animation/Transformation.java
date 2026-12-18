package android.view.animation;

/**
 * Guest 侧 android.view.animation.Transformation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Transformation {

    public static final int TYPE_ALPHA = 1;
    public static final int TYPE_BOTH = 3;
    public static final int TYPE_IDENTITY = 0;
    public static final int TYPE_MATRIX = 2;
    public float mAlpha = 0.0f;
    public android.graphics.Matrix mMatrix = null;
    public int mTransformationType = 0;

    public Transformation() {
    }

    public void clear() {
    }

    public int getTransformationType() {
        return 0;
    }

    public void setTransformationType(int a0) {
    }

    public void set(android.view.animation.Transformation a0) {
    }

    public void compose(android.view.animation.Transformation a0) {
    }

    public android.graphics.Matrix getMatrix() {
        return null;
    }

    public void setAlpha(float a0) {
    }

    public float getAlpha() {
        return 0.0f;
    }

    public java.lang.String toString() {
        return null;
    }

    public java.lang.String toShortString() {
        return null;
    }
}
