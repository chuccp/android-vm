package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.AnimatedImageDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AnimatedImageDrawable extends android.graphics.drawable.Drawable implements android.graphics.drawable.Animatable2 {

    public static final int REPEAT_INFINITE = -1;

    public AnimatedImageDrawable() {
    }

    public void setRepeatCount(int a0) {
    }

    public int getRepeatCount() {
        return 0;
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public int getIntrinsicWidth() {
        return 0;
    }

    public int getIntrinsicHeight() {
        return 0;
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public void setAlpha(int a0) {
    }

    public int getAlpha() {
        return 0;
    }

    public void setColorFilter(android.graphics.ColorFilter a0) {
    }

    public android.graphics.ColorFilter getColorFilter() {
        return null;
    }

    public int getOpacity() {
        return 0;
    }

    public void setAutoMirrored(boolean a0) {
    }

    public boolean onLayoutDirectionChanged(int a0) {
        return false;
    }

    public boolean isAutoMirrored() {
        return false;
    }

    public boolean isRunning() {
        return false;
    }

    public void start() {
    }

    public void stop() {
    }

    public void registerAnimationCallback(android.graphics.drawable.Animatable2.AnimationCallback a0) {
    }

    public boolean unregisterAnimationCallback(android.graphics.drawable.Animatable2.AnimationCallback a0) {
        return false;
    }

    public void clearAnimationCallbacks() {
    }

    public void onBoundsChange(android.graphics.Rect a0) {
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }
}
