package android.view;

/**
 * Guest 侧 android.view.WindowInsetsAnimation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class WindowInsetsAnimation {

    public WindowInsetsAnimation() {
    }

    public WindowInsetsAnimation(int a0, android.view.animation.Interpolator a1, long a2) {
    }

    public int getTypeMask() {
        return 0;
    }

    public float getFraction() {
        return 0.0f;
    }

    public float getInterpolatedFraction() {
        return 0.0f;
    }

    public android.view.animation.Interpolator getInterpolator() {
        return null;
    }

    public long getDurationMillis() {
        return 0L;
    }

    public void setFraction(float a0) {
    }

    public float getAlpha() {
        return 0.0f;
    }

    public void setAlpha(float a0) {
    }

    public final class Bounds {

        public Bounds() {
        }

        public Bounds(android.graphics.Insets a0, android.graphics.Insets a1) {
        }

        public android.graphics.Insets getLowerBound() {
            return null;
        }

        public android.graphics.Insets getUpperBound() {
            return null;
        }

        public android.view.WindowInsetsAnimation.Bounds inset(android.graphics.Insets a0) {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }
    }

    public class Callback {

        public static final int DISPATCH_MODE_CONTINUE_ON_SUBTREE = 1;
        public static final int DISPATCH_MODE_STOP = 0;

        public Callback() {
        }

        public Callback(int a0) {
        }

        public int getDispatchMode() {
            return 0;
        }

        public void onPrepare(android.view.WindowInsetsAnimation a0) {
        }

        public android.view.WindowInsetsAnimation.Bounds onStart(android.view.WindowInsetsAnimation a0, android.view.WindowInsetsAnimation.Bounds a1) {
            return null;
        }

        public android.view.WindowInsets onProgress(android.view.WindowInsets a0, java.util.List a1) {
            return null;
        }

        public void onEnd(android.view.WindowInsetsAnimation a0) {
        }
    }
}
