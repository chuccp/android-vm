package android.webkit;

/**
 * Guest 侧 android.webkit.ConsoleMessage（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ConsoleMessage {

    public ConsoleMessage() {
    }

    public ConsoleMessage(java.lang.String a0, java.lang.String a1, int a2, android.webkit.ConsoleMessage.MessageLevel a3) {
    }

    public android.webkit.ConsoleMessage.MessageLevel messageLevel() {
        return null;
    }

    public java.lang.String message() {
        return null;
    }

    public java.lang.String sourceId() {
        return null;
    }

    public int lineNumber() {
        return 0;
    }

    public enum MessageLevel {

        TIP, LOG, WARNING, ERROR, DEBUG;


    }
}
