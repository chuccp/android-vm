package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.AnimatedVectorDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AnimatedVectorDrawable extends android.graphics.drawable.Drawable implements android.graphics.drawable.Animatable2 {

    public AnimatedVectorDrawable() {
    }

    public android.graphics.drawable.Drawable mutate() {
        return null;
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }

    public int getChangingConfigurations() {
        return 0;
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public void onBoundsChange(android.graphics.Rect a0) {
    }

    public boolean onStateChange(int[] a0) {
        return false;
    }

    public boolean onLevelChange(int a0) {
        return false;
    }

    public boolean onLayoutDirectionChanged(int a0) {
        return false;
    }

    public int getAlpha() {
        return 0;
    }

    public void setAlpha(int a0) {
    }

    public void setColorFilter(android.graphics.ColorFilter a0) {
    }

    public android.graphics.ColorFilter getColorFilter() {
        return null;
    }

    public void setTintList(android.content.res.ColorStateList a0) {
    }

    public void setHotspot(float a0, float a1) {
    }

    public void setHotspotBounds(int a0, int a1, int a2, int a3) {
    }

    public void setTintBlendMode(android.graphics.BlendMode a0) {
    }

    public boolean setVisible(boolean a0, boolean a1) {
        return false;
    }

    public boolean isStateful() {
        return false;
    }

    public int getOpacity() {
        return 0;
    }

    public int getIntrinsicWidth() {
        return 0;
    }

    public int getIntrinsicHeight() {
        return 0;
    }

    public void getOutline(android.graphics.Outline a0) {
    }

    public android.graphics.Insets getOpticalInsets() {
        return null;
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public boolean canApplyTheme() {
        return false;
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public boolean isRunning() {
        return false;
    }

    public void reset() {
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
}
