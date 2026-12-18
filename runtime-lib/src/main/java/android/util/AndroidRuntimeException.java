package android.util;

/**
 * Guest 侧 android.util.AndroidRuntimeException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AndroidRuntimeException extends java.lang.RuntimeException {

    public AndroidRuntimeException() {
    }

    public AndroidRuntimeException(java.lang.String a0) {
    }

    public AndroidRuntimeException(java.lang.String a0, java.lang.Throwable a1) {
    }

    public AndroidRuntimeException(java.lang.Exception a0) {
    }
}
