package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.PaintDrawable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class PaintDrawable extends android.graphics.drawable.ShapeDrawable {

    public PaintDrawable() {
    }

    public PaintDrawable(int a0) {
    }

    public void setCornerRadius(float a0) {
    }

    public void setCornerRadii(float[] a0) {
    }

    public boolean inflateTag(java.lang.String a0, android.content.res.Resources a1, org.xmlpull.v1.XmlPullParser a2, android.util.AttributeSet a3) {
        return false;
    }
}
