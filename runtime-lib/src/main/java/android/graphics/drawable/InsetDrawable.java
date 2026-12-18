package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.InsetDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class InsetDrawable extends android.graphics.drawable.DrawableWrapper {

    public InsetDrawable(android.graphics.drawable.Drawable a0, int a1) {
        super(a0);
    }

    public InsetDrawable(android.graphics.drawable.Drawable a0, float a1) {
        super(a0);
    }

    public InsetDrawable(android.graphics.drawable.Drawable a0, int a1, int a2, int a3, int a4) {
        super(a0);
    }

    public InsetDrawable(android.graphics.drawable.Drawable a0, float a1, float a2, float a3, float a4) {
        super(a0);
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public boolean getPadding(android.graphics.Rect a0) {
        return false;
    }

    public android.graphics.Insets getOpticalInsets() {
        return null;
    }

    public int getOpacity() {
        return 0;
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
}
