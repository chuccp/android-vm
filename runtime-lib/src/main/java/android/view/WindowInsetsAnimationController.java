package android.view;

/**
 * Guest 侧 android.view.WindowInsetsAnimationController（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface WindowInsetsAnimationController {

    default android.graphics.Insets getHiddenStateInsets() {
        return null;
    }

    default android.graphics.Insets getShownStateInsets() {
        return null;
    }

    default android.graphics.Insets getCurrentInsets() {
        return null;
    }

    default float getCurrentFraction() {
        return 0.0f;
    }

    default float getCurrentAlpha() {
        return 0.0f;
    }

    default int getTypes() {
        return 0;
    }

    default void setInsetsAndAlpha(android.graphics.Insets a0, float a1, float a2) {
    }

    default void finish(boolean a0) {
    }

    default boolean isReady() {
        return false;
    }

    default boolean isFinished() {
        return false;
    }

    default boolean isCancelled() {
        return false;
    }
}
