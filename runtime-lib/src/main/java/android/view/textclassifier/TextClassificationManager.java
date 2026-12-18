package android.view.textclassifier;

/**
 * Guest 侧 android.view.textclassifier.TextClassificationManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class TextClassificationManager {

    public TextClassificationManager() {
    }

    public android.view.textclassifier.TextClassifier getTextClassifier() {
        return null;
    }

    public void setTextClassifier(android.view.textclassifier.TextClassifier a0) {
    }

    public android.view.textclassifier.TextClassifier createTextClassificationSession(android.view.textclassifier.TextClassificationContext a0) {
        return null;
    }

    public void setTextClassificationSessionFactory(android.view.textclassifier.TextClassificationSessionFactory a0) {
    }
}
