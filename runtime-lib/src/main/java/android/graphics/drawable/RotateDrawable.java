package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.RotateDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RotateDrawable extends android.graphics.drawable.DrawableWrapper {

    RotateDrawable() {
        super((android.graphics.drawable.Drawable) null);
    }

    public void inflate(android.content.res.Resources a0, org.xmlpull.v1.XmlPullParser a1, android.util.AttributeSet a2, android.content.res.Resources.Theme a3) {
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public void setFromDegrees(float a0) {
    }

    public float getFromDegrees() {
        return 0.0f;
    }

    public void setToDegrees(float a0) {
    }

    public float getToDegrees() {
        return 0.0f;
    }

    public void setPivotX(float a0) {
    }

    public float getPivotX() {
        return 0.0f;
    }

    public void setPivotXRelative(boolean a0) {
    }

    public boolean isPivotXRelative() {
        return false;
    }

    public void setPivotY(float a0) {
    }

    public float getPivotY() {
        return 0.0f;
    }

    public void setPivotYRelative(boolean a0) {
    }

    public boolean isPivotYRelative() {
        return false;
    }

    public boolean onLevelChange(int a0) {
        return false;
    }
}
