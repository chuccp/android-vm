package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.DrawableWrapper（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DrawableWrapper extends android.graphics.drawable.Drawable implements android.graphics.drawable.Drawable.Callback {

    public DrawableWrapper(android.graphics.drawable.Drawable a0) {
    }

    public void setDrawable(android.graphics.drawable.Drawable a0) {
    }

    public android.graphics.drawable.Drawable getDrawable() {
        return null;
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public boolean canApplyTheme() {
        return false;
    }

    public void invalidateDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void scheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1, long a2) {
    }

    public void unscheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1) {
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public int getChangingConfigurations() {
        return 0;
    }

    public boolean getPadding(android.graphics.Rect a0) {
        return false;
    }

    public android.graphics.Insets getOpticalInsets() {
        return null;
    }

    public void setHotspot(float a0, float a1) {
    }

    public void setHotspotBounds(int a0, int a1, int a2, int a3) {
    }

    public void getHotspotBounds(android.graphics.Rect a0) {
    }

    public boolean setVisible(boolean a0, boolean a1) {
        return false;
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

    public void setTintList(android.content.res.ColorStateList a0) {
    }

    public void setTintBlendMode(android.graphics.BlendMode a0) {
    }

    public boolean onLayoutDirectionChanged(int a0) {
        return false;
    }

    public int getOpacity() {
        return 0;
    }

    public boolean isStateful() {
        return false;
    }

    public boolean hasFocusStateSpecified() {
        return false;
    }

    public boolean onStateChange(int[] a0) {
        return false;
    }

    public void jumpToCurrentState() {
    }

    public boolean onLevelChange(int a0) {
        return false;
    }

    public void onBoundsChange(android.graphics.Rect a0) {
    }

    public int getIntrinsicWidth() {
        return 0;
    }

    public int getIntrinsicHeight() {
        return 0;
    }

    public void getOutline(android.graphics.Outline a0) {
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }

    public android.graphics.drawable.Drawable mutate() {
        return null;
    }
}
