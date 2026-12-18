package android.view;

/**
 * Guest 侧 android.view.WindowInsetsAnimationControlListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface WindowInsetsAnimationControlListener {

    default void onReady(android.view.WindowInsetsAnimationController a0, int a1) {
    }

    default void onFinished(android.view.WindowInsetsAnimationController a0) {
    }

    default void onCancelled(android.view.WindowInsetsAnimationController a0) {
    }
}
