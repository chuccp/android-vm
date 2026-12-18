package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.TransitionDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TransitionDrawable extends android.graphics.drawable.LayerDrawable implements android.graphics.drawable.Drawable.Callback {

    public TransitionDrawable(android.graphics.drawable.Drawable[] a0) {
        super(a0);
    }

    public void startTransition(int a0) {
    }

    public void resetTransition() {
    }

    public void reverseTransition(int a0) {
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public void setCrossFadeEnabled(boolean a0) {
    }

    public boolean isCrossFadeEnabled() {
        return false;
    }
}
