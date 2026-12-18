package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.ScaleDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ScaleDrawable extends android.graphics.drawable.DrawableWrapper {

    ScaleDrawable() {
        super((android.graphics.drawable.Drawable) null);
    }

    ScaleDrawable(android.graphics.drawable.Drawable a0, int a1, float a2, float a3) {
        super(a0);
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public int getOpacity() {
        return 0;
    }

    public boolean onLevelChange(int a0) {
        return false;
    }

    public void onBoundsChange(android.graphics.Rect a0) {
    }
}
