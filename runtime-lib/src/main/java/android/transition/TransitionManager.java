package android.transition;

/**
 * Guest 侧 android.transition.TransitionManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TransitionManager {

    public TransitionManager() {
    }

    public void setTransition(android.transition.Scene a0, android.transition.Transition a1) {
    }

    public void setTransition(android.transition.Scene a0, android.transition.Scene a1, android.transition.Transition a2) {
    }

    public void transitionTo(android.transition.Scene a0) {
    }

    public static void go(android.transition.Scene a0) {
    }

    public static void go(android.transition.Scene a0, android.transition.Transition a1) {
    }

    public static void beginDelayedTransition(android.view.ViewGroup a0) {
    }

    public static void beginDelayedTransition(android.view.ViewGroup a0, android.transition.Transition a1) {
    }

    public static void endTransitions(android.view.ViewGroup a0) {
    }
}
