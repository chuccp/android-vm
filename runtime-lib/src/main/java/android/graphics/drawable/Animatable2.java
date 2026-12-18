package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.Animatable2（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface Animatable2 extends android.graphics.drawable.Animatable {

    default void registerAnimationCallback(android.graphics.drawable.Animatable2.AnimationCallback a0) {
    }

    default boolean unregisterAnimationCallback(android.graphics.drawable.Animatable2.AnimationCallback a0) {
        return false;
    }

    default void clearAnimationCallbacks() {
    }

    public class AnimationCallback {

        public AnimationCallback() {
        }

        public void onAnimationStart(android.graphics.drawable.Drawable a0) {
        }

        public void onAnimationEnd(android.graphics.drawable.Drawable a0) {
        }
    }
}
