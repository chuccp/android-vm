package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.VectorDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class VectorDrawable extends android.graphics.drawable.Drawable {

    private int mIntrinsicWidth;
    private int mIntrinsicHeight;

    public VectorDrawable() {
    }

    public void setIntrinsicSize(int width, int height) {
        mIntrinsicWidth = width;
        mIntrinsicHeight = height;
    }

    public android.graphics.drawable.Drawable mutate() {
        return this;
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }

    public void draw(android.graphics.Canvas a0) {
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

    public void setTintBlendMode(android.graphics.BlendMode a0) {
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

    public int getOpacity() {
        return 0;
    }

    public int getIntrinsicWidth() {
        return mIntrinsicWidth;
    }

    public int getIntrinsicHeight() {
        return mIntrinsicHeight;
    }

    public android.graphics.Insets getOpticalInsets() {
        return null;
    }

    public boolean canApplyTheme() {
        return false;
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public int getChangingConfigurations() {
        return 0;
    }

    public void setAutoMirrored(boolean a0) {
    }

    public boolean isAutoMirrored() {
        return false;
    }
}
