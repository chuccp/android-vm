package android.util;

/**
 * Guest 侧 android.util.AndroidException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AndroidException extends java.lang.Exception {

    public AndroidException() {
    }

    public AndroidException(java.lang.String a0) {
    }

    public AndroidException(java.lang.String a0, java.lang.Throwable a1) {
    }

    public AndroidException(java.lang.Exception a0) {
    }
}
