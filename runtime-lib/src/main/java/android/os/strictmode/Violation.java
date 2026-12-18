package android.os.strictmode;

/**
 * Guest 侧 android.os.strictmode.Violation（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Violation extends java.lang.Throwable {

    public Violation() {
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.Throwable initCause(java.lang.Throwable a0) {
        return null;
    }

    public void setStackTrace(java.lang.StackTraceElement[] a0) {
    }

    public java.lang.Throwable fillInStackTrace() {
        return null;
    }
}
