package android.transition;

/**
 * Guest 侧 android.transition.Fade（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Fade extends android.transition.Visibility {

    public static final int IN = 1;
    public static final int OUT = 2;

    public Fade() {
    }

    public Fade(int a0) {
    }

    public Fade(android.content.Context a0, android.util.AttributeSet a1) {
    }

    public void captureStartValues(android.transition.TransitionValues a0) {
    }

    public android.animation.Animator onAppear(android.view.ViewGroup a0, android.view.View a1, android.transition.TransitionValues a2, android.transition.TransitionValues a3) {
        return null;
    }

    public android.animation.Animator onDisappear(android.view.ViewGroup a0, android.view.View a1, android.transition.TransitionValues a2, android.transition.TransitionValues a3) {
        return null;
    }
}
