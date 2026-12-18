package android.transition;

/**
 * Guest 侧 android.transition.Visibility（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Visibility extends android.transition.Transition {

    public static final int MODE_IN = 1;
    public static final int MODE_OUT = 2;

    public Visibility() {
    }

    public Visibility(android.content.Context a0, android.util.AttributeSet a1) {
    }

    public void setMode(int a0) {
    }

    public int getMode() {
        return 0;
    }

    public java.lang.String[] getTransitionProperties() {
        return null;
    }

    public void captureStartValues(android.transition.TransitionValues a0) {
    }

    public void captureEndValues(android.transition.TransitionValues a0) {
    }

    public boolean isVisible(android.transition.TransitionValues a0) {
        return false;
    }

    public android.animation.Animator createAnimator(android.view.ViewGroup a0, android.transition.TransitionValues a1, android.transition.TransitionValues a2) {
        return null;
    }

    public android.animation.Animator onAppear(android.view.ViewGroup a0, android.transition.TransitionValues a1, int a2, android.transition.TransitionValues a3, int a4) {
        return null;
    }

    public android.animation.Animator onAppear(android.view.ViewGroup a0, android.view.View a1, android.transition.TransitionValues a2, android.transition.TransitionValues a3) {
        return null;
    }

    public android.animation.Animator onDisappear(android.view.ViewGroup a0, android.transition.TransitionValues a1, int a2, android.transition.TransitionValues a3, int a4) {
        return null;
    }

    public boolean isTransitionRequired(android.transition.TransitionValues a0, android.transition.TransitionValues a1) {
        return false;
    }

    public android.animation.Animator onDisappear(android.view.ViewGroup a0, android.view.View a1, android.transition.TransitionValues a2, android.transition.TransitionValues a3) {
        return null;
    }
}
