package android.text.method;

/**
 * Guest 侧 android.text.method.SingleLineTransformationMethod（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SingleLineTransformationMethod extends android.text.method.ReplacementTransformationMethod {

    public SingleLineTransformationMethod() {
    }

    public char[] getOriginal() {
        return null;
    }

    public char[] getReplacement() {
        return null;
    }

    public static android.text.method.SingleLineTransformationMethod getInstance() {
        return null;
    }
}
