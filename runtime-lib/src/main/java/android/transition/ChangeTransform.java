package android.transition;

/**
 * Guest 侧 android.transition.ChangeTransform（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ChangeTransform extends android.transition.Transition {

    public ChangeTransform() {
    }

    public ChangeTransform(android.content.Context a0, android.util.AttributeSet a1) {
    }

    public boolean getReparentWithOverlay() {
        return false;
    }

    public void setReparentWithOverlay(boolean a0) {
    }

    public boolean getReparent() {
        return false;
    }

    public void setReparent(boolean a0) {
    }

    public java.lang.String[] getTransitionProperties() {
        return null;
    }

    public void captureStartValues(android.transition.TransitionValues a0) {
    }

    public void captureEndValues(android.transition.TransitionValues a0) {
    }

    public android.animation.Animator createAnimator(android.view.ViewGroup a0, android.transition.TransitionValues a1, android.transition.TransitionValues a2) {
        return null;
    }
}
