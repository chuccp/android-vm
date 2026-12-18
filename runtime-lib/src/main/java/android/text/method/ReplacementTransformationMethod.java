package android.text.method;

/**
 * Guest 侧 android.text.method.ReplacementTransformationMethod（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ReplacementTransformationMethod implements android.text.method.TransformationMethod {

    public ReplacementTransformationMethod() {
    }

    public char[] getOriginal() {
        return null;
    }

    public char[] getReplacement() {
        return null;
    }

    public java.lang.CharSequence getTransformation(java.lang.CharSequence a0, android.view.View a1) {
        return null;
    }

    public void onFocusChanged(android.view.View a0, java.lang.CharSequence a1, boolean a2, int a3, android.graphics.Rect a4) {
    }
}
